import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

from makhos.cli_handlers.sprt_handler import load_openings_file
from makhos.core import apply_move, initial_state, legal_moves
from makhos.sprt import run_sprt_match


class _FirstMoveEngine:
    native_search = None

    def search(self, state, _limits, **_kwargs):
        return SimpleNamespace(move=legal_moves(state)[0])


def _two_ply_openings(count: int) -> list[tuple[str, str]]:
    start = initial_state()
    lines = []
    for first in legal_moves(start):
        after = apply_move(start, first)
        for second in legal_moves(after):
            lines.append((first.notation, second.notation))
    return lines[:count]


def _run(openings, *, max_pairs, stop_at_bounds=True, resume_result=None):
    games: list[dict] = []
    result = run_sprt_match(
        _FirstMoveEngine,
        _FirstMoveEngine,
        max_pairs=max_pairs,
        verbose=False,
        on_game_completed=games.append,
        openings=openings,
        stop_at_bounds=stop_at_bounds,
        resume_result=resume_result,
        elo0=-0.01,
        elo1=0.01,
    )
    return result, games


class FixedOpeningTests(unittest.TestCase):
    def test_pairs_play_the_openings_in_order(self) -> None:
        openings = _two_ply_openings(3)
        result, games = _run(openings, max_pairs=3, stop_at_bounds=False)
        self.assertEqual(result.games, 6)
        self.assertEqual([g["opening"] for g in games[::2]], openings)
        self.assertEqual([g["opening"] for g in games[1::2]], openings)

    def test_more_pairs_than_openings_is_rejected(self) -> None:
        with self.assertRaises(ValueError):
            _run(_two_ply_openings(2), max_pairs=3)

    def test_illegal_opening_is_rejected(self) -> None:
        with self.assertRaises(ValueError):
            _run([("1-2", "3-4")], max_pairs=1)

    def test_resume_continues_with_the_next_opening(self) -> None:
        openings = _two_ply_openings(4)
        first, _ = _run(openings, max_pairs=2, stop_at_bounds=False)
        _, games = _run(openings, max_pairs=4, stop_at_bounds=False, resume_result=first)
        self.assertEqual([g["opening"] for g in games[::2]], openings[2:])

    def test_play_all_pairs_ignores_the_bounds(self) -> None:
        openings = _two_ply_openings(12)
        stopped, _ = _run(openings, max_pairs=12)
        full, _ = _run(openings, max_pairs=12, stop_at_bounds=False)
        self.assertEqual(full.games, 24)
        self.assertLessEqual(stopped.games, full.games)

    def test_openings_file_skips_comments_and_blanks(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "o.txt"
            path.write_text("# header\n\n9-13 22-18\n10-14\n", encoding="utf-8")
            self.assertEqual(load_openings_file(path), [("9-13", "22-18"), ("10-14",)])
            path.write_text("# only\n", encoding="utf-8")
            with self.assertRaises(ValueError):
                load_openings_file(path)


if __name__ == "__main__":
    unittest.main()
