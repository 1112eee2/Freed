"""Standard PDN 3.0 / PGN codec and multi-game match utilities for Thai Makhos.

Supports lossless export/import of single games and multi-game matches
(including Freed GUI game records and Open-Source Gauntlet result directories),
with strict move legality validation through ``makhos.core``.

Color & result convention:
- Thai Makhos first mover is ``makhos.core.BLACK`` (squares 25..32 -> 1..4),
  recorded in the ``[Black]`` header tag and winning with ``1-0``.
- Second mover is ``makhos.core.RED`` (squares 1..8 -> 29..32),
  recorded in the ``[White]`` header tag and winning with ``0-1``.
- Full multi-capture chains (``15x24x31``) are always emitted on export so
  diamond-capture positions have zero ambiguity. Both full chains and
  unambiguous endpoint-only captures (``15x31``) are accepted on import.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from datetime import datetime, timezone
import json
from pathlib import Path
import re
from typing import Any, Mapping, Sequence

from .clockless import NO_PROGRESS_UNLIMITED, rules_terminal_status
from .core import (
    BLACK,
    BLACK_KING,
    BLACK_MAN,
    DEFAULT_RULES,
    EMPTY,
    RED,
    RED_KING,
    RED_MAN,
    Move,
    Rules,
    State,
    apply_move,
    format_position,
    initial_state,
    legal_moves,
    parse_position,
)
from .game_analysis import parse_game_record, replay_game

VALID_RESULTS = ("1-0", "0-1", "1/2-1/2", "*")

STANDARD_TAG_ORDER = (
    "Event",
    "Site",
    "Date",
    "Round",
    "Black",
    "White",
    "Result",
    "GameType",
    "RulesProfile",
    "TimeControl",
    "Termination",
    "Opening",
    "BlackEngine",
    "WhiteEngine",
    "SetUp",
    "FEN",
    "StartClock",
)

_TAG_LINE_RE = re.compile(r'^\s*\[\s*([A-Za-z0-9_]+)\s+"((?:\\.|[^"\\])*)"\s*\]\s*$')
_RESULT_SET = frozenset(VALID_RESULTS)
_MOVE_NUM_RE = re.compile(r"^\d+\.+$")
_MOVE_NUM_PREFIX_RE = re.compile(r"^\d+\.+(?=\d)")
_MOVE_TOKEN_RE = re.compile(r"^\d+(?:-\d+|(?:[xX]\d+)+)$")
_NAG_RE = re.compile(r"^\$\d+$")
_ANNOTATION_CP_RE = re.compile(r"(?:^|\s)(?:eval:|cp:)?([+-]?\d+)\s*cp\b|(?:^|\s)cp:([+-]?\d+)\b", re.IGNORECASE)
_ANNOTATION_DEPTH_RE = re.compile(r"(?:^|\s)d:?(\d+)\b", re.IGNORECASE)
_ANNOTATION_TIME_RE = re.compile(r"(?:^|\s)(?:t:)?(\d+(?:\.\d+)?)\s*ms\b", re.IGNORECASE)
_ANNOTATION_NODES_RE = re.compile(r"(?:^|\s)n:(\d+)\b", re.IGNORECASE)
_ANNOTATION_WDL_RE = re.compile(r"(?:^|\s)wdl:([A-Za-z0-9_-]+)\b", re.IGNORECASE)


class PdnError(ValueError):
    """Raised when PDN/PGN syntax, FEN setup, or move legality is invalid."""

    def __init__(
        self,
        message: str,
        *,
        game_index: int | None = None,
        line: int | None = None,
        ply: int | None = None,
    ) -> None:
        parts: list[str] = []
        if game_index is not None:
            parts.append(f"game {game_index}")
        if line is not None:
            parts.append(f"line {line}")
        if ply is not None:
            parts.append(f"ply {ply}")
        prefix = f"[{', '.join(parts)}] " if parts else ""
        super().__init__(f"{prefix}{message}")
        self.game_index = game_index
        self.line = line
        self.ply = ply


@dataclass(frozen=True, slots=True)
class PdnMove:
    """One validated move in a PDN/PGN game with optional annotation comment."""

    ply: int
    player: int
    move: Move
    notation: str
    comment: str = ""
    annotation: dict[str, Any] = field(default_factory=dict)


@dataclass(frozen=True, slots=True)
class PdnGame:
    """Validated Thai Makhos game parsed from or ready to export to PDN/PGN."""

    tags: dict[str, str]
    start: State
    moves: tuple[PdnMove, ...]
    final: State
    result: str = "*"
    rules_profile: str = "project"
    states: tuple[State, ...] = ()

    @property
    def event(self) -> str:
        return self.tags.get("Event", "Freed Thai Makhos Game")

    @property
    def black(self) -> str:
        return self.tags.get("Black", "Black")

    @property
    def white(self) -> str:
        return self.tags.get("White", "White")

    @property
    def black_engine(self) -> str:
        return self.tags.get("BlackEngine", "")

    @property
    def white_engine(self) -> str:
        return self.tags.get("WhiteEngine", "")

    @property
    def time_control(self) -> str:
        return self.tags.get("TimeControl", "-")

    @property
    def termination(self) -> str:
        return self.tags.get("Termination", "")

    @property
    def opening(self) -> str:
        return self.tags.get("Opening", "")

    def all_states(self) -> tuple[State, ...]:
        if self.states and len(self.states) == len(self.moves) + 1:
            return self.states
        rebuilt = [self.start]
        cur = self.start
        for item in self.moves:
            cur = apply_move(cur, item.move, validate=False)
            rebuilt.append(cur)
        return tuple(rebuilt)

    def to_viewer_payload(self) -> dict[str, Any]:
        """Serialize into a JSON-ready structure for the Freed Web GUI replay viewer."""
        seq = self.all_states()
        return {
            "tags": dict(self.tags),
            "result": self.result,
            "rules_profile": self.rules_profile,
            "start_position": format_position(self.start),
            "start_reversible_plies": self.start.reversible_plies,
            "final_position": format_position(self.final),
            "final_reversible_plies": self.final.reversible_plies,
            "plies": len(self.moves),
            "states": [
                {
                    "board": list(st.board),
                    "turn": "black" if st.turn == BLACK else "red",
                    "position": format_position(st),
                    "reversible_plies": st.reversible_plies,
                }
                for st in seq
            ],
            "moves": [
                {
                    "ply": item.ply,
                    "player": "black" if item.player == BLACK else "red",
                    "notation": item.notation,
                    "start": item.move.start,
                    "end": item.move.end,
                    "path": list(item.move.path),
                    "captures": list(item.move.captures),
                    "promotes": item.move.promotes,
                    "comment": item.comment,
                    "annotation": dict(item.annotation),
                }
                for item in self.moves
            ],
        }


def _escape_tag_value(value: str) -> str:
    cleaned = str(value).replace("\r", " ").replace("\n", " ")
    return cleaned.replace("\\", "\\\\").replace('"', '\\"')


def _unescape_tag_value(raw: str) -> str:
    out: list[str] = []
    i = 0
    while i < len(raw):
        ch = raw[i]
        if ch == "\\" and i + 1 < len(raw):
            out.append(raw[i + 1])
            i += 2
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def _normalize_rules_profile(raw: str | None) -> str:
    text = (raw or "project").strip().lower()
    if text in ("project", "invincible2", "external-no-repetition"):
        return text
    return "project"


def _rules_for_profile(profile: str) -> Rules:
    norm = _normalize_rules_profile(profile)
    if norm == "invincible2":
        return Rules(
            name="thai-makhos-invincible2-clockless",
            starting_player=BLACK,
            repetition_limit=3,
            no_progress_plies=NO_PROGRESS_UNLIMITED,
        )
    if norm == "external-no-repetition":
        return Rules(
            name="thai-makhos-external-no-repetition",
            starting_player=BLACK,
            repetition_limit=None,
            no_progress_plies=DEFAULT_RULES.no_progress_plies,
        )
    return DEFAULT_RULES


def parse_move_annotation(comment: str) -> dict[str, Any]:
    """Extract structured eval/depth/time/nodes/wdl metadata from a brace comment."""
    text = comment.strip()
    if not text:
        return {}
    info: dict[str, Any] = {}
    m_cp = _ANNOTATION_CP_RE.search(text)
    if m_cp:
        raw_cp = m_cp.group(1) if m_cp.group(1) is not None else m_cp.group(2)
        info["cp"] = int(raw_cp)
    m_depth = _ANNOTATION_DEPTH_RE.search(text)
    if m_depth:
        info["depth"] = int(m_depth.group(1))
    m_time = _ANNOTATION_TIME_RE.search(text)
    if m_time:
        val = float(m_time.group(1))
        info["time_ms"] = int(val) if val.is_integer() else round(val, 2)
    m_nodes = _ANNOTATION_NODES_RE.search(text)
    if m_nodes:
        info["nodes"] = int(m_nodes.group(1))
    m_wdl = _ANNOTATION_WDL_RE.search(text)
    if m_wdl:
        info["wdl"] = m_wdl.group(1)
    return info


def format_move_annotation(
    *,
    cp: int | None = None,
    depth: int | None = None,
    time_ms: int | float | None = None,
    nodes: int | None = None,
    wdl: str | None = None,
) -> str:
    """Format compact PDN/PGN move comment text (without enclosing braces)."""
    parts: list[str] = []
    if cp is not None:
        parts.append(f"cp:{cp:+d}")
    if depth is not None:
        parts.append(f"d:{int(depth)}")
    if nodes is not None:
        parts.append(f"n:{int(nodes)}")
    if time_ms is not None:
        t_val = float(time_ms)
        if t_val.is_integer():
            parts.append(f"t:{int(t_val)}ms")
        else:
            parts.append(f"t:{t_val:.1f}ms")
    if wdl and str(wdl).upper() != "UNKNOWN":
        parts.append(f"wdl:{wdl}")
    return " ".join(parts)


def parse_pdn_fen(fen: str, *, reversible_plies: int = 0) -> State:
    """Parse Freed position strings ('B:BM25,26:RM1,2') or standard PDN FENs ('B:W1-8:B25-32')."""
    text = fen.strip().strip('"')
    if not text:
        raise PdnError("FEN tag is empty")

    # 1. Native Freed format_position string ('B:BM...:BK...:RM...:RK...').
    if any(tok in text.upper() for tok in (":BM", ":BK", ":RM", ":RK")):
        try:
            return parse_position(text, reversible_plies=reversible_plies)
        except ValueError as exc:
            raise PdnError(f"invalid Freed FEN {fen!r}: {exc}") from exc

    # 2. Standard PDN 3.0 FEN: '<B|W|R>:W<squares>:B<squares>[:<clock>]'
    # Convention: B = Freed BLACK (first mover, 25..32), W = Freed RED (second mover, 1..8).
    parts = text.split(":")
    if len(parts) < 3:
        raise PdnError(f"invalid PDN FEN {fen!r}")

    turn_tok = parts[0].strip().upper()
    if turn_tok == "B":
        turn = BLACK
    elif turn_tok in ("W", "R"):
        turn = RED
    else:
        raise PdnError(f"invalid side to move in FEN {fen!r}: {turn_tok!r}")

    board = [EMPTY] * 32
    clock = reversible_plies

    def _add_side(section: str, man_piece: int, king_piece: int) -> None:
        body = section.strip()
        if not body:
            return
        for item in body.split(","):
            tok = item.strip()
            if not tok:
                continue
            king = False
            if tok[0] in ("K", "k"):
                king = True
                tok = tok[1:]
            piece = king_piece if king else man_piece
            if "-" in tok:
                lo_s, hi_s = tok.split("-", 1)
                lo, hi = int(lo_s), int(hi_s)
                if not (1 <= lo <= 32 and 1 <= hi <= 32):
                    raise PdnError(f"square range out of 1..32 in FEN: {item!r}")
                step = 1 if lo <= hi else -1
                for sq_num in range(lo, hi + step, step):
                    if board[sq_num - 1] != EMPTY:
                        raise PdnError(f"duplicate piece on square {sq_num} in FEN")
                    board[sq_num - 1] = piece
            else:
                sq_num = int(tok)
                if not 1 <= sq_num <= 32:
                    raise PdnError(f"square out of 1..32 in FEN: {item!r}")
                if board[sq_num - 1] != EMPTY:
                    raise PdnError(f"duplicate piece on square {sq_num} in FEN")
                board[sq_num - 1] = piece

    for sec in parts[1:]:
        sec = sec.strip()
        if not sec:
            continue
        head = sec[0].upper()
        rest = sec[1:]
        if head == "B":
            _add_side(rest, BLACK_MAN, BLACK_KING)
        elif head in ("W", "R"):
            _add_side(rest, RED_MAN, RED_KING)
        elif head in ("H", "C") and rest.isdigit():
            clock = int(rest)
        elif sec.isdigit():
            clock = int(sec)
        else:
            raise PdnError(f"unsupported FEN section {sec!r} in {fen!r}")

    return State(tuple(board), turn, reversible_plies=clock)


def _resolve_pdn_move(
    state: State,
    token: str,
    *,
    game_index: int,
    line: int,
    ply: int,
) -> Move:
    """Resolve a PDN move token ('25-22', '15x24x31', or unambiguous '15x31') via makhos.core."""
    cleaned = token.strip().replace("X", "x")
    legal = legal_moves(state)
    if not legal:
        raise PdnError(
            f"move '{cleaned}' played in a terminal position with no legal moves",
            game_index=game_index,
            line=line,
            ply=ply,
        )
    for mv in legal:
        if mv.notation == cleaned:
            return mv

    # Accept unambiguous short capture notation (e.g. '15x31' for '15x24x31').
    if "x" in cleaned:
        parts = cleaned.split("x")
        if all(p.isdigit() for p in parts) and len(parts) >= 2:
            squares = tuple(int(p) - 1 for p in parts)
            for mv in legal:
                if mv.is_capture and mv.path == squares:
                    return mv
            if len(squares) == 2:
                matches = [
                    mv
                    for mv in legal
                    if mv.is_capture and mv.start == squares[0] and mv.end == squares[1]
                ]
                if len(matches) == 1:
                    return matches[0]
                if len(matches) > 1:
                    raise PdnError(
                        f"ambiguous capture '{cleaned}' (matches {[m.notation for m in matches]}; "
                        f"specify full capture chain)",
                        game_index=game_index,
                        line=line,
                        ply=ply,
                    )

    raise PdnError(
        f"illegal move '{cleaned}' in {format_position(state)} "
        f"(legal: {', '.join(m.notation for m in legal)})",
        game_index=game_index,
        line=line,
        ply=ply,
    )


def _tokenize_movetext(
    movetext: str,
    *,
    start_line: int,
    game_index: int,
) -> list[tuple[str, str, int]]:
    """Tokenize PDN/PGN movetext into (kind, text, line_no) tuples.

    Kinds: 'move', 'comment', 'result', 'number', 'nag'.
    Nested parenthesized variations '(...)' and ';' line comments are skipped.
    """
    tokens: list[tuple[str, str, int]] = []
    i = 0
    n = len(movetext)
    line_no = start_line

    while i < n:
        ch = movetext[i]
        if ch in " \t\r":
            i += 1
            continue
        if ch == "\n":
            line_no += 1
            i += 1
            continue
        if ch == ";":
            while i < n and movetext[i] != "\n":
                i += 1
            continue
        if ch == "{":
            comment_line = line_no
            i += 1
            buf: list[str] = []
            closed = False
            while i < n:
                c = movetext[i]
                if c == "}":
                    closed = True
                    i += 1
                    break
                if c == "\n":
                    line_no += 1
                buf.append(c)
                i += 1
            if not closed:
                raise PdnError(
                    "unterminated '{' comment in movetext",
                    game_index=game_index,
                    line=comment_line,
                )
            tokens.append(("comment", "".join(buf).strip(), comment_line))
            continue
        if ch == "(":
            var_line = line_no
            depth = 1
            i += 1
            while i < n and depth > 0:
                c = movetext[i]
                if c == "\n":
                    line_no += 1
                elif c == "{":
                    i += 1
                    while i < n and movetext[i] != "}":
                        if movetext[i] == "\n":
                            line_no += 1
                        i += 1
                elif c == "(":
                    depth += 1
                elif c == ")":
                    depth -= 1
                i += 1
            if depth != 0:
                raise PdnError(
                    "unterminated '(' variation in movetext",
                    game_index=game_index,
                    line=var_line,
                )
            continue

        tok_line = line_no
        start_i = i
        while i < n and movetext[i] not in " \t\r\n{}();":
            i += 1
        raw = movetext[start_i:i]
        if not raw:
            continue
        if raw in _RESULT_SET:
            tokens.append(("result", raw, tok_line))
            continue
        if _MOVE_NUM_RE.match(raw):
            tokens.append(("number", raw, tok_line))
            continue
        if _NAG_RE.match(raw):
            tokens.append(("nag", raw, tok_line))
            continue

        # Handle glued move numbers like '1.25-22' or '1...6-10'.
        stripped = _MOVE_NUM_PREFIX_RE.sub("", raw)
        # Strip trailing symbolic annotation glyphs (!, ?, !!, ??, !?, ?!).
        stripped = stripped.rstrip("!?")
        if not stripped:
            continue
        if stripped in _RESULT_SET:
            tokens.append(("result", stripped, tok_line))
        elif _MOVE_TOKEN_RE.match(stripped):
            tokens.append(("move", stripped, tok_line))
        else:
            raise PdnError(
                f"unrecognized movetext token {raw!r}",
                game_index=game_index,
                line=tok_line,
            )

    return tokens


def _split_raw_games(text: str) -> list[tuple[dict[str, str], str, int]]:
    """Split a single or multi-game PDN/PGN text into (tags, movetext, movetext_start_line)."""
    cleaned = text.lstrip("\ufeff")
    lines = cleaned.splitlines()
    games: list[tuple[dict[str, str], str, int]] = []

    cur_tags: dict[str, str] = {}
    cur_move_lines: list[str] = []
    cur_move_start_line: int | None = None
    in_movetext = False
    brace_depth = 0

    def _flush() -> None:
        nonlocal cur_tags, cur_move_lines, cur_move_start_line, in_movetext
        if cur_tags or any(line.strip() for line in cur_move_lines):
            games.append((
                cur_tags,
                "\n".join(cur_move_lines),
                cur_move_start_line or 1,
            ))
        cur_tags = {}
        cur_move_lines = []
        cur_move_start_line = None
        in_movetext = False

    for line_idx, line in enumerate(lines, start=1):
        stripped = line.strip()
        if brace_depth == 0 and stripped.startswith("[") and stripped.endswith("]"):
            m = _TAG_LINE_RE.match(line)
            if m is None:
                raise PdnError(
                    f"malformed header tag: {stripped!r}",
                    game_index=len(games) + 1,
                    line=line_idx,
                )
            if in_movetext:
                _flush()
            tag_name = m.group(1)
            tag_val = _unescape_tag_value(m.group(2))
            cur_tags[tag_name] = tag_val
            continue

        if not stripped:
            if in_movetext:
                cur_move_lines.append("")
            continue

        # Entering or continuing movetext.
        if not in_movetext:
            in_movetext = True
            cur_move_start_line = line_idx
        cur_move_lines.append(line)

        # Track brace comments so a '[' inside a comment never splits a game.
        for ch in line:
            if ch == "{":
                brace_depth += 1
            elif ch == "}" and brace_depth > 0:
                brace_depth -= 1

    _flush()
    return games


def parse_pdn_games(text: str) -> list[PdnGame]:
    """Parse and strictly validate one or more Thai Makhos games from PDN/PGN text."""
    if not isinstance(text, str) or not text.strip():
        raise PdnError("PDN/PGN input is empty")

    raw_games = _split_raw_games(text)
    if not raw_games:
        raise PdnError("no games found in PDN/PGN input")

    parsed: list[PdnGame] = []
    for game_idx, (tags, movetext, move_start_line) in enumerate(raw_games, start=1):
        rules_profile = _normalize_rules_profile(tags.get("RulesProfile"))
        start_clock = 0
        if "StartClock" in tags:
            try:
                start_clock = max(0, int(tags["StartClock"]))
            except ValueError as exc:
                raise PdnError(
                    f"invalid StartClock tag {tags['StartClock']!r}",
                    game_index=game_idx,
                ) from exc

        if "FEN" in tags and tags["FEN"].strip():
            try:
                start_state = parse_pdn_fen(tags["FEN"], reversible_plies=start_clock)
            except PdnError as exc:
                raise PdnError(str(exc), game_index=game_idx) from exc
        else:
            start_state = initial_state(BLACK)
            if start_clock > 0:
                start_state = State(start_state.board, start_state.turn, reversible_plies=start_clock)

        tokens = _tokenize_movetext(
            movetext,
            start_line=move_start_line,
            game_index=game_idx,
        )

        cur_state = start_state
        states: list[State] = [start_state]
        moves: list[PdnMove] = []
        movetext_result: str | None = None

        for kind, tok_text, line_no in tokens:
            if kind == "move":
                ply = len(moves) + 1
                mv = _resolve_pdn_move(
                    cur_state,
                    tok_text,
                    game_index=game_idx,
                    line=line_no,
                    ply=ply,
                )
                moves.append(PdnMove(
                    ply=ply,
                    player=cur_state.turn,
                    move=mv,
                    notation=mv.notation,
                ))
                cur_state = apply_move(cur_state, mv, validate=False)
                states.append(cur_state)
            elif kind == "comment":
                if moves:
                    prev = moves[-1]
                    merged_comment = (
                        f"{prev.comment}; {tok_text}" if prev.comment else tok_text
                    )
                    moves[-1] = PdnMove(
                        ply=prev.ply,
                        player=prev.player,
                        move=prev.move,
                        notation=prev.notation,
                        comment=merged_comment,
                        annotation=parse_move_annotation(merged_comment),
                    )
            elif kind == "result":
                movetext_result = tok_text

        tag_result = tags.get("Result", "").strip()
        if tag_result and tag_result not in _RESULT_SET:
            raise PdnError(
                f"invalid Result tag {tag_result!r} (expected one of {', '.join(VALID_RESULTS)})",
                game_index=game_idx,
            )
        if tag_result and movetext_result and tag_result != movetext_result:
            raise PdnError(
                f"Result tag {tag_result!r} disagrees with movetext result {movetext_result!r}",
                game_index=game_idx,
            )
        result = movetext_result or tag_result or "*"

        norm_tags = dict(tags)
        norm_tags.setdefault("GameType", "Thai Makhos")
        norm_tags.setdefault("RulesProfile", rules_profile)
        norm_tags["Result"] = result

        parsed.append(PdnGame(
            tags=norm_tags,
            start=start_state,
            moves=tuple(moves),
            final=cur_state,
            result=result,
            rules_profile=rules_profile,
            states=tuple(states),
        ))

    return parsed


def parse_pdn_game(text: str) -> PdnGame:
    """Parse a single PDN/PGN game (raises PdnError if zero or multiple games)."""
    games = parse_pdn_games(text)
    if len(games) != 1:
        raise PdnError(f"expected exactly 1 game, found {len(games)}")
    return games[0]


def format_pdn_game(
    game: PdnGame,
    *,
    line_width: int = 80,
    include_comments: bool = True,
) -> str:
    """Format a validated PdnGame into standard Thai Makhos PDN 3.0 / PGN text."""
    tags = dict(game.tags)
    tags.setdefault("Event", "Freed Thai Makhos Game")
    tags.setdefault("Site", "Freed Engine")
    tags.setdefault("Date", datetime.now(timezone.utc).strftime("%Y.%m.%d"))
    tags.setdefault("Round", "1")
    tags.setdefault("Black", "Black")
    tags.setdefault("White", "White")
    tags["Result"] = game.result if game.result in _RESULT_SET else "*"
    tags.setdefault("GameType", "Thai Makhos")
    tags.setdefault("RulesProfile", game.rules_profile)
    tags.setdefault("TimeControl", "-")

    default_start = initial_state(BLACK)
    is_custom_start = (
        game.start.board != default_start.board
        or game.start.turn != default_start.turn
        or game.start.reversible_plies != 0
    )
    if is_custom_start:
        tags["SetUp"] = "1"
        tags["FEN"] = format_position(game.start)
        if game.start.reversible_plies > 0:
            tags["StartClock"] = str(game.start.reversible_plies)
    else:
        tags.pop("SetUp", None)
        tags.pop("FEN", None)
        tags.pop("StartClock", None)

    ordered_keys = [k for k in STANDARD_TAG_ORDER if k in tags and tags[k] != ""]
    extra_keys = sorted(k for k in tags if k not in STANDARD_TAG_ORDER and tags[k] != "")

    header_lines = [f'[{k} "{_escape_tag_value(tags[k])}"]' for k in (*ordered_keys, *extra_keys)]

    # Build move tokens while preserving exact full capture chains & optional comments.
    movetext_tokens: list[str] = []
    move_number = 1
    first_ply = True
    for item in game.moves:
        if item.player == BLACK:
            movetext_tokens.append(f"{move_number}.")
            movetext_tokens.append(item.notation)
            first_ply = False
        else:
            if first_ply:
                movetext_tokens.append(f"{move_number}...")
                first_ply = False
            movetext_tokens.append(item.notation)
            move_number += 1
        if include_comments and item.comment:
            safe_comment = item.comment.replace("{", "(").replace("}", ")").strip()
            if safe_comment:
                movetext_tokens.append(f"{{{safe_comment}}}")
    movetext_tokens.append(tags["Result"])

    wrapped_lines: list[str] = []
    current_line = ""
    for tok in movetext_tokens:
        if not current_line:
            current_line = tok
        elif len(current_line) + 1 + len(tok) <= line_width:
            current_line += " " + tok
        else:
            wrapped_lines.append(current_line)
            current_line = tok
    if current_line:
        wrapped_lines.append(current_line)

    return "\n".join(header_lines) + "\n\n" + "\n".join(wrapped_lines) + "\n"


def format_pdn_match(
    games: Sequence[PdnGame],
    *,
    line_width: int = 80,
    include_comments: bool = True,
) -> str:
    """Format a sequence of games into a single multi-game .pgn/.pdn document."""
    return "\n".join(
        format_pdn_game(g, line_width=line_width, include_comments=include_comments)
        for g in games
    )


def summarize_pdn_match(games: Sequence[PdnGame]) -> dict[str, Any]:
    """Compute aggregate match scoreboard & metadata across one or more PdnGame objects."""
    result_counts = {"1-0": 0, "0-1": 0, "1/2-1/2": 0, "*": 0}
    players: dict[str, dict[str, Any]] = {}
    events: list[str] = []
    rules_profiles: list[str] = []
    time_controls: list[str] = []
    terminations: dict[str, int] = {}
    total_plies = 0

    def _ensure_player(name: str, engine: str) -> dict[str, Any]:
        entry = players.setdefault(
            name,
            {
                "name": name,
                "engine": engine,
                "games": 0,
                "wins": 0,
                "draws": 0,
                "losses": 0,
                "points": 0.0,
                "score_pct": 0.0,
            },
        )
        if engine and not entry["engine"]:
            entry["engine"] = engine
        return entry

    for game in games:
        res = game.result if game.result in result_counts else "*"
        result_counts[res] += 1
        total_plies += len(game.moves)
        if game.event and game.event not in events:
            events.append(game.event)
        if game.rules_profile and game.rules_profile not in rules_profiles:
            rules_profiles.append(game.rules_profile)
        if game.time_control and game.time_control not in time_controls:
            time_controls.append(game.time_control)
        if game.termination:
            terminations[game.termination] = terminations.get(game.termination, 0) + 1

        black_p = _ensure_player(game.black, game.black_engine)
        white_p = _ensure_player(game.white, game.white_engine)
        if res == "1-0":
            black_p["games"] += 1
            white_p["games"] += 1
            black_p["wins"] += 1
            white_p["losses"] += 1
            black_p["points"] += 1.0
        elif res == "0-1":
            black_p["games"] += 1
            white_p["games"] += 1
            white_p["wins"] += 1
            black_p["losses"] += 1
            white_p["points"] += 1.0
        elif res == "1/2-1/2":
            black_p["games"] += 1
            white_p["games"] += 1
            black_p["draws"] += 1
            white_p["draws"] += 1
            black_p["points"] += 0.5
            white_p["points"] += 0.5

    for p in players.values():
        p["score_pct"] = round(100.0 * p["points"] / p["games"], 2) if p["games"] else 0.0

    ranked_players = sorted(
        players.values(),
        key=lambda p: (-p["points"], -p["wins"], p["name"]),
    )

    head_to_head: dict[str, Any] | None = None
    if len(ranked_players) == 2:
        a, b = ranked_players[0], ranked_players[1]
        head_to_head = {
            "player_a": a["name"],
            "player_b": b["name"],
            "a_engine": a["engine"],
            "b_engine": b["engine"],
            "a_wins": a["wins"],
            "draws": a["draws"],
            "b_wins": b["wins"],
            "a_points": a["points"],
            "b_points": b["points"],
            "a_score_pct": a["score_pct"],
        }

    return {
        "total_games": len(games),
        "events": events,
        "rules_profiles": rules_profiles,
        "time_controls": time_controls,
        "results": result_counts,
        "terminations": terminations,
        "avg_plies": round(total_plies / len(games), 1) if games else 0.0,
        "players": ranked_players,
        "head_to_head": head_to_head,
    }


def _engine_label_from_record(engine_meta: Mapping[str, Any], move_metas: Sequence[Mapping[str, Any]]) -> str:
    release_id = None
    backend = None
    nnue_sha = None
    for m in move_metas:
        if m.get("release_id"):
            release_id = m["release_id"]
        if m.get("search_backend"):
            backend = m["search_backend"]
        if m.get("nnue_model_sha256"):
            nnue_sha = str(m["nnue_model_sha256"])[:8].lower()
    base = f"Freed {release_id}" if release_id else "Freed"
    details: list[str] = []
    if engine_meta.get("threads") is not None:
        details.append(f"{engine_meta['threads']}T")
    if engine_meta.get("hash_mb") is not None:
        details.append(f"{engine_meta['hash_mb']}MB")
    if engine_meta.get("mode"):
        details.append(str(engine_meta["mode"]))
    if backend:
        details.append(str(backend))
    if nnue_sha:
        details.append(f"nnue:{nnue_sha}")
    return f"{base} ({', '.join(details)})" if details else base


def game_record_to_pdn_game(
    payload: Mapping[str, Any],
    *,
    event: str | None = None,
    site: str | None = None,
    round_label: str = "1",
) -> PdnGame:
    """Convert a ``thai-makhos-game-v1`` JSON dict into a validated PdnGame."""
    record = parse_game_record(dict(payload))
    engine_meta = dict(record.engine) if isinstance(record.engine, Mapping) else {}
    rules_profile = _normalize_rules_profile(str(engine_meta.get("rules_profile") or "project"))
    rules = _rules_for_profile(rules_profile)
    replayed = replay_game(record, rules=rules)

    # Determine player names & engine tags cleanly from game_mode / actors.
    game_mode = str(engine_meta.get("game_mode") or "").lower()
    human_side = str(engine_meta.get("human_side") or "black").lower()
    black_engine_metas = [p.engine for p in replayed.plies if p.player == BLACK and p.engine]
    red_engine_metas = [p.engine for p in replayed.plies if p.player == RED and p.engine]
    black_actors = {p.actor for p in replayed.plies if p.player == BLACK}
    red_actors = {p.actor for p in replayed.plies if p.player == RED}

    if game_mode == "bot" or (black_engine_metas and red_engine_metas):
        black_name = "Freed"
        white_name = "Freed"
        black_eng = _engine_label_from_record(engine_meta, black_engine_metas)
        white_eng = _engine_label_from_record(engine_meta, red_engine_metas)
    elif game_mode == "edit":
        black_name = "Human (Red/First)"
        white_name = "Human (Black/Second)"
        black_eng = ""
        white_eng = ""
    elif game_mode == "human":
        eng_label = _engine_label_from_record(engine_meta, black_engine_metas or red_engine_metas)
        if human_side == "black":
            black_name, white_name = "Human", "Freed"
            black_eng, white_eng = "", eng_label
        else:
            black_name, white_name = "Freed", "Human"
            black_eng, white_eng = eng_label, ""
    else:
        black_is_eng = "engine" in black_actors or bool(black_engine_metas)
        red_is_eng = "engine" in red_actors or bool(red_engine_metas)
        black_name = "Freed" if black_is_eng else "Human"
        white_name = "Freed" if red_is_eng else "Human"
        black_eng = _engine_label_from_record(engine_meta, black_engine_metas) if black_is_eng else ""
        white_eng = _engine_label_from_record(engine_meta, red_engine_metas) if red_is_eng else ""

    # Result & termination.
    result_obj = payload.get("result") if isinstance(payload.get("result"), Mapping) else None
    result_str = "*"
    termination = "unterminated"
    if result_obj is not None and "winner" in result_obj:
        winner_val = result_obj.get("winner")
        if winner_val == "black":
            result_str = "1-0"
        elif winner_val == "red":
            result_str = "0-1"
        elif winner_val is None:
            result_str = "1/2-1/2"
        termination = str(result_obj.get("reason") or result_obj.get("source") or "completed")
    else:
        status = rules_terminal_status(
            replayed.final,
            repetition_count=replayed.history[replayed.final.position_key],
            rules=rules,
        )
        if status.terminal:
            if status.winner == BLACK:
                result_str = "1-0"
            elif status.winner == RED:
                result_str = "0-1"
            else:
                result_str = "1/2-1/2"
            termination = status.reason or "completed"

    # Date & time control.
    saved_at = str(payload.get("saved_at") or "")
    date_str = (
        saved_at[:10].replace("-", ".")
        if len(saved_at) >= 10 and saved_at[4] == "-" and saved_at[7] == "-"
        else datetime.now(timezone.utc).strftime("%Y.%m.%d")
    )
    think_sec = engine_meta.get("think_time_seconds")
    time_control = f"{think_sec}s/move" if think_sec is not None else "-"

    pdn_moves: list[PdnMove] = []
    states: list[State] = [record.start]
    for ply in replayed.plies:
        comment = ""
        if ply.engine:
            comment = format_move_annotation(
                cp=ply.engine.get("score"),
                depth=ply.engine.get("depth"),
                time_ms=ply.engine.get("elapsed_ms"),
                nodes=ply.engine.get("nodes"),
                wdl=ply.engine.get("wdl"),
            )
        pdn_moves.append(PdnMove(
            ply=ply.ply,
            player=ply.player,
            move=ply.move,
            notation=ply.move.notation,
            comment=comment,
            annotation=parse_move_annotation(comment),
        ))
        states.append(ply.child)

    tags: dict[str, str] = {
        "Event": event or "Freed Web GUI Game",
        "Site": site or "Freed Local Server",
        "Date": date_str,
        "Round": round_label,
        "Black": black_name,
        "White": white_name,
        "Result": result_str,
        "GameType": "Thai Makhos",
        "RulesProfile": rules_profile,
        "TimeControl": time_control,
        "Termination": termination,
    }
    if black_eng:
        tags["BlackEngine"] = black_eng
    if white_eng:
        tags["WhiteEngine"] = white_eng
    if len(pdn_moves) >= 2 and record.start == initial_state(BLACK):
        tags["Opening"] = f"{pdn_moves[0].notation} {pdn_moves[1].notation}"

    return PdnGame(
        tags=tags,
        start=record.start,
        moves=tuple(pdn_moves),
        final=replayed.final,
        result=result_str,
        rules_profile=rules_profile,
        states=tuple(states),
    )


def game_record_to_pdn(
    payload: Mapping[str, Any],
    *,
    event: str | None = None,
    site: str | None = None,
    round_label: str = "1",
    include_comments: bool = True,
) -> str:
    """Export a ``thai-makhos-game-v1`` JSON dict directly to PDN/PGN text."""
    game = game_record_to_pdn_game(
        payload,
        event=event,
        site=site,
        round_label=round_label,
    )
    return format_pdn_game(game, include_comments=include_comments)


def pdn_game_to_record(game: PdnGame) -> dict[str, Any]:
    """Convert a validated PdnGame into a ``thai-makhos-game-v1`` JSON dict."""
    states = game.all_states()
    rules = _rules_for_profile(game.rules_profile)
    seen: dict[Any, int] = {}
    for st in states:
        seen[st.position_key] = seen.get(st.position_key, 0) + 1
    status = rules_terminal_status(
        game.final,
        repetition_count=seen[game.final.position_key],
        rules=rules,
    )
    rules_winner = "black" if status.winner == BLACK else "red" if status.winner == RED else None

    result_obj: dict[str, Any] | None = None
    if game.result in ("1-0", "0-1", "1/2-1/2"):
        res_winner = "black" if game.result == "1-0" else "red" if game.result == "0-1" else None
        source = "rules" if (status.terminal and res_winner == rules_winner) else "user"
        reason = status.reason if source == "rules" else (game.termination or "user_adjudication")
        result_obj = {"source": source, "winner": res_winner, "reason": reason}

    moves_payload: list[dict[str, Any]] = []
    for item in game.moves:
        has_eng = bool(item.annotation) or (
            (item.player == BLACK and bool(game.black_engine))
            or (item.player == RED and bool(game.white_engine))
        )
        entry: dict[str, Any] = {
            "ply": item.ply,
            "player": "black" if item.player == BLACK else "red",
            "notation": item.notation,
            "actor": "engine" if has_eng else "human",
        }
        if item.annotation:
            eng: dict[str, Any] = {}
            if "cp" in item.annotation:
                eng["score"] = item.annotation["cp"]
            if "depth" in item.annotation:
                eng["depth"] = item.annotation["depth"]
            if "time_ms" in item.annotation:
                eng["elapsed_ms"] = item.annotation["time_ms"]
            if "nodes" in item.annotation:
                eng["nodes"] = item.annotation["nodes"]
            if "wdl" in item.annotation:
                eng["wdl"] = item.annotation["wdl"]
            if eng:
                entry["engine"] = eng
        moves_payload.append(entry)

    return {
        "format": "thai-makhos-game-v1",
        "start_position": format_position(game.start),
        "start_reversible_plies": game.start.reversible_plies,
        "final_position": format_position(game.final),
        "reversible_plies": game.final.reversible_plies,
        "position_history": [format_position(st) for st in states],
        "result": result_obj,
        "rules_result": {
            "terminal": status.terminal,
            "winner": rules_winner,
            "reason": status.reason,
        },
        "moves": moves_payload,
        "engine": {
            "rules_profile": game.rules_profile,
            "pdn_tags": dict(game.tags),
        },
    }


def _describe_gauntlet_engine(meta: Mapping[str, Any]) -> str:
    name = str(meta.get("name") or "Engine")
    parts: list[str] = []
    if meta.get("commit_sha"):
        parts.append(str(meta["commit_sha"])[:8])
    if meta.get("threads") is not None:
        parts.append(f"{meta['threads']}T")
    if meta.get("hash_mb") is not None:
        parts.append(f"{meta['hash_mb']}MB")
    cfg = meta.get("strength_config")
    if isinstance(cfg, str) and cfg:
        parts.append(cfg)
    elif isinstance(cfg, Mapping):
        for key in ("eval", "hash_mb", "tt_mb", "protocol", "device"):
            if key in cfg and cfg[key] is not None:
                parts.append(f"{key}={cfg[key]}")
    if meta.get("device") and "device=" not in " ".join(parts):
        parts.append(str(meta["device"]))
    return f"{name} ({', '.join(parts)})" if parts else name


def gauntlet_dir_to_pdn_games(run_dir: str | Path) -> list[PdnGame]:
    """Convert a Gauntlet result directory (summary.json + games/*.json) into validated PdnGames."""
    root = Path(run_dir)
    summary_path = root / "summary.json"
    games_dir = root / "games"
    if not summary_path.is_file():
        raise PdnError(f"gauntlet summary.json not found: {summary_path}")
    if not games_dir.is_dir():
        raise PdnError(f"gauntlet games/ directory not found: {games_dir}")

    summary = json.loads(summary_path.read_text(encoding="utf-8"))
    cfg = summary.get("config") or {}
    freed_meta = summary.get("freed") or {}
    opp_meta = summary.get("opponent") or {}

    freed_name = str(freed_meta.get("name") or "Freed")
    opp_name = str(opp_meta.get("name") or "Opponent")
    freed_eng = _describe_gauntlet_engine(freed_meta)
    opp_eng = _describe_gauntlet_engine(opp_meta)

    rules_profile = _normalize_rules_profile(cfg.get("rules_profile"))
    f_ms = cfg.get("freed_movetime_ms")
    o_ms = cfg.get("opponent_movetime_ms")
    if f_ms is not None and o_ms is not None and f_ms != o_ms:
        time_control = f"{f_ms}ms/{o_ms}ms per move"
    elif f_ms is not None:
        time_control = f"{f_ms}ms/move"
    else:
        time_control = "-"

    started = str(summary.get("started_utc") or "")
    date_str = (
        started[:10].replace("-", ".")
        if len(started) >= 10 and started[4] == "-" and started[7] == "-"
        else datetime.now(timezone.utc).strftime("%Y.%m.%d")
    )
    event_name = f"Freed Open-Source Gauntlet: {freed_name} vs {opp_name}"

    game_files = sorted(games_dir.glob("*.json"))
    if not game_files:
        raise PdnError(f"no game JSON files found in {games_dir}")

    pdn_games: list[PdnGame] = []
    for file_idx, game_path in enumerate(game_files, start=1):
        data = json.loads(game_path.read_text(encoding="utf-8"))
        freed_is_black = str(data.get("freed_color", "BLACK")).upper() == "BLACK"
        black_name = freed_name if freed_is_black else opp_name
        white_name = opp_name if freed_is_black else freed_name
        black_eng = freed_eng if freed_is_black else opp_eng
        white_eng = opp_eng if freed_is_black else freed_eng

        winner = data.get("winner")
        if winner == "freed":
            result_str = "1-0" if freed_is_black else "0-1"
        elif winner == "opponent":
            result_str = "0-1" if freed_is_black else "1-0"
        elif winner == "draw":
            result_str = "1/2-1/2"
        else:
            result_str = "*"

        pair_idx = data.get("pair_index", file_idx)
        game_in_pair = data.get("game_in_pair", 1)
        opening_list = data.get("opening") or []
        opening_str = " ".join(str(m) for m in opening_list)
        termination = str(data.get("end_reason") or "completed")

        move_log_by_ply: dict[int, Mapping[str, Any]] = {}
        for entry in data.get("move_log") or []:
            if isinstance(entry, Mapping) and "ply" in entry:
                move_log_by_ply[int(entry["ply"])] = entry

        start_state = initial_state(BLACK)
        cur = start_state
        states: list[State] = [start_state]
        pdn_moves: list[PdnMove] = []
        raw_moves = data.get("moves") or []
        for ply, raw_tok in enumerate(raw_moves, start=1):
            mv = _resolve_pdn_move(
                cur,
                str(raw_tok),
                game_index=file_idx,
                line=1,
                ply=ply,
            )
            log_entry = move_log_by_ply.get(ply)
            comment = ""
            if log_entry is not None:
                comment = format_move_annotation(
                    cp=log_entry.get("score"),
                    depth=log_entry.get("depth"),
                    time_ms=log_entry.get("ms"),
                    nodes=log_entry.get("nodes"),
                )
            elif ply <= len(opening_list):
                comment = "opening"
            pdn_moves.append(PdnMove(
                ply=ply,
                player=cur.turn,
                move=mv,
                notation=mv.notation,
                comment=comment,
                annotation=parse_move_annotation(comment),
            ))
            cur = apply_move(cur, mv, validate=False)
            states.append(cur)

        tags: dict[str, str] = {
            "Event": event_name,
            "Site": "Freed Gauntlet",
            "Date": date_str,
            "Round": f"{pair_idx}.{game_in_pair}",
            "Black": black_name,
            "White": white_name,
            "Result": result_str,
            "GameType": "Thai Makhos",
            "RulesProfile": rules_profile,
            "TimeControl": time_control,
            "Termination": termination,
            "BlackEngine": black_eng,
            "WhiteEngine": white_eng,
        }
        if opening_str:
            tags["Opening"] = opening_str

        pdn_games.append(PdnGame(
            tags=tags,
            start=start_state,
            moves=tuple(pdn_moves),
            final=cur,
            result=result_str,
            rules_profile=rules_profile,
            states=tuple(states),
        ))

    return pdn_games


def gauntlet_dir_to_pdn(
    run_dir: str | Path,
    *,
    output_path: str | Path | None = None,
    include_comments: bool = True,
) -> str:
    """Convert a Gauntlet result directory to a showcase multi-game .pgn string (and optional file)."""
    games = gauntlet_dir_to_pdn_games(run_dir)
    text = format_pdn_match(games, include_comments=include_comments)
    if output_path is not None:
        out = Path(output_path)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(text, encoding="utf-8")
    return text
