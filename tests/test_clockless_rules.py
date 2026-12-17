"""The ``invincible2`` rules profile: no reversible-ply clock draw, as the Invincible II page plays.

The native tests compile ``native/makhos_native.c`` into a temporary library
(like ``test_native_tb_draw``) and skip when no C compiler is installed.
"""

from collections import Counter
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

import makhos.engine_manager as em
from makhos.clockless import (
    NATIVE_CLOCK_OFF,
    NO_PROGRESS_UNLIMITED,
    TABLEBASE_HORIZON,
    is_clockless,
    is_lone_kings,
    native_clock_arguments,
    rules_terminal_status,
    tablebase_horizon,
    without_clock,
)
from makhos.core import (
    DEFAULT_RULES,
    apply_move,
    format_position,
    legal_moves,
    parse_position,
    terminal_status,
)
from makhos.experience import LearnedLosses
from makhos.native import NativeSearch
from makhos.search import Engine, SearchLimits

ROOT = Path(__file__).resolve().parents[1]
INVINCIBLE2 = em.RULE_PROFILES["invincible2"]
# Three kings against one: a forced win that a clock draw within the horizon turns into 0.
WINNING = "B:BK14,15,18:RK30"


from tests._native_test_helpers import find_c_compiler


def _compiler() -> str | None:
    return find_c_compiler()


class ProfileTableTests(unittest.TestCase):
    def test_profile_is_registered_and_unlimited(self) -> None:
        self.assertIn("invincible2", em.RULE_PROFILES)
        self.assertEqual(em.parse_rules_profile({"rules_profile": "invincible2"})[0], "invincible2")
        self.assertTrue(is_clockless(INVINCIBLE2))
        self.assertEqual(INVINCIBLE2.repetition_limit, DEFAULT_RULES.repetition_limit)
        self.assertEqual(INVINCIBLE2.starting_player, DEFAULT_RULES.starting_player)
        self.assertEqual(em.rules_profile_name(INVINCIBLE2), "invincible2")
        self.assertEqual(em.rules_profile_name(DEFAULT_RULES), "project")
        with self.assertRaisesRegex(ValueError, "invincible2"):
            em.parse_rules_profile({"rules_profile": "page"})

    def test_default_profiles_keep_their_clock(self) -> None:
        for name, rules in em.RULE_PROFILES.items():
            if name != "invincible2":
                self.assertFalse(is_clockless(rules), name)
                self.assertEqual(tablebase_horizon(rules), rules.no_progress_plies)

    def test_tablebases_keep_the_eighty_ply_horizon(self) -> None:
        self.assertEqual(TABLEBASE_HORIZON, 80)
        self.assertEqual(tablebase_horizon(INVINCIBLE2), 80)

    def test_native_boundary_translation(self) -> None:
        state = parse_position(WINNING, reversible_plies=300)
        self.assertEqual(native_clock_arguments(state, NO_PROGRESS_UNLIMITED), (0, NATIVE_CLOCK_OFF))
        self.assertEqual(native_clock_arguments(state, 80), (300, 80))
        self.assertEqual(without_clock(state).reversible_plies, 0)
        self.assertEqual(without_clock(state).board, state.board)


class LoneKingsTests(unittest.TestCase):
    # The page plays king against king on (1-12 plies in 40 relayed games before
    # it declared a draw itself; its king captured ours in 10 others).
    def test_lone_kings_without_a_capture_are_not_over(self) -> None:
        state = parse_position("B:BK1:RK32")
        self.assertTrue(is_lone_kings(state))
        self.assertFalse(legal_moves(state)[0].is_capture)
        self.assertFalse(rules_terminal_status(state, rules=INVINCIBLE2).terminal)
        self.assertFalse(rules_terminal_status(state, rules=DEFAULT_RULES).terminal)

    def test_lone_kings_with_a_capture_available_are_not_over(self) -> None:
        state = parse_position("B:BK14:RK10")
        self.assertTrue(is_lone_kings(state))
        self.assertTrue(legal_moves(state)[0].is_capture)
        self.assertFalse(rules_terminal_status(state, rules=INVINCIBLE2).terminal)

    def test_other_positions_are_unaffected(self) -> None:
        for fen in (WINNING, "B:BK1:RK31,32", "B:BM14:RK10"):
            state = parse_position(fen)
            self.assertFalse(is_lone_kings(state), fen)
            self.assertEqual(
                rules_terminal_status(state, rules=INVINCIBLE2), terminal_status(state, rules=INVINCIBLE2), fen
            )

    def test_clock_draw_is_gone_from_the_terminal_status(self) -> None:
        for clock in (79, 80, 100, 300):
            state = parse_position(WINNING, reversible_plies=clock)
            self.assertFalse(rules_terminal_status(state, rules=INVINCIBLE2).terminal, clock)
            self.assertEqual(rules_terminal_status(state, rules=DEFAULT_RULES).terminal, clock >= 80, clock)

    def test_third_occurrence_is_a_draw_under_both_profiles(self) -> None:
        state = parse_position(WINNING)
        for rules in (DEFAULT_RULES, INVINCIBLE2):
            self.assertFalse(rules_terminal_status(state, repetition_count=2, rules=rules).terminal)
            status = rules_terminal_status(state, repetition_count=3, rules=rules)
            self.assertTrue(status.terminal)
            self.assertIsNone(status.winner)


class PythonSearchTests(unittest.TestCase):
    def test_winning_position_is_not_a_draw_at_any_clock(self) -> None:
        reference = Engine(rules=INVINCIBLE2).search(
            parse_position(WINNING), SearchLimits(depth=4), history={}
        )
        self.assertGreater(reference.score, 900000)
        for clock in (79, 100, 300):
            state = parse_position(WINNING, reversible_plies=clock)
            result = Engine(rules=INVINCIBLE2).search(state, SearchLimits(depth=4), history={})
            self.assertEqual((result.move, result.score), (reference.move, reference.score), clock)

    def test_project_profile_still_draws_by_clock(self) -> None:
        state = parse_position(WINNING, reversible_plies=79)
        result = Engine(rules=DEFAULT_RULES).search(state, SearchLimits(depth=4), history={})
        self.assertEqual(result.score, 0)
        with self.assertRaises(ValueError):
            Engine(rules=DEFAULT_RULES).search(
                parse_position(WINNING, reversible_plies=80), SearchLimits(depth=4), history={}
            )

    def test_move_into_a_third_repetition_is_a_draw_under_both_profiles(self) -> None:
        root = parse_position(WINNING)
        for rules in (DEFAULT_RULES, INVINCIBLE2):
            best = Engine(rules=rules).search(root, SearchLimits(depth=4), history={}).move
            child = apply_move(root, best)
            history = Counter({root.position_key: 1, child.position_key: 2})
            result = Engine(rules=rules).search(root, SearchLimits(depth=4), history=history)
            scores = {candidate.move: candidate.score for candidate in result.candidates}
            self.assertEqual(scores[best], 0, rules.name)
            self.assertGreater(max(scores.values()), 900000, rules.name)

    def test_depth_is_capped_below_the_nnue_clock_buckets(self) -> None:
        engine = Engine(rules=INVINCIBLE2)
        result = engine.search(parse_position(WINNING), SearchLimits(depth=200, time_ms=200), history={})
        self.assertLessEqual(result.depth, 64)


class LearnedLossesTests(unittest.TestCase):
    def tearDown(self) -> None:
        em.close_global_engine()

    def test_not_loaded_for_the_clockless_profile(self) -> None:
        self.assertTrue(em.LEARNED_LOSSES_PATH.is_file())
        self.assertIsInstance(em.load_learned_losses(DEFAULT_RULES), LearnedLosses)
        self.assertIsNone(em.load_learned_losses(INVINCIBLE2))

    def test_not_applied_even_when_handed_to_the_engine(self) -> None:
        root = parse_position(WINNING)
        plain = Engine(rules=INVINCIBLE2).search(root, SearchLimits(depth=3), history={})
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "learned.jsonl"
            path.write_text(
                json.dumps({"position": format_position(apply_move(root, plain.move)), "lost_for": "black"}) + "\n",
                encoding="utf-8",
            )
            losses = LearnedLosses.load(path)
        again = Engine(rules=INVINCIBLE2, learned_losses=losses).search(root, SearchLimits(depth=3), history={})
        self.assertEqual(again.move, plain.move)
        skipped = Engine(rules=DEFAULT_RULES, learned_losses=losses).search(root, SearchLimits(depth=3), history={})
        self.assertNotEqual(skipped.move, plain.move)

    def test_engine_manager_loads_by_profile_and_follows_a_switch(self) -> None:
        em.close_global_engine()
        engine = em.get_default_engine(threads=1, hash_mb=16, rules_profile="invincible2")
        self.assertIsNone(engine.learned_losses)
        self.assertIs(em.get_default_engine(threads=1, hash_mb=16, rules_profile="project"), engine)
        self.assertIsNotNone(engine.learned_losses)
        em.get_default_engine(threads=1, hash_mb=16, rules_profile="invincible2")
        self.assertIsNone(engine.learned_losses)
        provenance = em.engine_search_provenance(engine)
        self.assertEqual((provenance["rules_profile"], provenance["rules_no_progress_plies"]), ("invincible2", None))
        em.get_default_engine(threads=1, hash_mb=16, rules_profile="project")
        provenance = em.engine_search_provenance(engine)
        self.assertEqual((provenance["rules_profile"], provenance["rules_no_progress_plies"]), ("project", 80))


class NativeClocklessTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        compiler = _compiler()
        if compiler is None:
            raise unittest.SkipTest("a C compiler is required for the native clockless tests")
        (ROOT / "build").mkdir(exist_ok=True)
        build = Path(tempfile.mkdtemp(prefix="clockless-tests-", dir=ROOT / "build"))
        cls.addClassCleanup(shutil.rmtree, build, ignore_errors=True)
        flags = ["-O2", "-std=c17", "-shared", "-DMAKHOS_NO_MAIN=1"]
        if os.name != "nt":
            flags += ["-fPIC", "-D_POSIX_C_SOURCE=200809L"]
        cls.library = build / ("native" + (".dll" if os.name == "nt" else ".so"))
        process = subprocess.run(
            [compiler, *flags, str(ROOT / "native/makhos_native.c"), "-o", str(cls.library)],
            cwd=ROOT, capture_output=True, text=True, check=False,
        )
        if process.returncode:
            raise AssertionError(process.stderr)

    def search(self, fen, *, clock=0, limit=NO_PROGRESS_UNLIMITED, history=None, depth=8):
        state = parse_position(fen, reversible_plies=clock)
        with NativeSearch(self.library, hash_power=16, persistent=True) as engine:
            self.assertTrue(engine.supports_clock_off)
            return state, engine.search(
                state, depth=depth, time_ms=None, no_progress_plies=limit, repetition_limit=3,
                history=history if history is not None else {state.position_key: 1},
            )

    def test_clock_never_draws(self) -> None:
        for fen in (WINNING, "B:BM19,21,30,32:RM2,10,13,14"):
            _, reference = self.search(fen)
            for clock in (79, 100, 300):
                _, result = self.search(fen, clock=clock)
                self.assertEqual(
                    (result.move, result.score, result.nodes), (reference.move, reference.score, reference.nodes),
                    (fen, clock),
                )
        _, win = self.search(WINNING, clock=79)
        self.assertGreater(win.score, 900000)

    def test_project_limit_is_still_a_draw(self) -> None:
        _, result = self.search(WINNING, clock=79, limit=80)
        self.assertEqual(result.score, 0)

    def test_third_repetition_is_a_draw_with_and_without_the_clock(self) -> None:
        for limit in (80, NO_PROGRESS_UNLIMITED):
            root, reference = self.search(WINNING, limit=limit)
            child = apply_move(root, reference.move)
            history = {root.position_key: 1, child.position_key: 2}
            _, result = self.search(WINNING, limit=limit, history=history)
            self.assertNotEqual(result.move, reference.move, limit)
            self.assertGreater(result.score, 900000, limit)

    def test_lone_kings_root_is_searched(self) -> None:
        for fen in ("B:BK1:RK32", "R:BK1:RK32", "B:BK14:RK10"):
            state, result = self.search(fen, depth=6)
            self.assertIn(result.move, legal_moves(state), fen)
        _, capture = self.search("B:BK14:RK10", depth=4)
        self.assertGreater(capture.score, 900000)


if __name__ == "__main__":
    unittest.main()
