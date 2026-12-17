"""The clockless WDL + distance tablebases, probed by the search DLL.

A search DLL built with ``MAKHOS_SEARCH_TB_CLOCKLESS`` (it exports
``makhos_tbc_version``) maps the files of ``makhos.clockless_tablebase`` once
and probes them in its main search under the invincible2 profile. This
object owns that mapped set: the root policy probes it here, the main search
borrows it (``borrow_for_search``) exactly like the clock-layered
``NativeEndgameTablebase``, with the limit sentinel ``NATIVE_CLOCK_OFF`` as
its horizon so only clock-off searches probe it.

Opening checks every header (material, sizes, W/D/L sum, rule flags);
``verify`` scans every payload (FNV-1a 64, W/D/L counts and the largest
distance against the header). Both refuse the set on any mismatch.
"""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import ctypes as C
import os
from pathlib import Path
import threading

from .clockless import NATIVE_CLOCK_OFF
from .clockless_tablebase import MAX_PIECES, ClocklessProbe, signature_file_name
from .core import BLACK_KING, BLACK_MAN, RED_KING, RED_MAN, State
from .exact import Outcome

MK_EG_OK, MK_EG_MISS = 0, 1
STATUS_NAMES = {
    0: "ok", 1: "miss", 2: "cancelled", 3: "invalid", 4: "corrupt",
    5: "buffer too small", 6: "no memory", 7: "io",
}
API_V1 = 1
PROJECT_ROOT = Path(__file__).resolve().parents[1]


def _shared_clockless_directory(project_root: Path = PROJECT_ROOT) -> Path:
    """Resolve sibling main-repo ``build/tb_clockless_v2`` for git worktrees.

    Avoids hardcoding machine-local drive paths while allowing git worktrees
    to reuse a single 10 GB tablebase directory in the parent checkout.
    """
    git_marker = project_root / ".git"
    if git_marker.is_file():
        try:
            text = git_marker.read_text(encoding="utf-8", errors="ignore").strip()
        except OSError:
            text = ""
        if text.lower().startswith("gitdir:"):
            raw_gitdir = text.split(":", 1)[1].strip()
            gitdir = Path(raw_gitdir)
            if not gitdir.is_absolute():
                gitdir = (project_root / gitdir).resolve()
            else:
                gitdir = gitdir.resolve()
            if gitdir.parent.name == "worktrees" and gitdir.parent.parent.name == ".git":
                common_root = gitdir.parent.parent.parent
                return common_root / "build" / "tb_clockless_v2"
    return project_root / "build" / "tb_clockless_v2"


SHARED_CLOCKLESS_DIRECTORY = _shared_clockless_directory()


def default_clockless_directory() -> Path:
    """MAKHOS_TBC_DIR, else this checkout's build/tb_clockless_v2, else worktree parent."""

    configured = os.environ.get("MAKHOS_TBC_DIR")
    if configured:
        return Path(configured)
    local = PROJECT_ROOT / "build" / "tb_clockless_v2"
    if (local / "tbc_0101.bin").is_file():
        return local
    shared = _shared_clockless_directory()
    if (shared / "tbc_0101.bin").is_file():
        return shared
    return local


class _Position(C.Structure):
    _fields_ = [(name, C.c_uint32) for name in ("red", "black", "kings", "turn", "reversible_plies")]


class _Probe(C.Structure):
    _fields_ = [
        ("struct_size", C.c_uint32), ("version", C.c_uint32),
        ("outcome", C.c_int32), ("distance", C.c_int32),
        ("material_count", C.c_uint32), ("progress", C.c_uint32),
    ]


class _Info(C.Structure):
    _fields_ = [
        ("struct_size", C.c_uint32), ("version", C.c_uint32),
        ("counts", C.c_uint8 * 4),
        ("pieces", C.c_uint32), ("max_distance", C.c_uint32),
        ("verified", C.c_uint32), ("rule_flags", C.c_uint32),
        ("boards", C.c_uint64), ("positions", C.c_uint64),
        ("wins", C.c_uint64), ("draws", C.c_uint64), ("losses", C.c_uint64),
        ("payload_fnv1a64", C.c_uint64), ("file_bytes", C.c_uint64),
    ]


assert C.sizeof(_Position) == 20 and C.sizeof(_Probe) == 24 and C.sizeof(_Info) == 88


def clockless_probe_available(library) -> bool:
    """Whether a loaded search DLL carries the clockless probe."""

    if not hasattr(library, "makhos_tbc_version"):
        return False
    library.makhos_tbc_version.argtypes = []
    library.makhos_tbc_version.restype = C.c_int
    return library.makhos_tbc_version() >= 1


def _bind(library) -> None:
    library.makhos_tbc_set_open.argtypes = [
        C.c_char_p, C.c_uint32, C.POINTER(C.c_void_p), C.POINTER(C.c_int32)]
    library.makhos_tbc_set_open.restype = C.c_int32
    library.makhos_tbc_set_release.argtypes = [C.c_void_p]
    library.makhos_tbc_set_release.restype = None
    library.makhos_tbc_set_retain.argtypes = [C.c_void_p]
    library.makhos_tbc_set_retain.restype = None
    library.makhos_tbc_set_signature_count.argtypes = [C.c_void_p]
    library.makhos_tbc_set_signature_count.restype = C.c_uint32
    library.makhos_tbc_set_signature_info.argtypes = [C.c_void_p, C.c_uint32, C.POINTER(_Info)]
    library.makhos_tbc_set_signature_info.restype = C.c_int32
    library.makhos_tbc_set_verify.argtypes = [C.c_void_p, C.c_uint32]
    library.makhos_tbc_set_verify.restype = C.c_int32
    library.makhos_tbc_set_probe.argtypes = [C.c_void_p, C.POINTER(_Position), C.POINTER(_Probe)]
    library.makhos_tbc_set_probe.restype = C.c_int32


def _key_counts(key: int) -> tuple[int, int, int, int]:
    rk = key % 7
    key //= 7
    rm = key % 7
    key //= 7
    return key // 7, key % 7, rm, rk


def native_position(state: State) -> _Position:
    red = black = kings = 0
    for square, piece in enumerate(state.board):
        bit = 1 << square
        if piece in (RED_MAN, RED_KING):
            red |= bit
        elif piece in (BLACK_MAN, BLACK_KING):
            black |= bit
        elif piece:
            raise ValueError(f"unknown piece value {piece}")
        if piece in (RED_KING, BLACK_KING):
            kings |= bit
    return _Position(red, black, kings, state.turn, 0)


class NativeClocklessTablebase:
    """One mapped clockless set from a search DLL; thread-safe probes."""

    no_progress_plies = NATIVE_CLOCK_OFF  # the horizon the main search attaches it with

    def __init__(
        self,
        library: str | Path,
        directory: str | Path,
        *,
        max_pieces: int = MAX_PIECES,
        verify: bool = True,
        verify_threads: int = 4,
    ) -> None:
        self.library_path = Path(library).resolve()
        self.directory = Path(directory).resolve()
        self.max_pieces = int(max_pieces)
        if not 2 <= self.max_pieces <= MAX_PIECES:
            raise ValueError("max_pieces must be within 2..6")
        if not self.directory.is_dir():
            raise FileNotFoundError(f"clockless tablebase directory not found: {self.directory}")
        dll = C.CDLL(str(self.library_path))
        if not clockless_probe_available(dll):
            raise RuntimeError(f"{self.library_path.name} has no clockless tablebase probe")
        _bind(dll)
        self._dll = dll
        self._lock = threading.Lock()
        handle = C.c_void_p()
        failed = C.c_int32(-1)
        status = dll.makhos_tbc_set_open(
            str(self.directory).encode("utf-8"), self.max_pieces, C.byref(handle), C.byref(failed))
        if status != MK_EG_OK:
            where = ""
            if failed.value >= 0:
                where = " at " + signature_file_name(_key_counts(failed.value))
            raise ValueError(
                f"clockless tablebase open failed ({STATUS_NAMES.get(status, status)}){where} "
                f"in {self.directory}")
        self._handle = handle
        self.signature_count = int(dll.makhos_tbc_set_signature_count(handle))
        self.verified = False
        try:
            if verify:
                self.verify(threads=verify_threads)
        except BaseException:
            self.close()
            raise

    def _require(self) -> C.c_void_p:
        if not self._handle:
            raise RuntimeError("clockless tablebase is closed")
        return self._handle

    def signature_info(self, index: int) -> dict[str, object]:
        info = _Info(struct_size=C.sizeof(_Info), version=API_V1)
        status = self._dll.makhos_tbc_set_signature_info(self._require(), index, C.byref(info))
        if status != MK_EG_OK:
            raise ValueError(f"signature info failed ({STATUS_NAMES.get(status, status)})")
        counts = tuple(int(value) for value in info.counts)
        return {
            "file": signature_file_name(counts), "counts": counts, "pieces": info.pieces,
            "positions": info.positions, "wins": info.wins, "draws": info.draws,
            "losses": info.losses, "max_distance": info.max_distance,
            "verified": bool(info.verified), "file_bytes": info.file_bytes,
            "payload_fnv1a64": f"{info.payload_fnv1a64:016x}",
        }

    def verify(self, *, threads: int = 4) -> None:
        """Scan every payload once; ValueError names the first bad file."""

        handle = self._require()

        def check(index: int) -> tuple[int, int]:
            return index, int(self._dll.makhos_tbc_set_verify(handle, index))

        # The largest files first so the pool finishes evenly; ctypes drops the GIL.
        order = sorted(range(self.signature_count),
                       key=lambda index: -int(self.signature_info(index)["file_bytes"]))
        with ThreadPoolExecutor(max_workers=max(1, threads)) as pool:
            failures = [result for result in pool.map(check, order) if result[1] != MK_EG_OK]
        if failures:
            index, status = failures[0]
            raise ValueError(
                f"clockless tablebase verification failed ({STATUS_NAMES.get(status, status)}) "
                f"for {self.signature_info(index)['file']}")
        self.verified = True

    def totals(self) -> dict[str, int]:
        files = [self.signature_info(index) for index in range(self.signature_count)]
        return {
            "files": len(files),
            "positions": sum(int(item["positions"]) for item in files),
            "bytes": sum(int(item["file_bytes"]) for item in files),
            "max_distance": max(int(item["max_distance"]) for item in files),
        }

    def describe(self) -> str:
        totals = self.totals()
        check = "headers and payload checksums verified" if self.verified else "headers checked"
        return (f"clockless 2-{self.max_pieces} pieces, {totals['files']} files, "
                f"{totals['bytes'] / 1e9:.1f} GB, {check}, dir {self.directory}")

    def probe_code(self, state: State) -> tuple[int, int, int]:
        """Raw (status, outcome, distance) for tests; never raises on a miss."""

        position = native_position(state)
        output = _Probe(struct_size=C.sizeof(_Probe), version=API_V1)
        status = self._dll.makhos_tbc_set_probe(self._require(), C.byref(position), C.byref(output))
        return int(status), int(output.outcome), int(output.distance)

    def supports(self, state: State) -> bool:
        pieces = sum(1 for piece in state.board if piece)
        return 2 <= pieces <= self.max_pieces

    def probe(self, state: State) -> ClocklessProbe:
        """Value for the side to move; ValueError when the table cannot answer."""

        status, outcome, distance = self.probe_code(state)
        if status != MK_EG_OK:
            raise ValueError(f"clockless tablebase probe failed ({STATUS_NAMES.get(status, status)})")
        if outcome == 0:
            return ClocklessProbe(Outcome.DRAW, None)
        return ClocklessProbe(Outcome.WIN if outcome > 0 else Outcome.LOSS, distance)

    def borrow_for_search(self):
        """(set address, probe address, release) for a main-search attach."""

        with self._lock:
            handle = self._require()
            self._dll.makhos_tbc_set_retain(handle)
            address = handle.value
        probe = C.cast(self._dll.makhos_tbc_set_probe, C.c_void_p).value
        released = False

        def release() -> None:
            nonlocal released
            if not released:
                released = True
                self._dll.makhos_tbc_set_release(C.c_void_p(address))

        return address, probe, release

    def close(self) -> None:
        with self._lock:
            handle, self._handle = self._handle, None
        if handle:
            self._dll.makhos_tbc_set_release(handle)

    def __enter__(self) -> "NativeClocklessTablebase":
        return self

    def __exit__(self, *_args: object) -> None:
        self.close()


__all__ = [
    "NativeClocklessTablebase", "clockless_probe_available", "default_clockless_directory",
    "native_position",
]
