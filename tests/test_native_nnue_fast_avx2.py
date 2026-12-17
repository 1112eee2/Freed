"""NNUE_FAST_AVX2 (U0): bit-exact parity against control and full-refresh oracle."""

import dataclasses
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from makhos.clockless import NO_PROGRESS_UNLIMITED
from makhos.core import apply_move, initial_state, legal_moves, parse_position
from makhos.native import NativeSearch

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / "build" / "nnue_quantized_v1" / "model_a.mknnue"
PROJECT = dict(time_ms=None, no_progress_plies=80, repetition_limit=3)
CLOCK_OFF = dict(time_ms=None, no_progress_plies=NO_PROGRESS_UNLIMITED, repetition_limit=3)
POSITIONS = (
    "R:BM12,17,20,22,25,26,30:RM1,3,4,7,9:RK24",
    "R:BM13,14,26,27,28,29,32:RM1,4,6,7,8,15,19",
    "B:BM21,22,24,25,30,31,32:RM1,2,4,6,10,14,16",
    "R:BM14,19,30:BK22:RM5,12:RK2",
    "B:BM5,6,14,19,26:RM24,25,27,28:RK2",
)


from tests._native_test_helpers import find_c_compiler


def _compiler() -> str | None:
    return find_c_compiler()


def _outcome(res):
    return res.move.notation, res.score, res.nodes, tuple(m.notation for m in res.pv)


class NativeNnueFastAvx2Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = _compiler()
        if compiler is None or not MODEL.is_file():
            raise unittest.SkipTest("a C compiler and the NNUE v1 model are required")
        (ROOT / "build").mkdir(exist_ok=True)
        build = Path(tempfile.mkdtemp(prefix="nnue-fast-avx2-tests-", dir=ROOT / "build"))
        cls.addClassCleanup(shutil.rmtree, build, ignore_errors=True)
        flags = ["-O2", "-march=x86-64", "-std=c17", "-Wall", "-Wextra", "-Werror",
                 "-Wno-unused-function", "-shared", "-DMAKHOS_NNUE_PARITY_GUARD=1"]
        if os.name != "nt":
            flags += ["-fPIC", "-D_POSIX_C_SOURCE=200809L", "-lm", "-lpthread"]
        suffix = ".dll" if os.name == "nt" else ".so"
        cls.control_path = build / ("control" + suffix)
        cls.candidate_path = build / ("candidate" + suffix)
        for output, defines in (
            (cls.control_path, []),
            (cls.candidate_path, ["-DMAKHOS_NNUE_FAST_AVX2=1"]),
        ):
            proc = subprocess.run(
                [compiler, *flags, *defines, "-I", str(ROOT / "native"),
                 str(ROOT / "native" / "makhos_native_nnue.c"), "-o", str(output)],
                cwd=ROOT, capture_output=True, text=True, check=False,
            )
            if proc.returncode:
                raise AssertionError(proc.stderr)

    def test_exact_search_parity_both_rulesets_with_parity_guard(self):
        for rules in (PROJECT, CLOCK_OFF):
            for pos in (initial_state(), *(parse_position(p) for p in POSITIONS)):
                with self.subTest(rules=rules, pos=pos):
                    with NativeSearch(self.control_path, hash_power=16, persistent=True, nnue_model=MODEL) as e0, \
                         NativeSearch(self.candidate_path, hash_power=16, persistent=True, nnue_model=MODEL) as e1:
                        r0 = e0.search(pos, depth=10, history={pos.position_key: 1}, **rules)
                        r1 = e1.search(pos, depth=10, history={pos.position_key: 1}, **rules)
                        self.assertEqual(r0.depth, 10)
                        self.assertEqual(_outcome(r1), _outcome(r0))

    def test_evaluate_export_exact_parity(self):
        with NativeSearch(self.control_path, hash_power=16, persistent=True, nnue_model=MODEL) as e0, \
             NativeSearch(self.candidate_path, hash_power=16, persistent=True, nnue_model=MODEL) as e1:
            for p in POSITIONS:
                st = parse_position(p)
                for rp in (0, 1, 10, 35, 79):
                    s = dataclasses.replace(st, reversible_plies=rp)
                    self.assertEqual(e1.evaluate(s), e0.evaluate(s))

    def test_persistent_game_exact_parity(self):
        s0 = initial_state()
        s1 = initial_state()
        h0 = {s0.position_key: 1}
        h1 = {s1.position_key: 1}
        with NativeSearch(self.control_path, hash_power=16, persistent=True, nnue_model=MODEL) as e0, \
             NativeSearch(self.candidate_path, hash_power=16, persistent=True, nnue_model=MODEL) as e1:
            for _ in range(16):
                if not legal_moves(s0):
                    break
                r0 = e0.search(s0, depth=8, history=h0, **CLOCK_OFF)
                r1 = e1.search(s1, depth=8, history=h1, **CLOCK_OFF)
                self.assertEqual(_outcome(r1), _outcome(r0))
                s0 = apply_move(s0, r0.move)
                s1 = apply_move(s1, r1.move)
                h0[s0.position_key] = h0.get(s0.position_key, 0) + 1
                h1[s1.position_key] = h1.get(s1.position_key, 0) + 1


if __name__ == "__main__":
    unittest.main()
