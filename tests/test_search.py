import unittest

from makhos.core import BLACK, BLACK_KING, BLACK_MAN, Move, RED_KING, RED_MAN, Rules, apply_move, legal_moves, parse_position, state_from_pieces
from makhos.exact import Outcome
from makhos.native_tablebase import NativeProbe
from makhos.search import Engine, Mode, RootCandidate, SearchLimits, UNKNOWN_WDL, WDLBound


class SearchTests(unittest.TestCase):
    def test_wdl_bound_text_matches_gui_provenance_form(self):
        self.assertEqual(WDLBound.exact(Outcome.WIN).text, "WIN")
        self.assertEqual(WDLBound.exact(Outcome.DRAW).text, "DRAW")
        self.assertEqual(UNKNOWN_WDL.text, "UNKNOWN")
        self.assertEqual(WDLBound(Outcome.LOSS, Outcome.DRAW).text, "LOSS..DRAW")
        self.assertEqual(WDLBound(Outcome.DRAW, Outcome.WIN).text, "DRAW..WIN")

    def test_engine_fails_closed_if_strategy_returns_no_move(self):
        class EmptyStrategy:
            root_player = BLACK
            no_progress_plies = 80

            @staticmethod
            def moves_for(_state):
                return ()

        state = parse_position("B:BK1:RK32")
        engine = Engine(
            Rules(repetition_limit=3, no_progress_plies=80),
            exact_piece_limit=0,
            proof_strategy=EmptyStrategy(),
        )
        with self.assertRaisesRegex(ValueError, "no safe moves"):
            engine.search(state, SearchLimits(depth=1), mode=Mode.WIN)

    def test_engine_finds_forced_capture(self):
        state = state_from_pieces(
            {(4, 3): BLACK_MAN, (3, 2): RED_MAN},
            BLACK,
        )
        engine = Engine()
        result = engine.search(state, SearchLimits(depth=3))
        self.assertTrue(result.move.is_capture)
        self.assertGreater(result.score, 900_000)
        self.assertEqual(result.bound.exact_outcome, Outcome.WIN)
        self.assertEqual(engine.last_search_backend, "forced")

    def test_native_failure_records_python_fallback_backend(self):
        class FailingNativeSearch:
            @staticmethod
            def search(*_args, **_kwargs):
                raise RuntimeError("synthetic native failure")

        state = parse_position(
            "B:BM25,26,27,28,29,30,31,32:RM1,2,3,4,5,6,7,8"
        )
        engine = Engine(exact_piece_limit=0, native_search=FailingNativeSearch())
        result = engine.search(state, SearchLimits(depth=2))
        self.assertIn(result.move, legal_moves(state))
        self.assertEqual(engine.last_search_backend, "python-fallback")
        self.assertEqual(engine.last_native_error, "synthetic native failure")

    def test_search_rejects_root_at_no_progress_terminal(self):
        rules = Rules(repetition_limit=None, no_progress_plies=1)
        state = parse_position("B:BK1:RK32", reversible_plies=1)
        with self.assertRaisesRegex(ValueError, "terminal position"):
            Engine(rules, exact_piece_limit=0).search(
                state, SearchLimits(depth=1)
            )

    def test_search_rejects_root_at_repetition_terminal(self):
        rules = Rules(repetition_limit=3, no_progress_plies=80)
        state = parse_position("B:BK1:RK32")
        history = {state.position_key: 3}
        with self.assertRaisesRegex(ValueError, "terminal position"):
            Engine(rules, exact_piece_limit=0).search(
                state, SearchLimits(depth=1), history=history
            )

    def test_modes_return_legal_moves_without_crossing_safety_score(self):
        state = state_from_pieces(
            {(6, 1): BLACK_KING, (3, 4): RED_MAN, (1, 6): RED_MAN},
            BLACK,
        )
        engine = Engine()
        best = engine.search(state, SearchLimits(depth=3), mode=Mode.BEST)
        win = engine.search(state, SearchLimits(depth=3, win_margin=0), mode=Mode.WIN)
        self.assertEqual(win.score, best.score)

    def test_search_uses_exact_solver_in_two_piece_endgame(self):
        state = state_from_pieces({(0, 1): BLACK_KING, (0, 3): RED_KING}, BLACK)
        result = Engine(exact_piece_limit=2).search(state, SearchLimits(depth=2))
        self.assertGreater(result.tablebase_hits, 0)
        self.assertEqual(result.bound.exact_outcome, Outcome.DRAW)

    def test_proven_draw_outranks_higher_unknown_heuristic(self):
        engine = Engine(exact_piece_limit=0)
        unknown = RootCandidate(Move((0, 4)), 500, (), 999.0, UNKNOWN_WDL)
        proven_draw = RootCandidate(
            Move((1, 5)), 0, (), 0.0, WDLBound.exact(Outcome.DRAW)
        )
        for mode in (Mode.BEST, Mode.WIN):
            chosen = engine._choose((unknown, proven_draw), mode, win_margin=1000)
            self.assertEqual(chosen.move, proven_draw.move)

    def test_exact_two_king_draw_is_reported_as_proven(self):
        state = state_from_pieces({(0, 1): BLACK_KING, (0, 3): RED_KING}, BLACK)
        result = Engine(exact_piece_limit=2, exact_max_states=200_000).search(
            state, SearchLimits(depth=1)
        )
        self.assertEqual(result.bound.exact_outcome, Outcome.DRAW)

    def test_tablebase_outcomes_are_bounded_when_repetition_rule_differs(self):
        engine = Engine(Rules(repetition_limit=3), exact_piece_limit=0)
        self.assertEqual(
            engine._tablebase_bound(Outcome.WIN),
            WDLBound(Outcome.DRAW, Outcome.WIN),
        )
        self.assertEqual(
            engine._tablebase_bound(Outcome.LOSS),
            WDLBound(Outcome.LOSS, Outcome.DRAW),
        )
        self.assertEqual(
            engine._tablebase_bound(Outcome.DRAW),
            WDLBound.exact(Outcome.DRAW),
        )

    def test_search_probes_ranked_four_piece_tablebase(self):
        class DrawTablebase:
            no_progress_plies = 80
            piece_count = 4

            @staticmethod
            def probe(_state):
                return NativeProbe(Outcome.DRAW, None)

        state = parse_position("B:BK24,30:RM9,18")
        result = Engine(
            exact_piece_limit=0,
            ranked_tablebase=DrawTablebase(),
        ).search(state, SearchLimits(depth=1))
        self.assertEqual(result.bound.exact_outcome, Outcome.DRAW)
        self.assertEqual(result.tablebase_hits, len(result.candidates))

    def test_engine_selects_ranked_tablebase_by_piece_count(self):
        class CountingTablebase:
            no_progress_plies = 80

            def __init__(self, piece_count):
                self.piece_count = piece_count
                self.calls = 0

            def probe(self, _state):
                self.calls += 1
                return NativeProbe(Outcome.DRAW, None)

        four = CountingTablebase(4)
        five = CountingTablebase(5)
        engine = Engine(
            exact_piece_limit=0,
            ranked_tablebases=(four, five),
        )
        state = parse_position("B:BM25,26,27:RM1,2")
        score, bound = engine._probe_exact(state)
        self.assertEqual(score, 0)
        self.assertEqual(bound.exact_outcome, Outcome.DRAW)
        self.assertEqual(four.calls, 0)
        self.assertEqual(five.calls, 1)


if __name__ == "__main__":
    unittest.main()
