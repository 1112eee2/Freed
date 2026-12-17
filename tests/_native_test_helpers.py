"""Shared portable compiler discovery and native test helpers for Freed tests.

Centralizes C compiler resolution (honoring ``FREED_CLANG`` / ``FREED_GCC``
and ``PATH`` before falling back to standard Windows install locations) and
cross-platform shared-library utilities so no test hardcodes machine-local
paths.
"""

from __future__ import annotations

import ctypes
import os
from pathlib import Path
import shutil
import sys

from makhos.native import native_library_suffix

_WIN_CLANG_FALLBACKS = (
    Path(r"C:\Program Files\LLVM\bin\clang.exe"),
    Path(r"C:\msys64\clang64\bin\clang.exe"),
    Path(r"C:\msys64\ucrt64\bin\clang.exe"),
)

_WIN_GCC_FALLBACKS = (
    Path(r"C:\msys64\mingw64\bin\gcc.exe"),
    Path(r"C:\msys64\ucrt64\bin\gcc.exe"),
)


def repo_root() -> Path:
    """Return the Freed repository root directory."""
    return Path(__file__).resolve().parents[1]


def native_shared_ext() -> str:
    """Return the current platform's native shared-library extension."""
    return native_library_suffix()


def find_clang() -> Path | None:
    """Locate a Clang executable via FREED_CLANG, PATH, or Windows defaults."""
    override = os.environ.get("FREED_CLANG")
    if override:
        candidate = Path(override)
        if candidate.is_file():
            return candidate.resolve()

    found = shutil.which("clang")
    if found:
        found_path = Path(found)
        if os.name == "nt":
            # Prefer official MSVC-target LLVM Clang over MSYS2 GNU Clang when
            # standard Windows LLVM is installed alongside MSYS2 on PATH.
            lowered = str(found_path).lower()
            if "\\msys64\\" in lowered:
                for win_path in _WIN_CLANG_FALLBACKS:
                    if win_path.is_file() and "\\msys64\\" not in str(win_path).lower():
                        return win_path
        if found_path.is_file():
            return found_path

    if os.name == "nt":
        for win_path in _WIN_CLANG_FALLBACKS:
            if win_path.is_file():
                return win_path
    return None


def find_gcc() -> Path | None:
    """Locate a GCC executable via FREED_GCC, PATH, or Windows defaults."""
    override = os.environ.get("FREED_GCC")
    if override:
        candidate = Path(override)
        if candidate.is_file():
            return candidate.resolve()

    found = shutil.which("gcc")
    if found:
        found_path = Path(found)
        if found_path.is_file():
            return found_path

    if os.name == "nt":
        for win_path in _WIN_GCC_FALLBACKS:
            if win_path.is_file():
                return win_path
    return None


def find_c_compiler() -> str | None:
    """Return the preferred C compiler path (Clang first, then GCC)."""
    clang = find_clang()
    if clang is not None:
        return str(clang)
    gcc = find_gcc()
    if gcc is not None:
        return str(gcc)
    return None


def has_compiler() -> bool:
    """Return True if a usable C compiler (Clang or GCC) is available."""
    return find_c_compiler() is not None


def posix_shared_compile_flags() -> list[str]:
    """Return extra compile flags needed for POSIX shared libraries."""
    if os.name == "nt":
        return []
    if sys.platform.startswith("linux"):
        return ["-fPIC", "-D_GNU_SOURCE"]
    return ["-fPIC", "-D_POSIX_C_SOURCE=200809L"]


def posix_shared_link_flags() -> list[str]:
    """Return extra link flags needed for POSIX shared libraries."""
    if os.name == "nt":
        return []
    return ["-lpthread", "-ldl", "-lm"]


def unload_cdll(lib: ctypes.CDLL) -> None:
    """Release a loaded CDLL on Windows so temporary directories can be removed."""
    if sys.platform == "win32":
        kernel32 = ctypes.windll.kernel32
        kernel32.FreeLibrary.argtypes = [ctypes.c_void_p]
        kernel32.FreeLibrary.restype = ctypes.c_int
        kernel32.FreeLibrary(ctypes.c_void_p(lib._handle))
