"""SPSA_01: search parameters read from "<dll>.tune" in a MAKHOS_TUNABLE build.

The candidate (MAKHOS_TUNABLE=1 with log LMR and the bounded history) is
compiled from source next to a control without the switch.  A module reads its
file once per process, so every case copies the DLL to its own file name.
"""

import ctypes
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

from makhos.core import initial_state, legal_moves, parse_position
from makhos.native import NativeSearch

ROOT = Path(__file__).resolve().parents[1]
SEARCH = dict(time_ms=None, no_progress_plies=80, repetition_limit=3)
POSITIONS = (
    "R:BM12,17,20,22,25,26,30:RM1,3,4,7,9:RK24",
    "R:BM13,14,26,27,28,29,32:RM1,4,6,7,8,15,19",
    "B:BM21,22,24,25,30,31,32:RM1,2,4,6,10,14,16",
)
DEFINES = ["-DMAKHOS_LMR_LOG=1", "-DMAKHOS_HISTORY_GRAVITY=1", "-DMAKHOS_HISTORY_MALUS=1"]


from tests._native_test_helpers import (
    find_c_compiler,
    native_shared_ext,
    posix_shared_compile_flags,
    posix_shared_link_flags,
    unload_cdll,
)


def _compiler() -> str | None:
    return find_c_compiler()


def _outcome(result):
    return result.move.notation, result.score, result.nodes, tuple(move.notation for move in result.pv)


class NativeTunableTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.compiler = _compiler()
        if cls.compiler is None:
            raise unittest.SkipTest("a C compiler is required for the tunable candidate")
        (ROOT / "build").mkdir(exist_ok=True)
        cls.build = Path(tempfile.mkdtemp(prefix="tunable-tests-", dir=ROOT / "build"))
        cls.addClassCleanup(shutil.rmtree, cls.build, ignore_errors=True)
        flags = ["-O2", "-std=c17", "-shared", "-DMAKHOS_NO_MAIN=1", *posix_shared_compile_flags()]
        link_flags = posix_shared_link_flags()
        ext = native_shared_ext()
        cls.control_path = cls.build / f"control{ext}"
        cls.candidate_path = cls.build / f"candidate{ext}"
        for output, defines in ((cls.control_path, DEFINES), (cls.candidate_path, [*DEFINES, "-DMAKHOS_TUNABLE=1"])):
            process = subprocess.run(
                [cls.compiler, *flags, *defines, str(ROOT / "native" / "makhos_native.c"), *link_flags, "-o", str(output)],
                cwd=ROOT, capture_output=True, text=True, check=False,
            )
            if process.returncode:
                raise AssertionError(process.stderr)

    def copy(self, name: str, tune: str | None) -> Path:
        path = self.build / f"{name}{native_shared_ext()}"
        shutil.copyfile(self.candidate_path, path)
        if tune is not None:
            Path(f"{path}.tune").write_text(tune, encoding="ascii")
        return path

    def value(self, library: Path, name: str) -> int:
        loaded = ctypes.CDLL(str(library))
        try:
            loaded.makhos_tune_get.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)]
            loaded.makhos_tune_get.restype = ctypes.c_int
            value = ctypes.c_int()
            self.assertEqual(loaded.makhos_tune_get(name.encode(), ctypes.byref(value)), 0)
            return value.value
        finally:
            unload_cdll(loaded)

    def outcomes(self, library: Path, depth: int = 10):
        found = []
        for position in (initial_state(), *POSITIONS):
            state = parse_position(position) if isinstance(position, str) else position
            with NativeSearch(library, hash_power=16, persistent=True) as engine:
                result = engine.search(state, depth=depth, history={state.position_key: 1}, **SEARCH)
            self.assertIn(result.move, legal_moves(state))
            found.append(_outcome(result))
        return found

    def test_the_formula_reproduces_the_precomputed_table(self):
        search_types = ROOT / "native" / "core" / "search_types.h"
        source = (search_types if search_types.is_file() else ROOT / "native" / "makhos_native.c").read_text(encoding="utf-8")
        body = source[source.index("static const uint8_t lmr_log_table[64][32] = {"):]
        body = body[: body.index("};")]
        rows = [[int(n) for n in re.findall(r"\d+", row)] for row in re.findall(r"\{([^{}]*)\}", body)]
        expected = [[0 if d < 1 or m < 1 else math.floor(0.75 + math.log(d) * math.log(m) / 2.25)
                     for m in range(32)] for d in range(64)]
        self.assertEqual(rows, expected)

    def test_without_a_file_the_search_is_the_control(self):
        library = self.copy("plain", None)
        self.assertEqual(self.value(library, "lmr_base"), 75)
        self.assertEqual(self.outcomes(library), self.outcomes(self.control_path))

    def test_the_default_values_written_out_change_nothing(self):
        tune = "lmr_base 75\nlmr_div 225\nnull_deep_reduction 3\nnull_deep_depth 6\nhistory_bonus 32\n"
        library = self.copy("defaults", tune)
        self.assertEqual(self.outcomes(library), self.outcomes(self.control_path))

    def test_a_tuned_value_is_read_and_changes_the_search(self):
        library = self.copy("tuned", "lmr_base 140\nhistory_bonus 48\n")
        self.assertEqual(self.value(library, "lmr_base"), 140)
        self.assertEqual(self.value(library, "history_bonus"), 48)
        self.assertEqual(self.value(library, "lmr_div"), 225)
        self.assertNotEqual(self.outcomes(library), self.outcomes(self.control_path))

    def test_unknown_names_are_counted_and_values_are_bounded(self):
        library = self.copy("odd", "lmr_div 10\nnot_a_parameter 5\nnull_deep_reduction 0\n")
        self.assertEqual(self.value(library, "unknown"), 1)
        self.assertEqual(self.value(library, "lmr_div"), 50)
        self.assertEqual(self.value(library, "null_deep_reduction"), 1)


if __name__ == "__main__":
    unittest.main()
