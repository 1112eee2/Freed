"""Positions the engine has learned are lost, from analysis of lost games.

Each entry is a position and the side that loses it. At the root, the engine does not play a move that reaches a
position listed as lost for it, or that lets the opponent force one: within ``FORCED_PLIES`` plies the opponent
may choose any move while every reply of ours is the only legal move (a capture sequence, for example). When every
root move is avoided the engine searches them all as usual.

File: one JSON object per line, ``{"position": "B:BM..:RM..", "lost_for": "black", "reason": ..., "evidence": ...}``;
``position`` and ``lost_for`` are read. Blank lines and lines starting with ``#`` are skipped.
"""

from __future__ import annotations

import hashlib
import json
from collections.abc import Iterable
from pathlib import Path

from .core import BLACK, RED, Move, State, apply_move, legal_moves, parse_position

FORCED_PLIES = 8
COLOURS = {"black": BLACK, "red": RED}


def _pieces(board: tuple[int, ...]) -> int:
    return sum(1 for piece in board if piece)


class LearnedLosses:
    def __init__(self, entries: Iterable[tuple[State, int]] = (), *, source: str | None = None,
                 sha256: str | None = None):
        self.lost = {state.position_key: loser for state, loser in entries}
        # Pieces never come back, so a position with fewer pieces than every entry cannot reach one.
        self.min_pieces = min((_pieces(key[0]) for key in self.lost), default=0)
        self.source = source
        self.sha256 = sha256

    @classmethod
    def load(cls, path: str | Path) -> "LearnedLosses":
        path = Path(path)
        data = path.read_bytes()
        entries = []
        for number, line in enumerate(data.decode("utf-8").splitlines(), 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            try:
                row = json.loads(line)
                entries.append((parse_position(row["position"]), COLOURS[row["lost_for"]]))
            except (ValueError, KeyError, TypeError) as error:
                raise ValueError(f"{path}:{number}: {error!r}") from error
        return cls(entries, source=str(path), sha256=hashlib.sha256(data).hexdigest())

    def __len__(self) -> int:
        return len(self.lost)

    def avoided(self, state: State, moves: Iterable[Move]) -> tuple[Move, ...]:
        """The root moves that reach, or let the opponent force, a position listed as lost for the mover."""
        if not self.lost:
            return ()
        return tuple(m for m in moves if self._forced_loss(apply_move(state, m, validate=False), state.turn,
                                                         FORCED_PLIES - 1))

    def _forced_loss(self, state: State, loser: int, plies: int) -> bool:
        if self.lost.get(state.position_key) == loser:
            return True
        if plies == 0 or _pieces(state.board) < self.min_pieces:
            return False
        moves = legal_moves(state)
        if state.turn == loser:
            return len(moves) == 1 and self._forced_loss(apply_move(state, moves[0], validate=False), loser,
                                                         plies - 1)
        return any(self._forced_loss(apply_move(state, m, validate=False), loser, plies - 1) for m in moves)
