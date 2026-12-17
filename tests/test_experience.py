import json
import tempfile
import unittest
from pathlib import Path

from makhos.core import apply_move, format_position, initial_state, legal_moves
from makhos.engine_manager import LEARNED_LOSSES_PATH, engine_search_provenance
from makhos.experience import LearnedLosses
from makhos.native import NativeSearchResult
from makhos.search import Engine, SearchLimits


class RecordingNative:
    """Scores each searched position by a table (side to move's view); records what was searched."""

    path = __file__  # fingerprinted by search provenance

    def __init__(self, scores):
        self.scores, self.searched = scores, []

    def search(self, state, *, depth, time_ms, no_progress_plies, repetition_limit, history=None):
        self.searched.append((state.position_key, depth, time_ms, dict(history)))
        move = legal_moves(state)[0]
        return NativeSearchResult(move, self.scores.get(state.position_key, 0), depth, 7, 0, (move,))


def learned(*states):
    """Each state listed as lost for the side that moved into it."""
    return LearnedLosses((state, 3 - state.turn) for state in states)


class LearnedLossesTests(unittest.TestCase):
    def setUp(self):
        self.root = initial_state()
        self.moves = legal_moves(self.root)
        self.children = [apply_move(self.root, move) for move in self.moves]

    def test_load_reads_positions_and_skips_comments(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "learned.jsonl"
            path.write_text("# note\n\n" + json.dumps({"position": format_position(self.children[1]), "lost_for": "black"}) + "\n",
                            encoding="utf-8")
            losses = LearnedLosses.load(path)
        self.assertEqual(len(losses), 1)
        self.assertEqual(losses.avoided(self.root, self.moves), (self.moves[1],))
        self.assertEqual(len(losses.sha256), 64)

    def test_load_names_the_bad_line(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "learned.jsonl"
            path.write_text('{"position": "X:BM1"}\n', encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "learned.jsonl:1"):
                LearnedLosses.load(path)

    def test_native_search_skips_a_learned_move(self):
        # Every child scores -100 for the side to move there, except the best one (-300): without learning
        # the root prefers that move; learning it away leaves the next best.
        scores = {child.position_key: -100 for child in self.children}
        scores[self.children[0].position_key] = -300
        scores[self.children[2].position_key] = -200
        native = RecordingNative(scores)
        engine = Engine(exact_piece_limit=0, native_search=native, learned_losses=learned(self.children[0]))
        result = engine.search(self.root, SearchLimits(depth=9, time_ms=700), history={})
        self.assertEqual(result.move, self.moves[2])
        self.assertEqual(result.score, 200)
        self.assertEqual(engine.last_search_backend, "native-learned")
        provenance = engine_search_provenance(engine)
        self.assertEqual(provenance["search_backend"], "native-single")
        self.assertTrue(provenance["learned_losses_applied"])
        searched = [key for key, _, _, _ in native.searched]
        self.assertEqual(searched, [child.position_key for child in self.children[1:]])
        share = 700 // (len(self.moves) - 1)
        for key, depth, time_ms, history in native.searched:
            self.assertEqual((depth, time_ms), (8, share))
            self.assertEqual(history[key], 1)
            self.assertEqual(history[self.root.position_key], 1)

    def test_no_learned_child_keeps_the_single_root_search(self):
        native = RecordingNative({})
        engine = Engine(exact_piece_limit=0, native_search=native, learned_losses=learned(initial_state()))
        engine.search(self.root, SearchLimits(depth=5, time_ms=100), history={})
        self.assertEqual([key for key, _, _, _ in native.searched], [self.root.position_key])
        self.assertEqual(engine.last_search_backend, "native")

    def test_all_moves_learned_searches_as_usual(self):
        native = RecordingNative({})
        engine = Engine(exact_piece_limit=0, native_search=native, learned_losses=learned(*self.children))
        engine.search(self.root, SearchLimits(depth=5, time_ms=100), history={})
        self.assertEqual([key for key, _, _, _ in native.searched], [self.root.position_key])

    def test_python_search_skips_a_learned_move(self):
        plain = Engine().search(self.root, SearchLimits(depth=2), history={})
        child = apply_move(self.root, plain.move)
        engine = Engine(learned_losses=learned(child))
        self.assertNotEqual(engine.search(self.root, SearchLimits(depth=2), history={}).move, plain.move)

    def test_forced_line_into_a_listed_loss_is_avoided(self):
        # GameIndy loss line (another move order, build/runs/gi_weak_f): after Black's 26-23 Red plays 13-17 and
        # 6x15x22 while Black's captures are forced, reaching the listed ending.
        line = ("25-22 8-11 22-18 4-8 29-25 7-10 25-22 5-9 28-24 10-15 27-23 8-12 32-28 6-10 23-19 9-13 24-20 "
                "15x24 28x19 2-6 26-23 13-17 22x13 10-15 19x10 6x15x22").split()
        states = [initial_state()]
        for text in line:
            states.append(apply_move(states[-1], next(m for m in legal_moves(states[-1]) if m.notation == text)))
        root, ending = states[20], states[26]
        losses = LearnedLosses([(ending, ending.turn)])
        avoided = {move.notation for move in losses.avoided(root, legal_moves(root))}
        self.assertIn("26-23", avoided)
        self.assertLess(len(avoided), len(legal_moves(root)))
        # Listed for the other side, the same ending is not a reason to avoid anything.
        self.assertEqual(LearnedLosses([(ending, 3 - ending.turn)]).avoided(root, legal_moves(root)), ())

    def test_shipped_file_loads(self):
        self.assertGreaterEqual(len(LearnedLosses.load(LEARNED_LOSSES_PATH)), 1)


if __name__ == "__main__":
    unittest.main()
