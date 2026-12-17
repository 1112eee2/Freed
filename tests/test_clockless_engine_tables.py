"""Under the invincible2 profile the engine takes tablebase values from the clockless tables.

Root choices use the Python reader (makhos.clockless_tablebase) as the table,
so these tests need the tables (MAKHOS_TBC_DIR) but no DLL.
"""

from collections import Counter
import random
import unittest

from makhos.clockless_tablebase import ClocklessTablebase
from makhos.clockless_solver import signatures
from makhos.core import apply_move, legal_moves
from makhos.engine_manager import INVINCIBLE2_RULES
from makhos.exact import Outcome
from makhos.native_clockless import default_clockless_directory
from makhos.ranked_tablebase import _completion_count
from makhos.clockless_tablebase import state_at
from makhos.clockless import rules_terminal_status
from makhos.search import MATE_SCORE, Engine, Mode, SearchLimits

TABLES = default_clockless_directory()
HAVE_TABLES = (TABLES / "tbc_0101.bin").is_file() and (TABLES / "tbc_3030.bin").is_file()
LIMITS = SearchLimits(depth=4, time_ms=1000)


def child_value(table, state, move, counts):
    child = apply_move(state, move, validate=False)
    status = rules_terminal_status(
        child, repetition_count=counts.get(child.position_key, 0) + 1, rules=INVINCIBLE2_RULES)
    if status.terminal:
        return (Outcome.DRAW, None) if status.winner is None else (Outcome.WIN, 1)
    probe = table.probe(child)
    if probe.outcome == Outcome.DRAW:
        return Outcome.DRAW, None
    return Outcome(-probe.outcome), probe.distance + 1


@unittest.skipUnless(HAVE_TABLES, "clockless tables missing")
class ClocklessRootTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.table = ClocklessTablebase(TABLES)

    @classmethod
    def tearDownClass(cls):
        cls.table.close()

    def engine(self, rules=INVINCIBLE2_RULES):
        engine = Engine(rules)
        engine.clockless_tablebase = self.table
        engine.clockless_tablebase_required = True
        return engine

    def sample(self, outcome, count, seed=5):
        rng = random.Random(seed)
        found = []
        while len(found) < count:
            counts = rng.choice(signatures(rng.choice((3, 4, 5))))
            state = state_at(counts, rng.randrange(_completion_count(0, *counts) * 2))
            if len(legal_moves(state)) < 2:
                continue
            if rules_terminal_status(state, rules=INVINCIBLE2_RULES).terminal:
                continue
            if self.table.probe(state).outcome == outcome:
                found.append(state)
        return found

    def test_wins_take_the_shortest_win(self):
        for state in self.sample(Outcome.WIN, 40):
            engine = self.engine()
            result = engine.search(state, limits=LIMITS, mode=Mode.WIN)
            counts = Counter({state.position_key: 1})
            values = [child_value(self.table, state, move, counts) for move in legal_moves(state)]
            shortest = min(distance for outcome, distance in values if outcome == Outcome.WIN)
            self.assertEqual(engine.last_search_backend, "clockless-tablebase")
            self.assertEqual(child_value(self.table, state, result.move, counts), (Outcome.WIN, shortest))
            self.assertEqual(result.bound.exact_outcome, Outcome.WIN)
            self.assertEqual(result.score, MATE_SCORE - shortest)
            self.assertEqual(self.table.probe(state).distance, shortest)

    def test_draws_keep_the_draw_and_losses_resist_longest(self):
        for state in self.sample(Outcome.DRAW, 25, seed=6):
            result = self.engine().search(state, limits=LIMITS)
            self.assertEqual(child_value(self.table, state, result.move, {})[0], Outcome.DRAW)
        for state in self.sample(Outcome.LOSS, 25, seed=7):
            result = self.engine().search(state, limits=LIMITS)
            values = [child_value(self.table, state, move, {}) for move in legal_moves(state)]
            longest = max(distance for _, distance in values)
            self.assertEqual(child_value(self.table, state, result.move, {}), (Outcome.LOSS, longest))

    def test_third_occurrence_child_counts_as_a_draw(self):
        for state in self.sample(Outcome.WIN, 30, seed=8):
            counts = Counter({state.position_key: 1})
            wins = [move for move in legal_moves(state)
                    if child_value(self.table, state, move, counts)[0] == Outcome.WIN]
            if len(wins) < 2:
                continue
            first = self.engine().search(state, limits=LIMITS, history=counts).move
            blocked = apply_move(state, first, validate=False).position_key
            history = Counter(counts)
            history[blocked] = 2
            second = self.engine().search(state, limits=LIMITS, history=history).move
            self.assertNotEqual(second, first)
            self.assertEqual(child_value(self.table, state, second, history)[0], Outcome.WIN)
            return
        self.skipTest("no sample with two winning moves")

    def test_project_rules_ignore_the_clockless_tables(self):
        state = self.sample(Outcome.WIN, 1)[0]
        engine = Engine()
        engine.clockless_tablebase = self.table
        engine.clockless_tablebase_required = True
        engine.search(state, limits=SearchLimits(depth=2))
        self.assertNotEqual(engine.last_search_backend, "clockless-tablebase")
        self.assertTrue(engine._clock_layered_tables_allowed())


class RequiredWithoutTablesTests(unittest.TestCase):
    def test_no_clock_layered_fallback(self):
        engine = Engine(INVINCIBLE2_RULES, native_endgame_enabled=True)
        engine.native_endgame_search = object()
        engine.clockless_tablebase_required = True
        state = state_at((0, 2, 0, 2), 12345)
        self.assertFalse(engine._clock_layered_tables_allowed())
        self.assertFalse(engine._can_use_native_endgame(state, proof_strategy_used=False))
        self.assertIsNone(engine._probe_exact(state))


if __name__ == "__main__":
    unittest.main()
