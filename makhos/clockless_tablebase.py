"""Reader for the clockless (game-theoretic) WDL + distance tablebases.

The tables are built by ``native/makhos_tb_clockless.c`` under the rules of
``makhos.clockless``: no no-progress limit, threefold repetition is a draw
(positions the retrograde fixpoint leaves unresolved are draws), and one king
against one king is a draw when the side to move has a legal move and none of
them is a capture.  A side with no legal move loses.  Move rules are
``makhos.core``.

Layout: one file per material signature, ``tbc_<bm><bk><rm><rk>.bin``, an
80-byte header then one little-endian uint16 per position at
``rank * 2 + (turn == BLACK)`` (the rank of ``makhos.ranked_tablebase``).
Code 0 is a draw; code v > 0 means the game ends in ``v - 1`` plies with best
play (the winner shortest, the loser longest), and the side to move wins
exactly when ``v - 1`` is odd.

The value does not depend on ``reversible_plies`` (there is no clock), so any
clock is accepted.  It is the value of the position without history: a game
that already repeated the position twice is a draw whatever the table says.
"""

from __future__ import annotations

from dataclasses import dataclass
import mmap
from pathlib import Path
import struct

from .core import BLACK, BLACK_KING, BLACK_MAN, EMPTY, RED, RED_KING, RED_MAN, State
from .exact import Outcome
from .ranked_tablebase import _completion_count, _rank_board, _unrank_board

MAGIC = b"MKTBCL01"
VERSION = 1
HEADER = struct.Struct("<8sII4BIQQQQQIIQ")
# Header rule flags. Bit 0 marked the retired lone-kings draw (tables built
# before 2026-11-22); only tables without it are read.
RULE_FLAGS = 0
MAX_PIECES = 6
RULES_DESCRIPTION = (
    "no no-progress limit; threefold repetition = draw; one king vs one king "
    "is played on (no lone-kings draw); no legal move = loss; "
    "moves per makhos/core.py"
)
_PIECE_TYPE = {BLACK_MAN: 0, BLACK_KING: 1, RED_MAN: 2, RED_KING: 3}

assert HEADER.size == 80


@dataclass(frozen=True, slots=True)
class ClocklessProbe:
    outcome: Outcome
    distance: int | None
    """Plies until the game ends with best play; None for a draw."""


def decode(code: int) -> ClocklessProbe:
    if code == 0:
        return ClocklessProbe(Outcome.DRAW, None)
    distance = code - 1
    return ClocklessProbe(Outcome.WIN if distance & 1 else Outcome.LOSS, distance)


def encode(outcome: Outcome, distance: int | None) -> int:
    if outcome == Outcome.DRAW:
        return 0
    if distance is None or distance < 0 or (distance & 1) != (outcome == Outcome.WIN):
        raise ValueError("distance parity must match the outcome")
    return distance + 1


def signature_of(board: tuple[int, ...]) -> tuple[int, int, int, int]:
    counts = [0, 0, 0, 0]
    for piece in board:
        kind = _PIECE_TYPE.get(piece)
        if kind is not None:
            counts[kind] += 1
        elif piece != EMPTY:
            raise ValueError(f"unknown piece value {piece}")
    return counts[0], counts[1], counts[2], counts[3]


def signature_file_name(counts: tuple[int, int, int, int]) -> str:
    return "tbc_{}{}{}{}.bin".format(*counts)


def position_index(state: State, counts: tuple[int, int, int, int]) -> int:
    return _rank_board(state.board, counts) * 2 + (1 if state.turn == BLACK else 0)


def state_at(counts: tuple[int, int, int, int], index: int) -> State:
    board = _unrank_board(index >> 1, counts)
    return State(board, BLACK if index & 1 else RED)


def pack_header(
    counts: tuple[int, int, int, int],
    *,
    wins: int,
    draws: int,
    losses: int,
    max_distance: int,
    payload_fnv1a64: int,
    rule_flags: int = RULE_FLAGS,
) -> bytes:
    boards = _completion_count(0, *counts)
    return HEADER.pack(
        MAGIC, VERSION, 2, *counts, sum(counts), boards, boards * 2,
        wins, draws, losses, max_distance, rule_flags, payload_fnv1a64,
    )


def fnv1a64(data: bytes | memoryview) -> int:
    value = 1_469_598_103_934_665_603
    mask = (1 << 64) - 1
    for byte in bytes(data):
        value ^= byte
        value = (value * 1_099_511_628_211) & mask
    return value


def write_signature_file(
    directory: str | Path,
    counts: tuple[int, int, int, int],
    codes: list[int],
    *,
    rule_flags: int = RULE_FLAGS,
) -> Path:
    """Write one signature file from codes in index order (small tables, tests)."""

    boards = _completion_count(0, *counts)
    if len(codes) != boards * 2:
        raise ValueError("one code per position is required")
    payload = struct.pack(f"<{len(codes)}H", *codes)
    wins = sum(1 for code in codes if code and (code - 1) & 1)
    losses = sum(1 for code in codes if code and not (code - 1) & 1)
    header = pack_header(
        counts,
        wins=wins,
        draws=len(codes) - wins - losses,
        losses=losses,
        max_distance=max((code - 1 for code in codes if code), default=0),
        payload_fnv1a64=fnv1a64(payload),
        rule_flags=rule_flags,
    )
    path = Path(directory) / signature_file_name(counts)
    path.write_bytes(header + payload)
    return path


class _SignatureFile:
    def __init__(self, path: Path, counts: tuple[int, int, int, int]) -> None:
        self.path = path
        self.counts = counts
        self._file = path.open("rb")
        try:
            self._map = mmap.mmap(self._file.fileno(), 0, access=mmap.ACCESS_READ)
        except Exception:
            self._file.close()
            raise
        try:
            self._validate()
        except Exception:
            self.close()
            raise

    def _validate(self) -> None:
        if len(self._map) < HEADER.size:
            raise ValueError(f"{self.path}: truncated header")
        (
            magic, version, entry_bytes, bm, bk, rm, rk, piece_count, boards,
            positions, wins, draws, losses, max_distance, rule_flags, fnv,
        ) = HEADER.unpack_from(self._map, 0)
        if magic != MAGIC or version != VERSION or entry_bytes != 2:
            raise ValueError(f"{self.path}: not a clockless tablebase v1 file")
        if (bm, bk, rm, rk) != self.counts or piece_count != sum(self.counts):
            raise ValueError(f"{self.path}: material signature mismatch")
        if rule_flags != RULE_FLAGS:
            raise ValueError(f"{self.path}: built with other draw rules (flags {rule_flags})")
        expected_boards = _completion_count(0, *self.counts)
        if boards != expected_boards or positions != boards * 2:
            raise ValueError(f"{self.path}: size fields mismatch")
        if wins + draws + losses != positions:
            raise ValueError(f"{self.path}: W/D/L counts do not add up")
        if len(self._map) != HEADER.size + positions * 2:
            raise ValueError(f"{self.path}: file length mismatch")
        self.positions = positions
        self.wins, self.draws, self.losses = wins, draws, losses
        self.max_distance = max_distance
        self.payload_fnv1a64 = fnv

    def code(self, index: int) -> int:
        if not 0 <= index < self.positions:
            raise IndexError("position index outside the signature")
        offset = HEADER.size + index * 2
        return self._map[offset] | (self._map[offset + 1] << 8)

    def verify_checksum(self) -> None:
        if fnv1a64(memoryview(self._map)[HEADER.size:]) != self.payload_fnv1a64:
            raise ValueError(f"{self.path}: payload checksum mismatch")

    def close(self) -> None:
        if hasattr(self, "_map"):
            self._map.close()
        self._file.close()


class ClocklessTablebase:
    """Probe clockless W/D/L and distance for positions of 2..max_pieces pieces."""

    def __init__(self, directory: str | Path, *, max_pieces: int = MAX_PIECES) -> None:
        self.directory = Path(directory).resolve()
        if not self.directory.is_dir():
            raise FileNotFoundError(self.directory)
        if not 2 <= max_pieces <= MAX_PIECES:
            raise ValueError("max_pieces must be within 2..6")
        self.max_pieces = max_pieces
        self._files: dict[tuple[int, int, int, int], _SignatureFile] = {}

    def _signature(self, counts: tuple[int, int, int, int]) -> _SignatureFile:
        handle = self._files.get(counts)
        if handle is None:
            path = self.directory / signature_file_name(counts)
            if not path.is_file():
                raise ValueError(f"no clockless table for material {counts}")
            handle = _SignatureFile(path, counts)
            self._files[counts] = handle
        return handle

    def supports(self, state: State) -> bool:
        counts = signature_of(state.board)
        return (
            2 <= sum(counts) <= self.max_pieces
            and counts[0] + counts[1] > 0
            and counts[2] + counts[3] > 0
            and (self.directory / signature_file_name(counts)).is_file()
        )

    def probe(self, state: State) -> ClocklessProbe:
        """Value for the side to move; ValueError when the table cannot answer.

        A side to move without pieces has lost (distance 0).  A position where
        only the opponent has no pieces cannot arise in a game and is refused.
        """

        counts = signature_of(state.board)
        own = counts[0] + counts[1] if state.turn == BLACK else counts[2] + counts[3]
        other_side = counts[2] + counts[3] if state.turn == BLACK else counts[0] + counts[1]
        if own == 0:
            return ClocklessProbe(Outcome.LOSS, 0)
        if other_side == 0:
            raise ValueError("a side without pieces: the game is already over")
        if sum(counts) > self.max_pieces:
            raise ValueError(f"clockless tables cover at most {self.max_pieces} pieces")
        handle = self._signature(counts)
        return decode(handle.code(position_index(state, counts)))

    def code(self, state: State) -> int:
        counts = signature_of(state.board)
        return self._signature(counts).code(position_index(state, counts))

    def signature_file(self, counts: tuple[int, int, int, int]) -> _SignatureFile:
        return self._signature(counts)

    def close(self) -> None:
        for handle in self._files.values():
            handle.close()
        self._files.clear()

    def __enter__(self) -> "ClocklessTablebase":
        return self

    def __exit__(self, *_args: object) -> None:
        self.close()
