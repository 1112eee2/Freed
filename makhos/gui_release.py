"""Hash-bound GUI release selection; failed verification never selects HCE."""
from __future__ import annotations

import ctypes
import hashlib
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
INSTALLED_DATA_ROOT = Path(sys.prefix) / "share/freed"
DEFAULT_POINTER = ROOT / "config/gui_release.json"


def resolve_default_release_location(
    *,
    root: Path = ROOT,
    data_root: Path | None = None,
) -> tuple[Path, Path]:
    """Return ``(pointer, root)`` for a source checkout or non-editable install."""
    checkout_pointer = root / "config/gui_release.json"
    if checkout_pointer.is_file():
        return checkout_pointer, root
    installed_root = INSTALLED_DATA_ROOT if data_root is None else data_root
    installed_pointer = installed_root / "config/gui_release.json"
    if installed_pointer.is_file():
        return installed_pointer, installed_root
    return checkout_pointer, root

# Universal x86-64 ISA tiers ordered from highest to lowest priority.
ISA_TIERS: tuple[str, ...] = (
    "avx512vnni",
    "avxvnni",
    "bmi2",
    "avx2",
    "sse41-popcnt",
    "x86-64",
)
ISA_ENV_VAR = "FREED_ISA_TIER"


def sha256(path: Path) -> str:
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest().upper()


def contained_path(root: Path, name: str) -> Path:
    path = (root / name).resolve()
    if not path.is_relative_to(root.resolve()):
        raise ValueError(f"Release path escapes project: {name}")
    return path


def _detect_host_isa_fallback() -> str:
    """Conservative pure-Python ISA detection when makhos_cpuid is absent.

    Deliberately never selects ``bmi2`` without CPUID (cannot verify the AMD
    Zen 1/2 slow-PEXT guard) and never selects AVX-VNNI/AVX-512 without XCR0.
    """
    if sys.platform == "win32":
        try:
            kernel32 = ctypes.windll.kernel32
            if kernel32.IsProcessorFeaturePresent(40):  # PF_AVX2_INSTRUCTIONS_AVAILABLE
                return "avx2"
            if (
                kernel32.IsProcessorFeaturePresent(37)  # PF_SSE4_1_INSTRUCTIONS_AVAILABLE
                and kernel32.IsProcessorFeaturePresent(38)  # PF_SSE4_2_INSTRUCTIONS_AVAILABLE
            ):
                return "sse41-popcnt"
        except Exception:
            return "x86-64"
        return "x86-64"
    cpuinfo = Path("/proc/cpuinfo")
    if cpuinfo.is_file():
        try:
            text = cpuinfo.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            return "x86-64"
        flags: set[str] = set()
        for line in text.splitlines():
            if line.lower().startswith("flags"):
                parts = line.split(":", 1)
                if len(parts) == 2:
                    flags.update(parts[1].split())
                break
        if {"avx2", "bmi1", "fma", "popcnt", "movbe"}.issubset(flags):
            return "avx2"
        if {"sse4_1", "sse4_2", "ssse3", "popcnt"}.issubset(flags):
            return "sse41-popcnt"
    return "x86-64"


def detect_host_isa_tier(cpuid_helper: Path | None = None) -> str:
    """Detect the highest safe x86-64 ISA tier for this host."""
    if cpuid_helper is not None:
        helper = ctypes.CDLL(str(cpuid_helper.resolve()))
        helper.makhos_detect_isa_tier.argtypes = []
        helper.makhos_detect_isa_tier.restype = ctypes.c_char_p
        raw = helper.makhos_detect_isa_tier()
        if not raw:
            raise ValueError("CPUID helper returned empty ISA tier")
        tier = raw.decode("ascii").strip().lower()
        if tier not in ISA_TIERS:
            raise ValueError(f"CPUID helper returned unsupported ISA tier: {tier}")
        return tier
    return _detect_host_isa_fallback()


def _normalize_isa_override(isa_tier: str | None) -> str | None:
    raw = isa_tier if isa_tier is not None else os.environ.get(ISA_ENV_VAR)
    if raw is None:
        return None
    if not isinstance(raw, str):
        raise ValueError("ISA tier must be a string")
    cleaned = raw.strip().lower()
    if not cleaned or cleaned == "auto":
        return None
    return cleaned


def _verify_cpuid_helper(root: Path, manifest: dict, config: dict) -> Path | None:
    spec = config.get("cpuid_helper")
    if spec is None:
        spec = manifest.get("cpuid_helper")
    if spec is None:
        return None
    if isinstance(spec, dict):
        helper_name = spec.get("path")
        expected_sha = spec.get("sha256")
    elif isinstance(spec, str):
        helper_name = spec
        expected_sha = config.get("cpuid_helper_sha256") or manifest.get("cpuid_helper_sha256")
    else:
        raise ValueError("Invalid cpuid_helper entry in release manifest")
    if not isinstance(helper_name, str) or not helper_name or not isinstance(expected_sha, str) or not expected_sha:
        raise ValueError("Release cpuid_helper must provide path and sha256")
    artifact = contained_path(root, helper_name)
    if sha256(artifact) != expected_sha.upper():
        raise ValueError(f"GUI release cpuid_helper checksum mismatch: {artifact}")
    return artifact


def _fallback_order_for(tier: str) -> tuple[str, ...]:
    if tier in ISA_TIERS:
        return ISA_TIERS[ISA_TIERS.index(tier):]
    if tier == "znver3":
        return ("znver3",) + ISA_TIERS[ISA_TIERS.index("bmi2"):]
    return (tier,)


def _verify_variant_entry(root: Path, label: str, entry: object) -> tuple[Path, str]:
    if not isinstance(entry, dict):
        raise ValueError(f"Invalid {label} variant entry")
    rel_path = entry.get("path")
    expected_sha = entry.get("sha256")
    if not isinstance(rel_path, str) or not rel_path or not isinstance(expected_sha, str) or not expected_sha:
        raise ValueError(f"Release {label} variant missing path or sha256")
    artifact = contained_path(root, rel_path)
    expected_upper = expected_sha.upper()
    if sha256(artifact) != expected_upper:
        raise ValueError(f"GUI release {label} checksum mismatch: {artifact}")
    return artifact, expected_upper


def _select_variant(
    variants: object,
    *,
    label: str,
    requested_tier: str | None,
    host_tier: str | None,
) -> tuple[str, object]:
    if not isinstance(variants, dict) or not variants:
        raise ValueError(f"Release {label}_variants must be a non-empty object")
    if requested_tier is not None:
        if requested_tier not in variants:
            available = ", ".join(variants.keys())
            raise ValueError(
                f"Requested ISA tier '{requested_tier}' not in {label}_variants ({available})"
            )
        return requested_tier, variants[requested_tier]
    assert host_tier is not None
    for candidate in _fallback_order_for(host_tier):
        if candidate in variants:
            return candidate, variants[candidate]
    available = ", ".join(variants.keys())
    raise ValueError(
        f"No compatible {label} variant for host ISA '{host_tier}' (available: {available})"
    )


def load_release(
    pointer: Path = DEFAULT_POINTER,
    *,
    root: Path = ROOT,
    profile: str | None = None,
    isa_tier: str | None = None,
) -> dict | None:
    if pointer == DEFAULT_POINTER and root == ROOT and not pointer.is_file():
        pointer, root = resolve_default_release_location(root=root)
    if not pointer.is_file():
        if pointer == DEFAULT_POINTER and profile is None:
            return None  # An unconfigured development checkout retains HCE.
        raise FileNotFoundError(f"GUI release pointer not found: {pointer}")
    selection = json.loads(pointer.read_text(encoding="utf-8"))
    if selection.get("format") != "thai-makhos-gui-release-pointer-v1":
        raise ValueError("Invalid GUI release pointer")
    manifest_path = contained_path(root, selection["manifest"])
    digest = sha256(manifest_path)
    if digest != selection["manifest_sha256"]:
        raise ValueError("GUI release manifest checksum mismatch")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("format") != "thai-makhos-gui-release-v1":
        raise ValueError("Unsupported GUI release format")
    selected = profile or selection["profile"]
    if selected not in ("nnue", "hce"):
        raise ValueError("GUI profile must be nnue or hce")
    config = dict(manifest["profiles"][selected])
    if config["nnue_enabled"] != (selected == "nnue"):
        raise ValueError("Release evaluator and profile disagree")

    requested_isa = _normalize_isa_override(isa_tier)
    cpuid_helper = _verify_cpuid_helper(root, manifest, config)
    selected_isa_tier: str | None = None
    detected_host_isa_tier: str | None = None

    library_variants = config.get("native_library_variants")
    if library_variants is not None:
        if requested_isa is None:
            detected_host_isa_tier = detect_host_isa_tier(cpuid_helper)
        selected_isa_tier, chosen_entry = _select_variant(
            library_variants,
            label="native_library",
            requested_tier=requested_isa,
            host_tier=detected_host_isa_tier,
        )
        artifact, verified_sha = _verify_variant_entry(root, "native_library", chosen_entry)
        config["native_library"] = artifact
        config["native_library_sha256"] = verified_sha
    else:
        if requested_isa is not None:
            raise ValueError(
                f"ISA tier override '{requested_isa}' requires a release with native_library_variants"
            )
        name = config["native_library"]
        if name is None:
            raise ValueError("Release missing native_library")
        artifact = contained_path(root, name)
        if sha256(artifact) != config["native_library_sha256"]:
            raise ValueError(f"GUI release native_library checksum mismatch: {artifact}")
        config["native_library"] = artifact

    model_name = config["nnue_model"]
    if model_name is None:
        if selected == "nnue":
            raise ValueError("Release missing nnue_model")
    else:
        model_artifact = contained_path(root, model_name)
        if sha256(model_artifact) != config["nnue_model_sha256"]:
            raise ValueError(f"GUI release nnue_model checksum mismatch: {model_artifact}")
        config["nnue_model"] = model_artifact

    # A release whose search DLL needs a matching endgame DLL (RC-2: C4 built for NNUE v2b) names
    # it here (or via native_endgame_library_variants); older releases omit it and keep the default.
    endgame_variants = config.get("native_endgame_library_variants")
    if endgame_variants is not None:
        endgame_anchor = selected_isa_tier
        if endgame_anchor is None:
            if requested_isa is not None:
                endgame_anchor = requested_isa
            else:
                if detected_host_isa_tier is None:
                    detected_host_isa_tier = detect_host_isa_tier(cpuid_helper)
                endgame_anchor = detected_host_isa_tier
        if not isinstance(endgame_variants, dict) or not endgame_variants:
            raise ValueError("Release native_endgame_library_variants must be a non-empty object")
        endgame_entry = None
        if endgame_anchor in endgame_variants:
            endgame_entry = endgame_variants[endgame_anchor]
        else:
            for candidate in _fallback_order_for(endgame_anchor):
                if candidate in endgame_variants:
                    endgame_entry = endgame_variants[candidate]
                    break
        if endgame_entry is None:
            available = ", ".join(endgame_variants.keys())
            raise ValueError(
                f"No compatible native_endgame_library variant for ISA '{endgame_anchor}' (available: {available})"
            )
        endgame_artifact, endgame_sha = _verify_variant_entry(
            root, "native_endgame_library", endgame_entry
        )
        config["native_endgame_library"] = endgame_artifact
        config["native_endgame_library_sha256"] = endgame_sha
    else:
        endgame = config.get("native_endgame_library")
        if endgame is not None:
            endgame_artifact = contained_path(root, endgame)
            if sha256(endgame_artifact) != config["native_endgame_library_sha256"]:
                raise ValueError(
                    f"GUI release native_endgame_library checksum mismatch: {endgame_artifact}"
                )
        config["native_endgame_library"] = None if endgame is None else endgame_artifact

    if sha256(root / "RULESET.json") != manifest["rules_sha256"]:
        raise ValueError("GUI release rules checksum mismatch")
    # The full hashes are verified during release freeze/smoke. Startup checks
    # presence/size without rereading 5 GB and delaying the browser.
    for table in manifest["tablebases"]:
        path = contained_path(root, table["path"])
        if not path.is_file():
            raise FileNotFoundError(
                f"Tablebase file missing: {path}. Download it from the release "
                "page and place it in the build folder."
            )
        if path.stat().st_size != table["bytes"]:
            raise ValueError(f"GUI release tablebase size mismatch: {path}")
    release = {
        **config,
        "release_id": manifest["release_id"],
        "profile": selected,
        "manifest_sha256": digest,
        "settings": manifest["settings"],
        "tablebases": manifest["tablebases"],
        "selected_isa_tier": selected_isa_tier,
        "detected_host_isa_tier": detected_host_isa_tier,
        "cpuid_helper": cpuid_helper,
    }
    # Optional: where the invincible2 profile finds the clockless tables (an
    # absolute path or one relative to the project; null keeps the np80 tables).
    # The files are checked when they are opened, not here.
    if "clockless_tablebase_dir" in selection:
        directory = selection["clockless_tablebase_dir"]
        if directory is not None and (not isinstance(directory, str) or not directory):
            raise ValueError("clockless_tablebase_dir must be a directory path or null")
        release["clockless_tablebase_dir"] = (
            None if directory is None else str((root / directory).resolve())
        )
    return release
