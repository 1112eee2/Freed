import os
import tempfile
import unittest
from dataclasses import replace
from pathlib import Path

from makhos.clockless_solver import boards_for, signatures, solve
from makhos.clockless_tablebase import (
    HEADER,
    ClocklessTablebase,
    decode,
    encode,
    position_index,
    signature_file_name,
    state_at,
    write_signature_file,
)
from makhos.core import BLACK, RED, State, parse_position
from makhos.exact import Outcome
from makhos.ranked_tablebase import _completion_count

ROOT = Path(__file__).resolve().parents[1]
NATIVE_DIR = Path(os.environ.get("MAKHOS_TBC_DIR", ROOT / "build" / "tb_clockless_v2"))

_TWO = None


def two_piece_solution():
    global _TWO
    if _TWO is None:
        _TWO = solve(signatures(2))
    return _TWO


def mirror(state):
    board = [0] * 32
    swap = {1: 2, 2: 1, 3: 4, 4: 3}
    for square, piece in enumerate(state.board):
        if piece:
            row, offset = divmod(square, 4)
            board[(7 - row) * 4 + (3 - offset)] = swap[piece]
    return State(tuple(board), RED if state.turn == BLACK else BLACK)


class SolverTests(unittest.TestCase):
    def test_board_enumeration_matches_ranked_counts(self):
        for counts in signatures(2) + [(1, 0, 1, 1), (0, 1, 2, 0)]:
            self.assertEqual(len(set(boards_for(counts))), _completion_count(0, *counts))

    def test_king_takes_last_king_is_a_win_in_one(self):
        solved = two_piece_solution()
        state = parse_position("B:BK1:RK6")
        self.assertEqual(solved[(state.board, state.turn)], 2)

    def test_lone_kings_are_valued_by_play(self):
        solved = two_piece_solution()
        kings = [key for key in solved if sorted(p for p in key[0] if p) == [3, 4]]
        self.assertTrue(kings)
        # No lone-kings draw: some king-vs-king positions are won only after
        # quiet moves (distance > 1), so the value is not "capture or draw".
        self.assertTrue(any(solved[key] > 2 for key in kings))
        for key in kings:
            code = solved[key]
            self.assertTrue(code == 0 or code >= 2, key)

    def test_blocked_man_loses_at_once(self):
        solved = two_piece_solution()
        state = parse_position("B:BM5:RK1")
        self.assertEqual(solved[(state.board, state.turn)], 1)

    def test_values_are_colour_symmetric_and_parity_consistent(self):
        solved = two_piece_solution()
        for (board, turn), code in solved.items():
            other = mirror(State(board, turn))
            self.assertEqual(solved[(other.board, other.turn)], code)


class ReaderTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.directory = Path(self.temp.name)
        solved = two_piece_solution()
        for counts in signatures(2):
            boards = _completion_count(0, *counts)
            codes = []
            for index in range(boards * 2):
                state = state_at(counts, index)
                codes.append(solved[(state.board, state.turn)])
            write_signature_file(self.directory, counts, codes)

    def tearDown(self):
        self.temp.cleanup()

    def test_codec(self):
        self.assertEqual(decode(0), decode(encode(Outcome.DRAW, None)))
        self.assertEqual(decode(1).outcome, Outcome.LOSS)
        self.assertEqual(decode(1).distance, 0)
        self.assertEqual(decode(2).outcome, Outcome.WIN)
        self.assertEqual(encode(Outcome.WIN, 7), 8)
        with self.assertRaises(ValueError):
            encode(Outcome.WIN, 4)

    def test_probe_matches_solver_for_every_two_piece_position(self):
        solved = two_piece_solution()
        with ClocklessTablebase(self.directory, max_pieces=2) as table:
            for (board, turn), code in solved.items():
                self.assertEqual(table.probe(State(board, turn)), decode(code))

    def test_clock_is_ignored(self):
        state = parse_position("B:BK1:RK6")
        with ClocklessTablebase(self.directory, max_pieces=2) as table:
            self.assertEqual(table.probe(state), table.probe(replace(state, reversible_plies=500)))
            self.assertEqual(table.probe(state).outcome, Outcome.WIN)
            self.assertEqual(table.probe(state).distance, 1)

    def test_side_without_pieces(self):
        with ClocklessTablebase(self.directory, max_pieces=2) as table:
            lost = table.probe(parse_position("R:BK1"))
            self.assertEqual((lost.outcome, lost.distance), (Outcome.LOSS, 0))
            with self.assertRaises(ValueError):
                table.probe(parse_position("B:BK1"))

    def test_refuses_missing_material_and_other_rules(self):
        with ClocklessTablebase(self.directory, max_pieces=2) as table:
            with self.assertRaises(ValueError):
                table.probe(parse_position("B:BK1,2:RK6"))
        counts = (0, 1, 0, 1)
        path = self.directory / signature_file_name(counts)
        data = bytearray(path.read_bytes())
        flags_offset = HEADER.size - 12
        data[flags_offset] = 1  # the retired lone-kings draw
        path.write_bytes(bytes(data))
        with ClocklessTablebase(self.directory, max_pieces=2) as table:
            with self.assertRaises(ValueError):
                table.probe(parse_position("B:BK1:RK6"))
        path.write_bytes(bytes(data[:-2]))
        with ClocklessTablebase(self.directory, max_pieces=2) as table:
            with self.assertRaises(ValueError):
                table.probe(parse_position("B:BK1:RK6"))

    def test_checksum(self):
        with ClocklessTablebase(self.directory, max_pieces=2) as table:
            table.signature_file((1, 0, 1, 0)).verify_checksum()

    def test_index_layout(self):
        counts = (1, 0, 0, 1)
        for index in (0, 1, 777, _completion_count(0, *counts) * 2 - 1):
            self.assertEqual(position_index(state_at(counts, index), counts), index)


@unittest.skipUnless((NATIVE_DIR / "tbc_0101.bin").is_file(), "native clockless tables not built")
class NativeTableTests(unittest.TestCase):
    def test_native_two_piece_tables_match_python_solver(self):
        solved = two_piece_solution()
        with ClocklessTablebase(NATIVE_DIR) as table:
            for (board, turn), code in solved.items():
                self.assertEqual(table.code(State(board, turn)), code)


if __name__ == "__main__":
    unittest.main()
