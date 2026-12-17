"""Check the native clockless tablebases against the pure-Python reference.

  full    every position of 2-3 pieces, solved from scratch by
          makhos.clockless_solver, plus the 4-piece king signatures
          (0,2,0,2), (0,1,0,3), (0,3,0,1) solved on top of the Python
          3-piece result: value and distance must match exactly.
  sample  random positions of the given piece counts: Python move
          generation and makhos.clockless terminal rules recompute each
          value from the table values of its children (local minimax,
          including distances).

Usage:
  python tools/tb_clockless/verify_python.py full   <dir>
  python tools/tb_clockless/verify_python.py sample <dir> <pieces> <count> [seed]
"""

from __future__ import annotations

import json
import random
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from makhos.clockless import rules_terminal_status  # noqa: E402
from makhos.clockless_solver import CLOCKLESS_RULES, signatures, solve  # noqa: E402
from makhos.clockless_tablebase import ClocklessTablebase, state_at  # noqa: E402
from makhos.core import State, apply_move, format_position, legal_moves  # noqa: E402
from makhos.ranked_tablebase import _completion_count  # noqa: E402


def compare(table: ClocklessTablebase, solved: dict, label: str) -> dict:
    mismatches = 0
    examples = []
    counts = {"win": 0, "draw": 0, "loss": 0}
    for (board, turn), expected in solved.items():
        state = State(board, turn)
        stored = table.code(state)
        if expected == 0:
            counts["draw"] += 1
        elif (expected - 1) & 1:
            counts["win"] += 1
        else:
            counts["loss"] += 1
        if stored != expected:
            mismatches += 1
            if len(examples) < 5:
                examples.append({"position": format_position(state), "native": stored, "python": expected})
    return {"set": label, "positions": len(solved), "mismatches": mismatches, **counts, "examples": examples}


def command_full(directory: str) -> int:
    table = ClocklessTablebase(directory)
    results = []
    start = time.time()
    small = solve(signatures(2) + signatures(3))
    results.append(compare(table, small, "all 2-3 piece positions") | {"seconds": round(time.time() - start, 1)})
    for counts in ((0, 2, 0, 2), (0, 1, 0, 3), (0, 3, 0, 1)):
        start = time.time()
        solved = solve([counts], outside=lambda child: small[(child.board, child.turn)])
        results.append(compare(table, solved, f"4-piece {counts}") | {"seconds": round(time.time() - start, 1)})
    print(json.dumps(results, indent=1))
    return 0 if all(result["mismatches"] == 0 for result in results) else 1


def expected_code(table: ClocklessTablebase, state: State) -> int:
    status = rules_terminal_status(state, rules=CLOCKLESS_RULES)
    if status.terminal:
        return 1 if status.winner is not None else 0
    min_loss = None
    max_win = None
    any_draw = False
    for move in legal_moves(state):
        child = apply_move(state, move, validate=False)
        code = table.probe(child)
        if code.distance is None:
            any_draw = True
        elif code.distance & 1:
            max_win = code.distance if max_win is None else max(max_win, code.distance)
        else:
            min_loss = code.distance if min_loss is None else min(min_loss, code.distance)
    if min_loss is not None:
        return min_loss + 2
    if any_draw:
        return 0
    assert max_win is not None
    return max_win + 2


def command_sample(directory: str, pieces: int, count: int, seed: int) -> int:
    table = ClocklessTablebase(directory)
    rng = random.Random(seed)
    sigs = signatures(pieces)
    weights = [_completion_count(0, *counts) for counts in sigs]
    mismatches = 0
    tally = {"win": 0, "draw": 0, "loss": 0}
    examples = []
    start = time.time()
    for _ in range(count):
        counts = rng.choices(sigs, weights=weights)[0]
        index = rng.randrange(_completion_count(0, *counts) * 2)
        state = state_at(counts, index)
        stored = table.code(state)
        expected = expected_code(table, state)
        tally["draw" if stored == 0 else ("win" if (stored - 1) & 1 else "loss")] += 1
        if stored != expected:
            mismatches += 1
            if len(examples) < 5:
                examples.append({"position": format_position(state), "native": stored, "python": expected})
    print(json.dumps({
        "set": f"random {pieces}-piece positions", "seed": seed, "positions": count,
        "mismatches": mismatches, **tally, "examples": examples,
        "seconds": round(time.time() - start, 1),
    }, indent=1))
    return 0 if mismatches == 0 else 1


def main(argv: list[str]) -> int:
    if len(argv) == 3 and argv[1] == "full":
        return command_full(argv[2])
    if len(argv) in (5, 6) and argv[1] == "sample":
        seed = int(argv[5]) if len(argv) == 6 else 20261122
        return command_sample(argv[2], int(argv[3]), int(argv[4]), seed)
    print(__doc__)
    return 2


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
