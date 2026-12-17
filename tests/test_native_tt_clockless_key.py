"""TT_CLOCKLESS_KEY: with the clock rule off the line clock leaves the TT key.

Both builds are compiled from source (control and MAKHOS_TT_CLOCKLESS_KEY=1)
with the key test hooks on.  The search runs are single threaded with a fixed
depth, so they are deterministic.
"""

import ctypes
from dataclasses import replace
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from makhos.core import apply_move, initial_state, legal_moves, parse_position
from makhos.native import NativeSearch

ROOT = Path(__file__).resolve().parents[1]
CLOCK_OFF = 255
OFF = dict(time_ms=None, no_progress_plies=CLOCK_OFF, repetition_limit=3)
PROJECT = dict(time_ms=None, no_progress_plies=80, repetition_limit=3)
POSITIONS = (
    "R:BM12,17,20,22,25,26,30:RM1,3,4,7,9:RK24",
    "R:BM13,14,26,27,28,29,32:RM1,4,6,7,8,15,19",
    "B:BM21,22,24,25,30,31,32:RM1,2,4,6,10,14,16",
    "R:BM14,19,30:BK22:RM5,12:RK2",
)
# Boards for the key hooks: (red, black, kings), kings a subset of the occupied squares.
BOARDS = (
    (0x00000FFF, 0xFFF00000, 0x00000000),
    (0x00000FFF, 0xFFF00000, 0x00000801),
    (0x0000A5A5, 0x5A5A0000, 0x0000A000),
)


from tests._native_test_helpers import find_c_compiler


def _compiler() -> str | None:
    return find_c_compiler()


def _outcome(result):
    return result.move.notation, result.score, result.nodes, tuple(
        move.notation for move in result.pv
    )


class NativeTtClocklessKeyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.compiler = _compiler()
        if cls.compiler is None:
            raise unittest.SkipTest("a C compiler is required for the clockless-key candidate")
        (ROOT / "build").mkdir(exist_ok=True)
        cls.build = Path(tempfile.mkdtemp(prefix="tt-clockless-tests-", dir=ROOT / "build"))
        cls.addClassCleanup(shutil.rmtree, cls.build, ignore_errors=True)
        # The candidate DLLs are built with the strict search key (-StrictSearchKey).
        flags = ["-O2", "-std=c17", "-shared", "-DMAKHOS_NO_MAIN=1",
                 "-DMAKHOS_SEARCH_KEY_TEST_API=1", "-DMAKHOS_STRICT_SEARCH_POSITION_KEY=1"]
        if os.name != "nt":
            flags += ["-fPIC", "-D_POSIX_C_SOURCE=200809L"]
        suffix = ".dll" if os.name == "nt" else ".so"
        cls.control_path = cls.build / ("control" + suffix)
        cls.candidate_path = cls.build / ("candidate" + suffix)
        cls.legacy_path = cls.build / ("legacy" + suffix)
        for output, drop, defines in (
            (cls.control_path, (), []),
            (cls.candidate_path, (), ["-DMAKHOS_TT_CLOCKLESS_KEY=1"]),
            # The legacy OR-salt key mode loses clock bit 0; the clockless flag must survive it.
            (cls.legacy_path, ("-DMAKHOS_STRICT_SEARCH_POSITION_KEY=1",),
             ["-DMAKHOS_TT_CLOCKLESS_KEY=1"]),
        ):
            process = subprocess.run(
                [cls.compiler, *[f for f in flags if f not in drop], *defines,
                 str(ROOT / "native" / "makhos_native.c"), "-o", str(output)],
                cwd=ROOT, capture_output=True, text=True, check=False,
            )
            if process.returncode:
                raise AssertionError(process.stderr)
        cls.control_lib = ctypes.CDLL(str(cls.control_path))
        cls.candidate_lib = ctypes.CDLL(str(cls.candidate_path))
        cls.legacy_lib = ctypes.CDLL(str(cls.legacy_path))
        for library in (cls.control_lib, cls.candidate_lib, cls.legacy_lib):
            library.makhos_search_debug_position_key.argtypes = [
                ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_uint64),
            ]
            library.makhos_search_debug_position_key.restype = ctypes.c_int
        for library in (cls.candidate_lib, cls.legacy_lib):
            library.makhos_search_debug_position_key_clock.argtypes = [
                ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_uint64),
            ]
            library.makhos_search_debug_position_key_clock.restype = ctypes.c_int

    @staticmethod
    def _key(library, board, turn, clock):
        out = ctypes.c_uint64()
        status = library.makhos_search_debug_position_key(
            *board, turn, clock, ctypes.byref(out))
        if status:
            raise AssertionError(f"key hook failed ({status})")
        return int(out.value)

    def _clock_key(self, board, turn, clock, clock_off, library=None):
        out = ctypes.c_uint64()
        status = (library or self.candidate_lib).makhos_search_debug_position_key_clock(
            *board, turn, clock, clock_off, ctypes.byref(out))
        if status:
            raise AssertionError(f"clock key hook failed ({status})")
        return int(out.value)

    def search(self, library, position, depth, rules, engine=None):
        state = parse_position(position) if isinstance(position, str) else position
        if engine is not None:
            return engine.search(state, depth=depth, history={state.position_key: 1}, **rules)
        with NativeSearch(library, hash_power=16, persistent=True) as fresh:
            return fresh.search(state, depth=depth, history={state.position_key: 1}, **rules)

    def test_project_rule_keys_are_byte_identical(self):
        for board in BOARDS:
            for turn in (1, 2):
                for clock in range(256):
                    with self.subTest(board=board, turn=turn, clock=clock):
                        control = self._key(self.control_lib, board, turn, clock)
                        self.assertEqual(control, self._key(self.candidate_lib, board, turn, clock))
                        self.assertEqual(control, self._clock_key(board, turn, clock, 0))

    def test_clock_off_key_keeps_only_zero_or_not(self):
        for board in BOARDS:
            for turn in (1, 2):
                zero = self._clock_key(board, turn, 0, 1)
                moved = self._clock_key(board, turn, 1, 1)
                self.assertNotEqual(zero, moved)
                for clock in range(1, 256):
                    self.assertEqual(moved, self._clock_key(board, turn, clock, 1))
                # Never equal to any clocked key: a table shared between rule sets stays apart.
                clocked = {self._key(self.candidate_lib, board, turn, c) for c in range(256)}
                self.assertNotIn(zero, clocked)
                self.assertNotIn(moved, clocked)
                # Side to move and kings stay in the key.
                other = 2 if turn == 1 else 1
                self.assertNotEqual(moved, self._clock_key(board, other, 1, 1))
        kinged = self._clock_key(BOARDS[1], 1, 1, 1)
        self.assertNotEqual(kinged, self._clock_key(BOARDS[0], 1, 1, 1))

    def test_clock_off_flag_survives_the_legacy_key_mode(self):
        for board in BOARDS:
            for turn in (1, 2):
                zero = self._clock_key(board, turn, 0, 1, self.legacy_lib)
                moved = self._clock_key(board, turn, 1, 1, self.legacy_lib)
                self.assertNotEqual(zero, moved)
                for clock in range(1, 256):
                    self.assertEqual(moved, self._clock_key(board, turn, clock, 1, self.legacy_lib))

    def test_project_rule_search_is_unchanged(self):
        # Same rules, same table: the candidate must replay the control search exactly.
        for position in (initial_state(), *POSITIONS):
            with self.subTest(position=position):
                self.assertEqual(
                    _outcome(self.search(self.candidate_path, position, 9, PROJECT)),
                    _outcome(self.search(self.control_path, position, 9, PROJECT)),
                )
        state = initial_state()
        history = {state.position_key: 1}
        with NativeSearch(self.candidate_path, hash_power=16, persistent=True) as candidate, \
                NativeSearch(self.control_path, hash_power=16, persistent=True) as control:
            for _ in range(12):
                if not legal_moves(state):
                    break
                got = candidate.search(state, depth=8, history=history, **PROJECT)
                want = control.search(state, depth=8, history=history, **PROJECT)
                self.assertEqual(_outcome(got), _outcome(want))
                state = apply_move(state, got.move)
                history[state.position_key] = history.get(state.position_key, 0) + 1

    def test_clock_off_search_is_the_same_in_a_fresh_and_a_reused_handle(self):
        # A handle that already searched the same root answers from its warm table with the same
        # move and score as a fresh handle, and visits far fewer nodes.
        for position in (initial_state(), *POSITIONS):
            with self.subTest(position=position):
                state = parse_position(position) if isinstance(position, str) else position
                fresh = self.search(self.candidate_path, state, 10, OFF)
                with NativeSearch(self.candidate_path, hash_power=16, persistent=True) as engine:
                    first = self.search(None, state, 10, OFF, engine)
                    again = self.search(None, state, 10, OFF, engine)
                self.assertEqual(_outcome(first), _outcome(fresh))
                self.assertEqual((again.move, again.score), (fresh.move, fresh.score))
                self.assertLess(again.nodes, fresh.nodes)

    def test_clock_off_root_clock_does_not_change_the_result(self):
        state = parse_position(POSITIONS[0])
        base = self.search(self.candidate_path, state, 8, OFF)
        for clock in (1, 17, 79):
            aged = replace(state, reversible_plies=clock)
            self.assertEqual(_outcome(self.search(self.candidate_path, aged, 8, OFF)), _outcome(base))

    def test_clock_off_game_line_reuses_the_table_across_moves(self):
        # Search a quiet game line with one persistent handle, then the same positions with a fresh
        # handle each time: moves stay legal, depth completes, and the reused handle saves nodes.
        state = initial_state()
        history = {state.position_key: 1}
        line = []
        with NativeSearch(self.control_path, hash_power=16, persistent=True) as guide:
            for _ in range(20):
                if not legal_moves(state):
                    break
                line.append((state, dict(history)))
                move = guide.search(state, depth=6, history=history, **OFF).move
                state = apply_move(state, move)
                history[state.position_key] = history.get(state.position_key, 0) + 1
        reused_nodes = fresh_nodes = 0
        with NativeSearch(self.candidate_path, hash_power=16, persistent=True) as engine:
            for position, position_history in line:
                warm = engine.search(position, depth=9, history=position_history, **OFF)
                with NativeSearch(self.candidate_path, hash_power=16, persistent=True) as one:
                    cold = one.search(position, depth=9, history=position_history, **OFF)
                for result in (warm, cold):
                    self.assertEqual(result.depth, 9)
                    self.assertIn(result.move, legal_moves(position))
                reused_nodes += warm.nodes
                fresh_nodes += cold.nodes
        self.assertLess(reused_nodes, fresh_nodes)


if __name__ == "__main__":
    unittest.main()
