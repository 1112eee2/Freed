"""The ranked probe's ``progress`` (horizon - threshold), used by the C4 TB win band."""

import ctypes as C
from dataclasses import replace
from pathlib import Path
import random
import unittest

from makhos.core import BLACK_KING, BLACK_MAN, RED_KING, RED_MAN, apply_move, legal_moves, parse_position
from makhos.native_endgame import NativeEndgameTablebase, Position, Probe

ROOT = Path(__file__).resolve().parents[1]
C4_LIBRARY = ROOT / "build/freed_v2_0_0/endgame_c4/bmi2/makhos_endgame_search_nnue.dll"
TB4 = ROOT / "build/tb4_np80.compact.bin"


def raw_probe(tablebase: NativeEndgameTablebase, state) -> Probe | None:
    red = black = kings = 0
    for square, piece in enumerate(state.board):
        if piece in (RED_MAN, RED_KING):
            red |= 1 << square
        elif piece in (BLACK_MAN, BLACK_KING):
            black |= 1 << square
        if piece in (RED_KING, BLACK_KING):
            kings |= 1 << square
    out = Probe(C.sizeof(Probe), 1)
    position = Position(red, black, kings, state.turn, state.reversible_plies)
    status = tablebase._dll.makhos_tb_set_probe(tablebase._handle, C.byref(position), C.byref(out))
    return None if status else out


def random_positions(count: int, seed: int):
    """Legal-looking 2 v 2 positions; the probe rejects the few it cannot rank."""
    rng = random.Random(seed)
    while count:
        squares = rng.sample(range(1, 33), 4)
        groups: dict[str, list[int]] = {}
        for colour, square in zip("BBRR", squares):
            groups.setdefault(colour + rng.choice("MK"), []).append(square)
        text = rng.choice("RB") + "".join(f":{kind}{','.join(map(str, sorted(cells)))}"
                                          for kind, cells in sorted(groups.items()))
        try:
            state = parse_position(text)
        except ValueError:
            continue
        if legal_moves(state):
            count -= 1
            yield state


@unittest.skipUnless(C4_LIBRARY.is_file() and TB4.is_file(), "C4 DLL and TB4 artifacts are required")
class TablebaseProgressTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tablebase = NativeEndgameTablebase(library=C4_LIBRARY, ranked_paths=(TB4,))
        self.horizon = self.tablebase.no_progress_plies

    def tearDown(self) -> None:
        self.tablebase.close()

    def test_progress_is_the_threshold_distance_and_a_winner_can_lower_it(self) -> None:
        wins = decisive = 0
        for state in random_positions(4000, 20261022):
            probe = raw_probe(self.tablebase, state)
            if probe is None:
                continue
            if probe.outcome == 0:
                self.assertEqual(probe.progress, 0)
                continue
            # The WIN/LOSS holds exactly while the clock stays below the threshold.
            threshold = self.horizon - probe.progress
            self.assertNotEqual(raw_probe(self.tablebase, replace(state, reversible_plies=threshold - 1)).outcome, 0)
            self.assertEqual(raw_probe(self.tablebase, replace(state, reversible_plies=threshold)).outcome, 0)
            decisive += 1
            if probe.outcome != 1:
                continue
            lowered = False
            for move in legal_moves(state):
                child = apply_move(state, move)
                if sum(1 for cell in child.board if cell) < 4:
                    lowered = True  # a capture into a smaller won table
                    break
                reply = raw_probe(self.tablebase, child)
                if reply.outcome == -1 and (child.reversible_plies == 0 or reply.progress < probe.progress):
                    lowered = True
                    break
            self.assertTrue(lowered, f"no winning move lowers progress in {state}")
            wins += 1
        self.assertGreater(wins, 50)
        self.assertGreater(decisive, wins)


V2_C4_LIBRARY = ROOT / "build/freed_v2_0_0/endgame_c4/bmi2/makhos_endgame_search_nnue.dll"
V2_MODEL = ROOT / "build/freed_v2_0_0/model/model.mknnue"
TB3_FILE = ROOT / "data/tb3_np80.tb3"
TB5 = ROOT / "build/tb5_np80.compact.bin"
TB6 = ROOT / "build/tb6_np80.compact.bin"


@unittest.skipUnless(
    V2_C4_LIBRARY.is_file() and V2_MODEL.is_file() and TB3_FILE.is_file() and TB4.is_file() and TB5.is_file() and TB6.is_file(),
    "Freed V2 C4 DLL, model, and TB3-6 artifacts are required",
)
class EndgameTbBandNoRepetitionTests(unittest.TestCase):
    def test_external_no_repetition_prefers_progress_over_shuffle(self) -> None:
        from makhos.compact_tb3 import CompactTablebase
        from makhos.engine_manager import RULE_PROFILES
        from makhos.native_endgame_search import NativeEndgameSearch
        from makhos.ranked_tablebase import RankedTablebase
        from makhos.search import Engine, Mode, SearchLimits

        tb3 = CompactTablebase(TB3_FILE)
        ranked = [RankedTablebase(TB4), RankedTablebase(TB5), RankedTablebase(TB6)]
        owner = NativeEndgameTablebase(tb3, library=V2_C4_LIBRARY, ranked_paths=(TB4, TB5, TB6), no_progress_plies=80)
        eg = NativeEndgameSearch(owner, nnue_model=V2_MODEL)
        try:
            eng = Engine(
                rules=RULE_PROFILES["external-no-repetition"],
                ranked_tablebases=ranked,
                native_tablebase=tb3,
                native_endgame_enabled=True,
            )
            eng.native_endgame_search = eg
            # Regression: previously every winning TB6 move tied at +1,000,000 and shuffled 8-4 <-> 4-8.
            for fen, rev in (
                ("R:BM27,31:BK2:RM13,14:RK8", 0),
                ("R:BM27,31:BK16:RM13,14:RK8", 8),
                ("R:BM27,31:BK19:RM13,14:RK4", 10),
            ):
                res = eng.search(parse_position(fen, reversible_plies=rev), SearchLimits(depth=4, time_ms=2000), mode=Mode.BEST)
                self.assertEqual(res.move.notation, "14-17", f"expected progress move 14-17 for {fen} (rev={rev})")
                self.assertGreaterEqual(res.score, 990_000)
        finally:
            eg.close()
            owner.close()
            for tb in ranked:
                tb.close()


if __name__ == "__main__":
    unittest.main()
