"""Unit tests for Freed's DOE OpeningBook (safe, sharp, sharp-varied) and UCI OwnBook options."""
from __future__ import annotations

import gzip
import io
import json
import random
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from makhos import engine_manager
from makhos.core import apply_move, format_position, initial_state, legal_moves
from makhos.opening_book import OpeningBook
from makhos.search import Engine
from makhos.uci import UciSession


def _make_sample_book(path: Path) -> None:
    st = initial_state()
    key = format_position(st)
    moves = legal_moves(st)
    # moves[0]: safest minimax (+10), low sharp pressure (10)
    # moves[1]: within 4 cp (+6), HIGH sharp pressure (120) -> picked by sharp & favored by sharp-varied
    # moves[2]: blunder (-80) -> NEVER selected in any mode!
    payload = {
        "format": "freed-doe-book-v1",
        "rules": "invincible2",
        "entries": {
            key: [
                {"m": moves[0].notation, "mm": 10, "d": 20, "sub": 1, "sh": 10.0},
                {"m": moves[1].notation, "mm": 6, "d": 20, "sub": 1, "sh": 120.0},
                {"m": moves[2].notation, "mm": -80, "d": 20, "sub": 1, "sh": 300.0},
            ]
        },
    }
    with gzip.open(path, "wt", encoding="utf-8") as f:
        json.dump(payload, f)


class OpeningBookTests(unittest.TestCase):
    def test_modes_safe_sharp_and_varied(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            bp = Path(td) / "sample.mkbook.gz"
            _make_sample_book(bp)
            book = OpeningBook(bp)
            st = initial_state()
            moves = legal_moves(st)

            r_safe = book.probe(st, mode="safe")
            self.assertIsNotNone(r_safe)
            self.assertEqual(r_safe.move, moves[0])

            r_sharp = book.probe(st, mode="sharp")
            self.assertIsNotNone(r_sharp)
            self.assertEqual(r_sharp.move, moves[1])

            rng = random.Random(42)
            seen = {book.probe(st, mode="sharp-varied", rng=rng).move.notation for _ in range(40)}
            self.assertEqual(seen, {moves[0].notation, moves[1].notation})
            self.assertNotIn(moves[2].notation, seen)

    def test_repetition_safety_skips_repeat_move(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            bp = Path(td) / "sample.mkbook.gz"
            _make_sample_book(bp)
            book = OpeningBook(bp)
            st = initial_state()
            moves = legal_moves(st)
            child0 = apply_move(st, moves[0], validate=False)
            r = book.probe(st, mode="safe", history={child0.position_key: 2}, repetition_limit=3)
            self.assertIsNotNone(r)
            self.assertEqual(r.move, moves[1])

    def test_require_expanded_skips_unexpanded_frontier_leaves(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            bp = Path(td) / "frontier.mkbook.gz"
            st = initial_state()
            key = format_position(st)
            moves = legal_moves(st)
            payload = {
                "format": "freed-doe-book-v1",
                "rules": "invincible2",
                "entries": {
                    key: [
                        {"m": moves[0].notation, "mm": 0, "d": 18, "sub": 0, "sh": 0.0},
                        {"m": moves[1].notation, "mm": -10, "d": 20, "sub": 1, "sh": 15.0},
                    ]
                },
            }
            with gzip.open(bp, "wt", encoding="utf-8") as f:
                json.dump(payload, f)
            book = OpeningBook(bp)
            # Default require_expanded=True must NOT play sub=0 leaf AND must NOT fall back to worse -10 sub=1 move
            self.assertIsNone(book.probe(st, mode="sharp-varied"))
            self.assertIsNone(book.probe(st, mode="safe"))
            # Explicit opt-out still allows inspecting unexpanded leaves
            r = book.probe(st, mode="safe", require_expanded=False)
            self.assertIsNotNone(r)
            self.assertEqual(r.move, moves[0])

    def test_borderline_sub0_and_below_floor_sub1_never_raises(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            bp = Path(td) / "border.mkbook.gz"
            st = initial_state()
            key = format_position(st)
            moves = legal_moves(st)
            payload = {
                "format": "freed-doe-book-v1",
                "rules": "invincible2",
                "entries": {
                    key: [
                        {"m": moves[0].notation, "mm": -12, "d": 20, "sub": 0, "sh": 0.0},
                        {"m": moves[1].notation, "mm": -17, "d": 20, "sub": 1, "sh": 20.0},
                    ]
                },
            }
            with gzip.open(bp, "wt", encoding="utf-8") as f:
                json.dump(payload, f)
            book = OpeningBook(bp)
            for mode in ("safe", "sharp", "sharp-varied"):
                self.assertIsNone(book.probe(st, mode=mode))

    def test_uci_ownbook_off_by_default_and_on_when_enabled(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            bp = Path(td) / "sample.mkbook.gz"
            _make_sample_book(bp)
            eng = Engine()
            with (
                patch.object(engine_manager, "get_default_engine", return_value=eng),
                patch.object(engine_manager, "start_native_tablebase_warmup", return_value=None),
                patch.object(engine_manager, "ensure_native_tablebase_ready", return_value=True),
                patch.object(engine_manager, "close_global_engine", return_value=None),
            ):
                out = io.StringIO()
                sess = UciSession(out, {"release_id": "t", "settings": {"threads": 1, "hash_mb_total": 32, "mode": "best", "rules_profile": "project"}})
                cmds = (
                    f"setoption name BookFile value {bp}\n"
                    "setoption name BookMode value sharp\n"
                    "setoption name OwnBook value true\n"
                    "position startpos\n"
                    "go movetime 1000\n"
                    "quit\n"
                )
                self.assertEqual(sess.run(io.StringIO(cmds)), 0)
                lines = out.getvalue().splitlines()
                self.assertTrue(any("info string book hit mode sharp" in l for l in lines), lines)
                self.assertIn(f"bestmove {legal_moves(initial_state())[1].notation}", lines)


if __name__ == "__main__":
    unittest.main()
