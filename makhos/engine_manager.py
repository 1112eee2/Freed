"""Authoritative engine, tablebase, search and lifecycle manager.

Owns the Engine instance, search lock, native search sessions, tablebase
handles, TB3 warmup/service, configuration, and clear/close lifecycle.
"""

from __future__ import annotations

import hashlib
from pathlib import Path
import sys
import threading

from .core import (
    BLACK,
    DEFAULT_RULES,
    EMPTY,
    Rules,
    legal_moves,
)
from .clockless import NO_PROGRESS_UNLIMITED, is_clockless, tablebase_horizon
from .compact_tb3 import CompactTablebase
from .endgame_routing import is_native_endgame_position
from .tb3_service import TB3Service
from .native import (
    NativeLazySmpSearch,
    NativeSearch,
    hash_power_for_megabytes,
    native_lazy_smp_available,
    native_library_name,
    native_tt_entry_bytes,
)
from .native_clockless import NativeClocklessTablebase, default_clockless_directory
from .native_endgame import NativeEndgameTablebase
from .native_endgame_search import NativeEndgameSearch, ParallelNativeEndgameSearch
from .parallel_native import MAX_PARALLEL_NATIVE_THREADS, ParallelNativeSearch
from .ranked_tablebase import RankedTablebase
from .search import Engine
from .gui_release import DEFAULT_POINTER, load_release


PROJECT_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_ENGINE_THREADS = 1
DEFAULT_ENGINE_HASH_MB = 64
MIN_ENGINE_HASH_MB = 4
MAX_ENGINE_HASH_MB = 1024
GUI_SEARCH_DEPTH = 64
MAX_SEARCH_DEPTH = 94
DEFAULT_NATIVE_ENDGAME_ENABLED = True
DEFAULT_NATIVE_ENDGAME_C2_LIBRARY = (
    PROJECT_ROOT / "build" / "native_endgame_c2" / native_library_name("makhos_endgame_search")
)
DEFAULT_NATIVE_ENDGAME_C3_LIBRARY = (
    PROJECT_ROOT / "build" / "native_endgame_c3" / native_library_name("makhos_endgame_search_nnue")
)
DEFAULT_NATIVE_ENDGAME_C4_LIBRARY = (
    PROJECT_ROOT / "build" / "native_endgame_c4" / native_library_name("makhos_endgame_search_nnue")
)

# The ranked files the search tablebase needs; the strength match attached all three.
SEARCH_TABLEBASE_PIECES = (4, 5, 6)

EXTERNAL_NO_REPETITION_RULES = Rules(
    name="external-no-repetition",
    starting_player=BLACK,
    repetition_limit=None,
    no_progress_plies=DEFAULT_RULES.no_progress_plies,
)
# The Invincible II page: a draw on the third occurrence of a position and for
# one king against one king, no draw by a number of reversible plies. "No limit"
# is a limit no game reaches (see makhos.clockless for the representation and
# for how the tablebases, which assume 80, and the native cores are fed).
INVINCIBLE2_RULES = Rules(
    name="invincible2",
    starting_player=BLACK,
    repetition_limit=DEFAULT_RULES.repetition_limit,
    no_progress_plies=NO_PROGRESS_UNLIMITED,
)
RULE_PROFILES = {
    "project": DEFAULT_RULES,
    "external-no-repetition": EXTERNAL_NO_REPETITION_RULES,
    "invincible2": INVINCIBLE2_RULES,
}


def parse_rules_profile(data: dict) -> tuple[str, Rules]:
    profile = data.get("rules_profile", "project")
    if not isinstance(profile, str) or profile not in RULE_PROFILES:
        raise ValueError(
            "rules_profile must be project, external-no-repetition or invincible2"
        )
    return profile, RULE_PROFILES[profile]


def rules_profile_name(rules: Rules) -> str:
    """The profile key of ``rules`` (its own name for rules outside the table)."""

    return next((key for key, known in RULE_PROFILES.items() if known == rules), rules.name)


def production_native_library(project_root: Path = PROJECT_ROOT) -> Path:
    """Prefer the strength-tested build without hiding the current candidate."""

    build_dir = project_root / "build"
    accepted = build_dir / native_library_name("makhos_native_accepted")
    if accepted.is_file():
        return accepted
    return build_dir / native_library_name("makhos_native")


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


# Authoritative state owned by engine_manager
GLOBAL_ENGINE: Engine | None = None
GLOBAL_ENGINE_CONFIG: tuple[int, int, str, str, str | None, bool, str | None] | None = None
GLOBAL_ENGINE_PROVENANCE: dict[str, object] | None = None
GUI_NATIVE_LIBRARY_OVERRIDE: Path | None = None
GUI_NNUE_MODEL_OVERRIDE: Path | None = None
GUI_NATIVE_ENDGAME_ENABLED_OVERRIDE: bool | None = None
GUI_NATIVE_ENDGAME_LIBRARY_OVERRIDE: Path | None = None
GUI_RELEASE: dict | None = None
# The clockless WDL + distance tables every tablebase use of the invincible2
# profile comes from (makhos.native_clockless). A release pointer may name
# another directory with "clockless_tablebase_dir", or null to keep the
# clock-layered tables under invincible2 as before these tables existed.
GUI_CLOCKLESS_TABLEBASE_DIR: Path | None = default_clockless_directory()
_CLOCKLESS_LOCK = threading.Lock()
_CLOCKLESS_TABLES: NativeClocklessTablebase | None = None
_CLOCKLESS_KEY: tuple[str, str] | None = None
_CLOCKLESS_ERROR: str | None = None
TB3_SERVICE = TB3Service()
ENGINE_SEARCH_LOCK = threading.RLock()


def configure_gui_native_search(
    native_library: str | Path | None = None,
    nnue_model: str | Path | None = None,
    *,
    native_endgame: bool = DEFAULT_NATIVE_ENDGAME_ENABLED,
    native_endgame_library: str | Path | None = None,
) -> None:
    """Select explicit release/candidate native libraries without mutating defaults.

    The native endgame capability defaults to ``DEFAULT_NATIVE_ENDGAME_ENABLED``
    (``True``). Its library is a separate artifact and is validated lazily after
    TB3 is warm, so startup never maps multi-gigabyte TB4--TB6 files eagerly.
    """

    global GUI_NATIVE_LIBRARY_OVERRIDE, GUI_NNUE_MODEL_OVERRIDE
    global GUI_NATIVE_ENDGAME_ENABLED_OVERRIDE, GUI_NATIVE_ENDGAME_LIBRARY_OVERRIDE
    global GUI_RELEASE
    if native_library is None and nnue_model is not None:
        raise ValueError("--nnue-model requires an explicit --native-library")
    library = None if native_library is None else Path(native_library).resolve()
    model = None if nnue_model is None else Path(nnue_model).resolve()
    endgame_library = (
        None if native_endgame_library is None
        else Path(native_endgame_library).resolve()
    )
    if endgame_library is not None:
        native_endgame = True
    if library is not None and not library.is_file():
        raise FileNotFoundError(f"GUI native library not found: {library}")
    if model is not None and not model.is_file():
        raise FileNotFoundError(f"GUI NNUE model not found: {model}")
    if endgame_library is not None and not endgame_library.is_file():
        raise FileNotFoundError(f"GUI native endgame library not found: {endgame_library}")
    if library is not None:
        with NativeSearch(
            library,
            hash_power=12,
            persistent=True,
            nnue_model=model,
        ):
            pass
    close_global_engine()
    GUI_NATIVE_LIBRARY_OVERRIDE = library
    GUI_NNUE_MODEL_OVERRIDE = model
    GUI_NATIVE_ENDGAME_ENABLED_OVERRIDE = bool(native_endgame)
    GUI_NATIVE_ENDGAME_LIBRARY_OVERRIDE = endgame_library
    GUI_RELEASE = None


def configure_engine_release(
    native_library: str | Path | None = None,
    nnue_model: str | Path | None = None,
    *,
    native_endgame: bool = DEFAULT_NATIVE_ENDGAME_ENABLED,
    native_endgame_library: str | Path | None = None,
    release_pointer: str | Path | None = None,
    release_profile: str | None = None,
    isa_tier: str | None = None,
) -> dict | None:
    """Select the hash-checked release, or explicit files, for the shared engine.

    Returns the release metadata, or None for explicit files or an
    unconfigured development checkout.
    """

    global GUI_RELEASE, GUI_CLOCKLESS_TABLEBASE_DIR
    if native_library is not None and (
        release_pointer is not None or release_profile is not None or isa_tier is not None
    ):
        raise ValueError("Select explicit native files or a release, not both")
    release = None
    if native_library is None and nnue_model is None:
        extra = {"isa_tier": isa_tier} if isa_tier is not None else {}
        release = load_release(
            DEFAULT_POINTER if release_pointer is None else Path(release_pointer).resolve(),
            profile=release_profile,
            **extra,
        )
        if release is not None:
            native_library, nnue_model = release["native_library"], release["nnue_model"]
            if native_endgame_library is None:
                native_endgame_library = release["native_endgame_library"]
    configure_gui_native_search(
        native_library,
        nnue_model,
        native_endgame=native_endgame,
        native_endgame_library=native_endgame_library,
    )
    GUI_RELEASE = release
    GUI_CLOCKLESS_TABLEBASE_DIR = default_clockless_directory()
    if release is not None and "clockless_tablebase_dir" in release:
        configured = release["clockless_tablebase_dir"]
        GUI_CLOCKLESS_TABLEBASE_DIR = None if configured is None else Path(configured)
    if release is not None:
        with NativeSearch(native_library, hash_power=12, persistent=True, nnue_model=nnue_model) as probe:
            if probe.abi_version != release["native_search_abi"] or probe.nnue_feature_abi != release["nnue_feature_abi"]:
                raise ValueError("GUI release ABI mismatch")
    return release


def configured_gui_native_library() -> Path:
    return GUI_NATIVE_LIBRARY_OVERRIDE or production_native_library()


def configured_gui_native_endgame_library(*, nnue: bool = False) -> Path:
    """Resolve the isolated C2/C3/C4 library without inferring production state."""
    if GUI_NATIVE_ENDGAME_LIBRARY_OVERRIDE is not None:
        return GUI_NATIVE_ENDGAME_LIBRARY_OVERRIDE
    if nnue:
        return (
            DEFAULT_NATIVE_ENDGAME_C4_LIBRARY
            if DEFAULT_NATIVE_ENDGAME_C4_LIBRARY.is_file()
            else DEFAULT_NATIVE_ENDGAME_C3_LIBRARY
        )
    return DEFAULT_NATIVE_ENDGAME_C2_LIBRARY


def engine_search_provenance(engine: Engine) -> dict[str, object]:
    """Describe the backend that actually produced the most recent result."""

    configured = dict(GLOBAL_ENGINE_PROVENANCE or {})
    native_search = engine.native_search
    if not configured and native_search is not None:
        library = Path(native_search.path).resolve()
        configured = {
            "native_library": str(library),
            "native_library_sha256": _sha256_file(library),
            "native_search_abi": getattr(native_search, "abi_version", None),
        }

    backend = engine.last_search_backend
    endgame = getattr(engine, "native_endgame_search", None)
    if backend == "native":
        backend = native_backend_label(native_search)
    elif backend == "native-endgame":
        backend = "native-endgame"
    elif backend == "clockless-tablebase":
        backend = "clockless-tablebase"
    elif backend == "python-fallback":
        backend = "python-fallback"
    elif backend == "forced":
        backend = "forced"
    else:
        backend = "python"

    native_load_error = configured.pop("_native_load_error", None)
    configured["provenance_version"] = "search-v1"
    configured["rules_profile"] = rules_profile_name(engine.rules)
    configured["rules_no_progress_plies"] = (
        None if is_clockless(engine.rules) else engine.rules.no_progress_plies
    )
    configured["search_backend"] = backend
    configured["native_error"] = engine.last_native_error or native_load_error
    configured["release_id"] = None if GUI_RELEASE is None else GUI_RELEASE["release_id"]
    configured["release_manifest_sha256"] = None if GUI_RELEASE is None else GUI_RELEASE["manifest_sha256"]
    configured["selected_isa_tier"] = None if GUI_RELEASE is None else GUI_RELEASE.get("selected_isa_tier")
    if backend == "native-endgame":
        configured["evaluator_used"] = getattr(endgame, "evaluator", "hce")
    else:
        configured["evaluator_used"] = (
            "nnue" if backend.startswith("native-") and configured.get("nnue_enabled")
            else "hce" if backend.startswith("native-") else backend
        )
    configured.setdefault("native_library", None)
    configured.setdefault("native_library_sha256", None)
    configured.setdefault("native_search_abi", None)
    configured.setdefault("nnue_enabled", False)
    configured.setdefault("nnue_feature_abi", None)
    configured.setdefault("nnue_model", None)
    configured.setdefault("nnue_model_sha256", None)
    configured.setdefault("nnue_source_model_sha256", None)
    configured["native_endgame_enabled"] = bool(
        getattr(engine, "native_endgame_enabled", False)
    )
    configured["native_endgame_ready"] = endgame is not None
    configured["native_endgame_evaluator"] = (
        None if endgame is None else getattr(endgame, "evaluator", "hce")
    )
    configured["native_endgame_threads"] = (
        None if endgame is None else getattr(endgame, "threads", 1)
    )
    endgame_enabled = bool(getattr(engine, "native_endgame_enabled", False))
    endgame_library = getattr(engine, "native_endgame_library", None)
    if endgame_library is None and endgame_enabled:
        endgame_library = configured_gui_native_endgame_library(
            nnue=bool(getattr(native_search, "nnue_enabled", False))
        )
    configured["native_endgame_library"] = (
        None if endgame_library is None else str(Path(endgame_library).resolve())
    )
    configured["native_endgame_proof_precedence"] = "terminal>tablebase>nnue"
    configured.update(clockless_tablebase_provenance(engine))
    configured.update(search_tablebase_provenance(engine))
    return configured


def clockless_tablebase_enabled() -> bool:
    """Whether invincible2 takes every tablebase value from the clockless tables."""

    return GUI_CLOCKLESS_TABLEBASE_DIR is not None


def ensure_clockless_tablebase(engine: Engine) -> NativeClocklessTablebase | None:
    """Under clockless rules: the verified clockless tables, else None.

    They are mapped from the configured search DLL and fully verified once per
    process (about 10 GB read once); a failure is kept with its reason and not
    retried. The engine is told it must not fall back to the clock-layered
    tables (``clockless_tablebase_required``), whatever happened.
    """

    global _CLOCKLESS_TABLES, _CLOCKLESS_KEY, _CLOCKLESS_ERROR
    if not is_clockless(engine.rules) or GUI_CLOCKLESS_TABLEBASE_DIR is None:
        return None
    library = configured_gui_native_library().resolve()
    directory = Path(GUI_CLOCKLESS_TABLEBASE_DIR).resolve()
    key = (str(library), str(directory))
    with _CLOCKLESS_LOCK:
        if _CLOCKLESS_KEY != key:
            if _CLOCKLESS_TABLES is not None:
                detach_search_tablebase(engine)
                _CLOCKLESS_TABLES.close()
            _CLOCKLESS_TABLES, _CLOCKLESS_ERROR = None, None
            try:
                _CLOCKLESS_TABLES = NativeClocklessTablebase(library, directory, verify=True)
            except Exception as error:
                _CLOCKLESS_ERROR = str(error) or type(error).__name__
                print(f"Notice: clockless tablebases unavailable: {_CLOCKLESS_ERROR}", file=sys.stderr)
            _CLOCKLESS_KEY = key
        tables, error = _CLOCKLESS_TABLES, _CLOCKLESS_ERROR
    engine.clockless_tablebase_required = True
    engine.clockless_tablebase = tables
    engine.clockless_tablebase_error = error
    return tables


def _close_clockless_tablebase() -> None:
    global _CLOCKLESS_TABLES, _CLOCKLESS_KEY, _CLOCKLESS_ERROR
    with _CLOCKLESS_LOCK:
        if _CLOCKLESS_TABLES is not None:
            _CLOCKLESS_TABLES.close()
        _CLOCKLESS_TABLES, _CLOCKLESS_KEY, _CLOCKLESS_ERROR = None, None, None


def clockless_tablebase_status(engine: Engine) -> str:
    """One line for ``info string``: which tables invincible2 uses and how."""

    if GUI_CLOCKLESS_TABLEBASE_DIR is None:
        return "tablebases: clock-layered np80 under invincible2 (clockless tables disabled by the release pointer)"
    tables = getattr(engine, "clockless_tablebase", None)
    if tables is None:
        return ("tablebases: clockless tables unavailable, no tablebase is used under invincible2: "
                f"{getattr(engine, 'clockless_tablebase_error', None)}")
    in_search = getattr(engine, "search_tablebase_status", "inactive")
    if in_search != "attached" or getattr(engine, "search_tablebase_kind", None) != "clockless":
        in_search = f"{in_search} ({getattr(engine, 'search_tablebase_reason', None)})"
    return (f"tablebases: {tables.describe()}; roots <= {tables.max_pieces} pieces by table, "
            f"in-search probes {in_search}; np80/TB3/C4 endgame unused under invincible2")


def clockless_tablebase_provenance(engine: Engine) -> dict[str, object]:
    tables = getattr(engine, "clockless_tablebase", None)
    active = is_clockless(engine.rules) and GUI_CLOCKLESS_TABLEBASE_DIR is not None
    return {
        "clockless_tablebase_active": bool(active and tables is not None),
        "clockless_tablebase_dir": (
            None if GUI_CLOCKLESS_TABLEBASE_DIR is None else str(Path(GUI_CLOCKLESS_TABLEBASE_DIR))
        ),
        "clockless_tablebase_verified": bool(tables is not None and tables.verified),
        "clockless_tablebase_error": getattr(engine, "clockless_tablebase_error", None) if active else None,
    }


def search_tablebase_provenance(engine: Engine) -> dict[str, object]:
    """Attach state and cumulative probe counters of the main-search tablebase.

    The counters belong to the current native search object (they restart when
    Threads or Hash recreate it) and cover every search it ran with the
    tablebase attached; ``decisive_cutoffs`` are the exact WIN/LOSS results.
    """

    native_search = engine.native_search
    attached = native_search is not None and _search_tablebase_target(engine) is native_search
    kind = getattr(engine, "search_tablebase_kind", "np80") if attached else None
    owner = (
        getattr(engine, "clockless_tablebase", None) if kind == "clockless"
        else getattr(engine, "native_endgame_tablebase", None)
    )
    report: dict[str, object] = {
        "search_tablebase_capable": _search_tablebase_capable(native_search),
        "search_tablebase_attached": attached,
        "search_tablebase_kind": kind,
        "search_tablebase_status": getattr(engine, "search_tablebase_status", "inactive"),
        "search_tablebase_reason": getattr(engine, "search_tablebase_reason", None),
        "search_tablebase_max_pieces": (
            getattr(owner, "max_pieces", None) if attached else None
        ),
        "search_tablebase_probes": None,
        "search_tablebase_exact_draws": None,
        "search_tablebase_errors": None,
        "search_tablebase_decisive_cutoffs": None,
    }
    if attached:
        try:
            probes, draws, errors = native_search.tablebase_counters()
            report["search_tablebase_probes"] = probes
            report["search_tablebase_exact_draws"] = draws
            report["search_tablebase_errors"] = errors
            report["search_tablebase_decisive_cutoffs"] = (
                native_search.tablebase_decisive_cutoffs()
            )
        except Exception as error:  # reporting must never fail a search
            report["search_tablebase_reason"] = f"counters unavailable: {error}"
    return report


def checked_search_provenance(engine: Engine) -> dict[str, object]:
    """Provenance of the last search; a selected NNUE must really have been used."""

    provenance = engine_search_provenance(engine)
    if GUI_NNUE_MODEL_OVERRIDE is not None and (
        not provenance["nnue_enabled"] or provenance["native_error"]
        or provenance["search_backend"] == "python-fallback"
    ):
        raise RuntimeError(f"NNUE search unavailable: {provenance['native_error']}")
    return provenance


def _close_engine_resources(engine: Engine) -> None:
    detach_search_tablebase(engine)
    engine.clockless_tablebase = None  # the shared set is closed by close_global_engine
    if getattr(engine, "native_endgame_search", None) is not None:
        engine.native_endgame_search.close()
        engine.native_endgame_search = None
    if getattr(engine, "native_endgame_tablebase", None) is not None:
        engine.native_endgame_tablebase.close()
        engine.native_endgame_tablebase = None
    if engine.native_search is not None:
        engine.native_search.close()
    for tablebase in engine.ranked_tablebases.values():
        tablebase.close()
    if engine.native_tablebase is not None:
        engine.native_tablebase.close()


def native_backend_label(native_search) -> str:
    """Name the native search backend for provenance and UCI reporting."""

    if native_search is None:
        return "unavailable"
    if isinstance(native_search, NativeLazySmpSearch):
        return "native-lazy-smp"
    if isinstance(native_search, ParallelNativeSearch):
        return "native-root-split"
    return "native-single"


def _create_native_search(
    native_dll: Path,
    *,
    threads: int,
    hash_mb: int,
    nnue_model: Path | None = None,
):
    """Create only the search resource for one GUI Threads/Hash setting.

    Above one Thread, a DLL built with native Lazy SMP (RC-2) searches with
    all Threads over one shared TT; older DLLs keep the root split.
    """

    if threads > 1 and native_lazy_smp_available(native_dll):
        return NativeLazySmpSearch(
            native_dll,
            threads=threads,
            hash_mb=hash_mb,
            nnue_model=nnue_model,
        )
    tt_entry_bytes = native_tt_entry_bytes(native_dll)
    hash_power = hash_power_for_megabytes(
        hash_mb,
        partitions=threads,
        entry_bytes=tt_entry_bytes,
    )
    if threads == 1:
        return NativeSearch(
            native_dll,
            hash_power=hash_power,
            persistent=True,
            nnue_model=nnue_model,
        )
    return ParallelNativeSearch(
        native_dll,
        threads=threads,
        hash_mb=hash_mb,
        nnue_model=nnue_model,
    )


def _native_search_provenance(
    native_dll: Path,
    native_search,
    native_search_error: str | None,
) -> dict[str, object]:
    if not native_dll.is_file():
        return {
            "native_library": None,
            "native_library_sha256": None,
            "native_search_abi": None,
            "_native_load_error": native_search_error,
        }
    resolved = native_dll.resolve()
    try:
        digest = _sha256_file(resolved)
    except OSError as error:
        digest = None
        if native_search_error is None:
            native_search_error = f"cannot fingerprint native DLL: {error}"
    return {
        "native_library": str(resolved),
        "native_library_sha256": digest,
        "selected_isa_tier": None if GUI_RELEASE is None else GUI_RELEASE.get("selected_isa_tier"),
        "native_search_abi": getattr(native_search, "abi_version", None),
        "nnue_enabled": bool(getattr(native_search, "nnue_enabled", False)),
        "nnue_feature_abi": getattr(native_search, "nnue_feature_abi", None),
        "nnue_model": (
            None
            if getattr(native_search, "nnue_model_path", None) is None
            else str(native_search.nnue_model_path)
        ),
        "nnue_model_sha256": getattr(native_search, "nnue_model_sha256", None),
        "nnue_source_model_sha256": getattr(
            native_search,
            "nnue_source_model_sha256",
            None,
        ),
        "_native_load_error": native_search_error,
    }


def start_native_tablebase_warmup() -> threading.Thread | None:
    """Load the immutable artifact without holding the engine/search lock."""
    return TB3_SERVICE.start()


def _attach_native_tablebase(engine: Engine, tablebase: CompactTablebase) -> None:
    """Attach one immutable TB3 oracle at a serialized engine boundary."""

    engine.native_tablebase = tablebase
    engine._distance.native = tablebase
    engine._distance._dtm_cache.clear()
    engine._distance._dtr_cache.clear()


def _ensure_tb3(engine: Engine) -> bool:
    """Attach already loaded TB3 bytes only; never wait, read or solve."""
    if engine.native_tablebase is not None:
        return True
    start_native_tablebase_warmup()
    tablebase = TB3_SERVICE.ready()
    if tablebase is None:
        return False
    _attach_native_tablebase(engine, tablebase)
    return True


def ensure_native_tablebase_ready(engine: Engine) -> bool:
    """Attach already loaded bytes only; never wait, read or solve in a request.

    TB3 is also what the main-search tablebase waits for, so the moment its
    bytes are attached here (warm-up, ``isready`` or the first request after
    the load finished) the search tablebase is attached as well.
    """
    ready = _ensure_tb3(engine)
    if ready:
        ensure_search_tablebase(engine)
    return ready


def _native_endgame_owner(engine: Engine) -> NativeEndgameTablebase:
    """The one native tablebase set of an engine, made once TB3 is attached.

    The native endgame search and the main search borrow the same set, so the
    mapped TB4--TB6 files are opened once. Raises when it cannot be made.
    """

    owner = getattr(engine, "native_endgame_tablebase", None)
    if owner is not None:
        return owner
    nnue = bool(getattr(engine.native_search, "nnue_enabled", False))
    library = Path(
        getattr(engine, "native_endgame_library", None)
        or configured_gui_native_endgame_library(nnue=nnue)
    ).resolve()
    if not library.is_file():
        raise FileNotFoundError(f"native endgame library unavailable: {library}")
    ranked_paths = tuple(
        tablebase.path
        for pieces, tablebase in sorted(engine.ranked_tablebases.items())
        if pieces in (4, 5, 6) and Path(tablebase.path).is_file()
    )
    owner = NativeEndgameTablebase(
        engine.native_tablebase,
        library=library,
        ranked_paths=ranked_paths,
        no_progress_plies=tablebase_horizon(engine.rules),
    )
    engine.native_endgame_tablebase = owner
    engine.native_endgame_library = library
    return owner


def ensure_native_endgame_ready(engine: Engine) -> bool:
    """Create the isolated C3 session after immutable TB bytes are available.

    This function is called only for an explicitly enabled capability and an
    endgame/transition root. It never replaces the Python TB oracle or the
    production native search resource; failures are recorded on the Engine so
    the request can fall back visibly.
    """
    if not getattr(engine, "native_endgame_enabled", False):
        return False
    if getattr(engine, "native_endgame_search", None) is not None:
        return True
    if engine.native_tablebase is None and not ensure_native_tablebase_ready(engine):
        engine.last_native_error = "TB3 is not ready for native endgame search"
        return False
    nnue = bool(getattr(engine.native_search, "nnue_enabled", False))
    try:
        owner = _native_endgame_owner(engine)
        nnue_model = (
            getattr(engine.native_search, "nnue_model_path", None)
            if nnue else None
        )
        threads = int(getattr(engine.native_search, "threads", 1))
        if threads > 1:
            search = ParallelNativeEndgameSearch(
                owner,
                threads=threads,
                nnue_model=nnue_model,
            )
        else:
            search = NativeEndgameSearch(
                owner,
                nnue_model=nnue_model,
            )
    except Exception as error:
        engine.last_native_error = str(error)
        return False
    engine.native_endgame_search = search
    engine.native_endgame_evaluator = search.evaluator
    engine.last_native_error = None
    return True


def _search_tablebase_capable(native_search) -> bool:
    """True only for a search whose DLL returns exact tablebase WDL results.

    A DLL without MAKHOS_SEARCH_TB_WDL (or a draw-only build) searches exactly
    as before, so it never gets a tablebase. ``is True`` keeps test doubles out.
    """

    return (
        native_search is not None
        and getattr(native_search, "supports_tablebase_draw", False) is True
        and getattr(native_search, "supports_tablebase_wdl", False) is True
    )


def _search_tablebase_target(engine: Engine):
    return getattr(engine, "search_tablebase_target", None)


def _set_search_tablebase_status(engine: Engine, status: str, reason: str | None = None) -> None:
    engine.search_tablebase_status = status
    engine.search_tablebase_reason = reason


def detach_search_tablebase(engine: Engine) -> None:
    """Detach before the search object or the tablebase owner is closed.

    A closed search detaches itself too; calling this first keeps the order
    explicit: the native probe stops using the mapped set before its owner
    can release it.
    """

    target = _search_tablebase_target(engine)
    engine.search_tablebase_target = None
    if target is None:
        return
    try:
        target.detach_tablebase()
    except Exception as error:  # a closed search already dropped it
        print(f"Notice: tablebase detach failed: {error}", file=sys.stderr)


def _fail_search_tablebase(engine: Engine, native_search, reason: str) -> None:
    """Play on without the tablebase for this search object; say why."""

    detach_search_tablebase(engine)
    engine.search_tablebase_failed_for = native_search
    _set_search_tablebase_status(engine, "failed", reason)
    print(f"Notice: search tablebase disabled: {reason}", file=sys.stderr)


def ensure_search_tablebase(engine: Engine) -> bool:
    """Attach the ranked 4-6 piece tablebases to the main native search.

    Never raises and never waits: it needs TB3 bytes that are already loaded
    (it starts that background load when nobody has) and otherwise returns
    False so the request searches without the tablebase, exactly as a DLL
    without the feature does. It is repeated before every searched root and at
    every ``ensure_native_tablebase_ready``, so a search object recreated by a
    Threads/Hash change gets the tablebase again at the next call.
    ``search_tablebase_status``/``_reason`` on the engine, and
    ``engine_search_provenance``, say what happened.
    """

    try:
        return _ensure_search_tablebase(engine)
    except Exception as error:
        native_search = getattr(engine, "native_search", None)
        _fail_search_tablebase(engine, native_search, str(error) or type(error).__name__)
        return False


def _desired_search_tablebase(engine: Engine) -> str:
    """clockless under clockless rules (unless disabled), else the np80 set."""

    return "clockless" if is_clockless(engine.rules) and clockless_tablebase_enabled() else "np80"


def _ensure_search_tablebase(engine: Engine) -> bool:
    native_search = engine.native_search
    desired = _desired_search_tablebase(engine)
    if native_search is not None and _search_tablebase_target(engine) is native_search:
        if getattr(engine, "search_tablebase_kind", "np80") == desired:
            return _audit_search_tablebase(engine, native_search)
        detach_search_tablebase(engine)  # the rules changed which tables apply
    # The search object was replaced (its close detached it) or never attached.
    engine.search_tablebase_target = None
    if native_search is None:
        _set_search_tablebase_status(engine, "inactive", "no native search")
        return False
    if not _search_tablebase_capable(native_search):
        _set_search_tablebase_status(
            engine, "unsupported", "the native search DLL has no tablebase WDL probes"
        )
        return False
    if desired == "clockless":
        return _attach_clockless_search_tablebase(engine, native_search)
    if not getattr(engine, "native_endgame_enabled", False):
        _set_search_tablebase_status(engine, "disabled", "native endgame is disabled")
        return False
    if getattr(engine, "search_tablebase_failed_for", None) is native_search:
        return False  # keep the first failure's reason until the search is recreated
    missing = [
        pieces for pieces in SEARCH_TABLEBASE_PIECES
        if pieces not in engine.ranked_tablebases
        or not Path(engine.ranked_tablebases[pieces].path).is_file()
    ]
    if missing:
        _set_search_tablebase_status(
            engine, "unavailable",
            "ranked tablebase files missing for " + ", ".join(map(str, missing)) + " pieces",
        )
        return False
    if not _ensure_tb3(engine):
        _set_search_tablebase_status(
            engine, "waiting", "TB3 is not loaded yet; searching without the tablebase"
        )
        return False
    owner = _native_endgame_owner(engine)
    if owner.no_progress_plies != tablebase_horizon(engine.rules):
        raise ValueError("tablebase horizon differs from the rules' no-progress limit")
    native_search.attach_tablebase(owner)
    engine.search_tablebase_target = native_search
    engine.search_tablebase_kind = "np80"
    _set_search_tablebase_status(engine, "attached")
    return True


def _attach_clockless_search_tablebase(engine: Engine, native_search) -> bool:
    """Attach the clockless tables; never the np80 set under clockless rules."""

    if getattr(native_search, "supports_tablebase_clockless", False) is not True:
        _set_search_tablebase_status(
            engine, "unsupported", "the native search DLL has no clockless tablebase probe"
        )
        return False
    if getattr(engine, "search_tablebase_failed_for", None) is native_search:
        return False
    tables = ensure_clockless_tablebase(engine)
    if tables is None:
        _set_search_tablebase_status(
            engine, "unavailable",
            f"clockless tables unavailable: {getattr(engine, 'clockless_tablebase_error', None)}",
        )
        return False
    native_search.attach_tablebase(tables)
    engine.search_tablebase_target = native_search
    engine.search_tablebase_kind = "clockless"
    _set_search_tablebase_status(engine, "attached")
    return True


def _audit_search_tablebase(engine: Engine, native_search) -> bool:
    """Drop the tablebase after a probe error or a rules change; keep playing."""

    if getattr(engine, "search_tablebase_kind", "np80") == "clockless":
        if getattr(engine, "clockless_tablebase", None) is None or not is_clockless(engine.rules):
            _fail_search_tablebase(engine, native_search, "clockless tables no longer attached")
            return False
    else:
        owner = getattr(engine, "native_endgame_tablebase", None)
        if owner is None or owner.no_progress_plies != tablebase_horizon(engine.rules):
            _fail_search_tablebase(engine, native_search, "tablebase no longer matches the rules")
            return False
    errors = native_search.tablebase_counters()[2]
    if errors:
        _fail_search_tablebase(engine, native_search, f"{errors} tablebase probe errors during search")
        return False
    return True


def prepare_root_search(engine: Engine, state) -> bool | None:
    """Attach the endgame resources a root needs before it is searched.

    Returns None when the root needs none, True when they are attached, and
    False when TB3 is not loaded: such a root must not silently fall back to
    expensive or incomplete Python solving. 4..6 -> 3 transitions count as
    endgame roots; a forced move needs nothing.
    """

    choices = len(legal_moves(state))
    if is_clockless(engine.rules) and clockless_tablebase_enabled():
        # Clockless rules: the clockless tables answer <=6-piece roots and the
        # main search probes them; TB3, np80 and the C4 endgame search stay unused.
        tables = ensure_clockless_tablebase(engine)
        if choices > 1:
            ensure_search_tablebase(engine)
        pieces = sum(piece != EMPTY for piece in state.board)
        if pieces <= 6 and choices > 1:
            return tables is not None
        return None
    if choices > 1:
        ensure_search_tablebase(engine)  # non-blocking; a forced root needs no search
    regular_endgame = (
        sum(piece != EMPTY for piece in state.board)
        <= max((3, *engine.ranked_tablebases))
        and choices > 1
    )
    native_endgame_position = (
        engine.native_endgame_enabled
        and choices > 1
        and is_native_endgame_position(state)
    )
    if not (regular_endgame or native_endgame_position):
        return None
    if not ensure_native_tablebase_ready(engine):
        return False
    if native_endgame_position:
        # The candidate is created only after TB3 is ready. If it is
        # unavailable, Engine.search performs a visible Python fallback and
        # provenance reports the reason.
        ensure_native_endgame_ready(engine)
    return True


def close_global_engine() -> None:
    """Close GUI-owned native search and tablebase resources."""

    global GLOBAL_ENGINE, GLOBAL_ENGINE_CONFIG, GLOBAL_ENGINE_PROVENANCE
    with ENGINE_SEARCH_LOCK:
        if GLOBAL_ENGINE is not None:
            _close_engine_resources(GLOBAL_ENGINE)
        GLOBAL_ENGINE = None
        GLOBAL_ENGINE_CONFIG = None
        GLOBAL_ENGINE_PROVENANCE = None
        TB3_SERVICE.close()
        _close_clockless_tablebase()


def get_default_engine(
    *,
    threads: int = DEFAULT_ENGINE_THREADS,
    hash_mb: int = DEFAULT_ENGINE_HASH_MB,
    rules_profile: str = "project",
    native_endgame: bool | None = None,
    native_endgame_library: str | Path | None = None,
) -> Engine:
    """Return the GUI engine configured with real Threads and total Hash."""

    global GLOBAL_ENGINE, GLOBAL_ENGINE_CONFIG, GLOBAL_ENGINE_PROVENANCE
    if not 1 <= threads <= MAX_PARALLEL_NATIVE_THREADS:
        raise ValueError(f"threads must be in 1..{MAX_PARALLEL_NATIVE_THREADS}")
    if not MIN_ENGINE_HASH_MB <= hash_mb <= MAX_ENGINE_HASH_MB:
        raise ValueError(f"hash_mb must be in {MIN_ENGINE_HASH_MB}..{MAX_ENGINE_HASH_MB}")
    if rules_profile not in RULE_PROFILES:
        raise ValueError("unsupported rules profile")
    rules = RULE_PROFILES[rules_profile]
    native_dll = configured_gui_native_library()
    nnue_model = GUI_NNUE_MODEL_OVERRIDE
    configured_endgame = GUI_NATIVE_ENDGAME_ENABLED_OVERRIDE
    endgame_enabled = (
        DEFAULT_NATIVE_ENDGAME_ENABLED
        if native_endgame is None and configured_endgame is None
        else configured_endgame
        if native_endgame is None
        else bool(native_endgame)
    )
    if native_endgame_library is not None:
        endgame_enabled = True
    endgame_library = (
        None
        if native_endgame_library is None
        else str(Path(native_endgame_library).resolve())
    )
    if nnue_model is not None and not native_dll.is_file():
        raise RuntimeError(f"NNUE library unavailable: {native_dll}")
    config = (
        threads,
        hash_mb,
        rules_profile,
        str(native_dll.resolve()),
        None if nnue_model is None else str(nnue_model.resolve()),
        bool(endgame_enabled),
        endgame_library,
    )
    if GLOBAL_ENGINE is None:
        ranked = []
        for tb_path in (
            "build/tb4_np80.compact.bin",
            "build/tb5_np80.compact.bin",
            "build/tb6_np80.compact.bin",
        ):
            absolute_tb_path = PROJECT_ROOT / tb_path
            if absolute_tb_path.exists():
                try:
                    ranked.append(RankedTablebase(absolute_tb_path))
                except Exception as err:
                    print(f"Notice: could not load tablebase {tb_path}: {err}", file=sys.stderr)

        native_search = None
        native_search_error = None
        if native_dll.exists():
            try:
                native_search = _create_native_search(
                    native_dll,
                    threads=threads,
                    hash_mb=hash_mb,
                    nnue_model=nnue_model,
                )
            except Exception as err:
                if nnue_model is not None:
                    for tablebase in ranked:
                        tablebase.close()
                    raise RuntimeError(f"NNUE initialization failed: {err}") from err
                print(f"Notice: could not load native search {native_dll}: {err}", file=sys.stderr)
                native_search_error = str(err)

        GLOBAL_ENGINE = Engine(
            rules=rules,
            ranked_tablebases=ranked,
            native_tablebase=None,
            native_search=native_search,
            native_endgame_enabled=endgame_enabled,
        )
        GLOBAL_ENGINE.native_endgame_library = (
            None if endgame_library is None else Path(endgame_library)
        )
        GLOBAL_ENGINE.native_endgame_tablebase = None
        GLOBAL_ENGINE.native_endgame_evaluator = None
        GLOBAL_ENGINE_CONFIG = config
        GLOBAL_ENGINE_PROVENANCE = _native_search_provenance(
            native_dll,
            native_search,
            native_search_error,
        )
        if native_search_error is not None:
            GLOBAL_ENGINE.last_native_error = native_search_error
    elif GLOBAL_ENGINE_CONFIG != config:
        old_threads, old_hash_mb, old_rules_profile, old_native_dll, old_nnue_model, \
            old_endgame_enabled, old_endgame_library = GLOBAL_ENGINE_CONFIG
        native_search_error = None
        if (
            threads,
            hash_mb,
            str(native_dll.resolve()),
            None if nnue_model is None else str(nnue_model.resolve()),
        ) != (old_threads, old_hash_mb, old_native_dll, old_nnue_model):
            replacement = None
            if native_dll.exists():
                try:
                    replacement = _create_native_search(
                        native_dll,
                        threads=threads,
                        hash_mb=hash_mb,
                        nnue_model=nnue_model,
                    )
                except Exception as err:
                    if nnue_model is not None:
                        raise RuntimeError(f"NNUE reconfiguration failed: {err}") from err
                    print(
                        f"Notice: could not reconfigure native search {native_dll}: {err}",
                        file=sys.stderr,
                    )
                    native_search_error = str(err)
            previous = GLOBAL_ENGINE.native_search
            detach_search_tablebase(GLOBAL_ENGINE)
            GLOBAL_ENGINE.native_search = replacement
            if previous is not None:
                previous.close()
        if (
            bool(endgame_enabled) != old_endgame_enabled
            or endgame_library != old_endgame_library
            or (old_endgame_enabled and old_nnue_model != config[4])
        ):
            detach_search_tablebase(GLOBAL_ENGINE)
            if getattr(GLOBAL_ENGINE, "native_endgame_search", None) is not None:
                GLOBAL_ENGINE.native_endgame_search.close()
            if getattr(GLOBAL_ENGINE, "native_endgame_tablebase", None) is not None:
                GLOBAL_ENGINE.native_endgame_tablebase.close()
            GLOBAL_ENGINE.native_endgame_search = None
            GLOBAL_ENGINE.native_endgame_tablebase = None
            GLOBAL_ENGINE.search_tablebase_failed_for = None  # a new owner may succeed
            GLOBAL_ENGINE.native_endgame_library = (
                None if endgame_library is None else Path(endgame_library)
            )
            GLOBAL_ENGINE.native_endgame_evaluator = None
        elif old_rules_profile != rules_profile and GLOBAL_ENGINE.native_search is not None:
            # Persistent TT values are not portable between repetition rules.
            GLOBAL_ENGINE.native_search.clear()

        GLOBAL_ENGINE.rules = rules
        GLOBAL_ENGINE._tt.clear()
        GLOBAL_ENGINE._move_hints.clear()
        GLOBAL_ENGINE._exact_failed.clear()
        GLOBAL_ENGINE.last_search_backend = "unsearched"
        GLOBAL_ENGINE.last_native_error = native_search_error
        GLOBAL_ENGINE_CONFIG = config
        GLOBAL_ENGINE_PROVENANCE = _native_search_provenance(
            native_dll,
            GLOBAL_ENGINE.native_search,
            native_search_error,
        )
    return GLOBAL_ENGINE


class EngineSession:
    """Instance-scoped engine lifecycle container (no shared module globals).

    Enables parallel tests, multi-engine arena matches, and self-play workers
    within one Python process without colliding on ``GLOBAL_ENGINE`` or
    module-level overrides.
    """

    def __init__(
        self,
        *,
        native_library: str | Path | None = None,
        nnue_model: str | Path | None = None,
        native_endgame: bool = DEFAULT_NATIVE_ENDGAME_ENABLED,
        native_endgame_library: str | Path | None = None,
        rules_profile: str = "project",
    ) -> None:
        if native_library is None and nnue_model is not None:
            raise ValueError("nnue_model requires an explicit native_library")
        if rules_profile not in RULE_PROFILES:
            raise ValueError(
                "rules_profile must be project, external-no-repetition or invincible2"
            )
        self.native_library: Path | None = (
            None if native_library is None else Path(native_library).resolve()
        )
        self.nnue_model: Path | None = (
            None if nnue_model is None else Path(nnue_model).resolve()
        )
        self.native_endgame: bool = bool(native_endgame or native_endgame_library is not None)
        self.native_endgame_library: Path | None = (
            None if native_endgame_library is None else Path(native_endgame_library).resolve()
        )
        self.rules_profile: str = rules_profile
        self.search_lock = threading.RLock()
        self.engine: Engine | None = None
        self.config: tuple[int, int, str, str, str | None, bool, str | None] | None = None
        self.provenance: dict[str, object] | None = None

    def get_engine(
        self,
        *,
        threads: int = DEFAULT_ENGINE_THREADS,
        hash_mb: int = DEFAULT_ENGINE_HASH_MB,
        rules_profile: str | None = None,
    ) -> Engine:
        profile_name = self.rules_profile if rules_profile is None else rules_profile
        if profile_name not in RULE_PROFILES:
            raise ValueError(
                "rules_profile must be project, external-no-repetition or invincible2"
            )
        rules = RULE_PROFILES[profile_name]
        native_dll = self.native_library or production_native_library()
        endgame_lib = (
            None
            if self.native_endgame_library is None
            else str(self.native_endgame_library)
        )
        config = (
            threads,
            hash_mb,
            profile_name,
            str(native_dll.resolve()),
            None if self.nnue_model is None else str(self.nnue_model.resolve()),
            self.native_endgame,
            endgame_lib,
        )
        with self.search_lock:
            if self.engine is None or self.config != config:
                self._close_locked()
                native_search = None
                native_error = None
                if native_dll.exists():
                    try:
                        native_search = _create_native_search(
                            native_dll,
                            threads=threads,
                            hash_mb=hash_mb,
                            nnue_model=self.nnue_model,
                        )
                    except Exception as err:
                        if self.nnue_model is not None:
                            raise RuntimeError(f"NNUE startup failed: {err}") from err
                        native_error = str(err)
                self.engine = Engine(
                    rules=rules,
                    exact_piece_limit=2,
                    native_tablebase=None,
                    native_search=native_search,
                    native_endgame_enabled=self.native_endgame,
                )
                self.engine.native_endgame_library = self.native_endgame_library
                if native_error is not None:
                    self.engine.last_native_error = native_error
                self.config = config
                self.provenance = _native_search_provenance(
                    native_dll, native_search, native_error
                )
            return self.engine

    def _close_locked(self) -> None:
        if self.engine is not None:
            detach_search_tablebase(self.engine)
            if self.engine.native_search is not None:
                self.engine.native_search.close()
            if getattr(self.engine, "native_endgame_search", None) is not None:
                self.engine.native_endgame_search.close()
            if getattr(self.engine, "native_endgame_tablebase", None) is not None:
                self.engine.native_endgame_tablebase.close()
            self.engine = None
        self.config = None
        self.provenance = None

    def close(self) -> None:
        with self.search_lock:
            self._close_locked()

    def __enter__(self) -> "EngineSession":
        return self

    def __exit__(self, *_args) -> None:
        self.close()
