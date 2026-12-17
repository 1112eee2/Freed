"""Pure-Python clockless solver, the independent reference for the tablebases.

Built only on ``makhos.core`` (moves) and ``makhos.clockless`` (terminal
rules), with its own enumeration and its own algorithm: forward edges, then
distance levels d = 0, 1, 2, ... where a position is LOSS at d when it has
moves, every child is a WIN and the longest of them is d - 1, and WIN at d
when its shortest losing child is at d - 1.  What is left when two
consecutive levels add nothing (and every exit distance is behind) is a draw.
Distances count plies to the end of the game (no legal move) with best play.

It shares no code with ``native/makhos_tb_clockless.c`` (which pushes
counters along un-moves) except the rules modules both must follow.
"""

from __future__ import annotations

from itertools import combinations, permutations
from typing import Callable, Iterable, Iterator

from .clockless import NO_PROGRESS_UNLIMITED, rules_terminal_status
from .core import (
    BLACK,
    BLACK_KING,
    BLACK_MAN,
    EMPTY,
    RED,
    RED_KING,
    RED_MAN,
    Rules,
    State,
    apply_move,
    legal_moves,
)

CLOCKLESS_RULES = Rules(no_progress_plies=NO_PROGRESS_UNLIMITED)
_KINDS = (BLACK_MAN, BLACK_KING, RED_MAN, RED_KING)

Key = tuple[tuple[int, ...], int]


def _allowed(piece: int, square: int) -> bool:
    row = square // 4
    if piece == BLACK_MAN:
        return row != 0
    if piece == RED_MAN:
        return row != 7
    return True


def boards_for(counts: tuple[int, int, int, int]) -> Iterator[tuple[int, ...]]:
    """Every board with exactly these (bm, bk, rm, rk) counts."""

    pieces: list[int] = []
    for kind, count in zip(_KINDS, counts):
        pieces.extend([kind] * count)
    total = len(pieces)
    seen: set[tuple[int, ...]] = set()
    for squares in combinations(range(32), total):
        for arrangement in set(permutations(pieces)):
            if not all(_allowed(piece, square) for piece, square in zip(arrangement, squares)):
                continue
            board = [EMPTY] * 32
            for piece, square in zip(arrangement, squares):
                board[square] = piece
            key = tuple(board)
            if key not in seen:
                seen.add(key)
                yield key
        seen.clear()


def signatures(piece_count: int) -> list[tuple[int, int, int, int]]:
    result = []
    for bm in range(piece_count + 1):
        for bk in range(piece_count + 1 - bm):
            for rm in range(piece_count + 1 - bm - bk):
                rk = piece_count - bm - bk - rm
                if bm + bk and rm + rk:
                    result.append((bm, bk, rm, rk))
    return result


def solve(
    signature_list: Iterable[tuple[int, int, int, int]],
    outside: Callable[[State], int] | None = None,
) -> dict[Key, int]:
    """Codes (0 draw, else plies + 1; odd plies = side to move wins) for every
    position of the given signatures.

    Children outside the set are given by ``outside`` (a code); children whose
    side to move has no legal move need no lookup.
    """

    keys: list[Key] = []
    index: dict[Key, int] = {}
    for counts in signature_list:
        for board in boards_for(counts):
            for turn in (RED, BLACK):
                index[(board, turn)] = len(keys)
                keys.append((board, turn))
    size = len(keys)
    code = [-1] * size          # -1 unknown
    children: list[list[int]] = [[] for _ in range(size)]
    exit_codes: list[list[int]] = [[] for _ in range(size)]
    for position, (board, turn) in enumerate(keys):
        state = State(board, turn)
        status = rules_terminal_status(state, rules=CLOCKLESS_RULES)
        if status.terminal:
            code[position] = 1 if status.winner is not None else 0
            continue
        for move in legal_moves(state):
            child = apply_move(state, move, validate=False)
            child_index = index.get((child.board, child.turn))
            if child_index is not None:
                children[position].append(child_index)
            elif not legal_moves(child):
                exit_codes[position].append(1)
            elif outside is None:
                raise ValueError("child outside the solved set and no outside lookup")
            else:
                exit_codes[position].append(outside(child))
    max_exit = max((value - 1 for values in exit_codes for value in values if value), default=0)
    distance = 1
    quiet_levels = 0
    while True:
        changed = False
        updates: list[tuple[int, int]] = []
        for position in range(size):
            if code[position] != -1:
                continue
            values = [code[child] for child in children[position]] + exit_codes[position]
            if distance & 1:
                # WIN at `distance`: a child LOSS at distance - 1.
                if any(value == distance for value in values if value > 0 and (value - 1) % 2 == 0):
                    updates.append((position, distance + 1))
            else:
                if values and all(value > 0 and (value - 1) & 1 for value in values):
                    if max(value - 1 for value in values) == distance - 1:
                        updates.append((position, distance + 1))
        for position, value in updates:
            code[position] = value
            changed = True
        quiet_levels = 0 if changed else quiet_levels + 1
        if quiet_levels >= 2 and distance > max_exit + 1:
            break
        distance += 1
    return {key: (0 if code[position] == -1 else code[position]) for position, key in enumerate(keys)}
