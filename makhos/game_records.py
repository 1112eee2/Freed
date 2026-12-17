"""Validate and save GUI games without loading an engine or tablebase."""

from __future__ import annotations

from datetime import datetime, timezone
import json
import os
from pathlib import Path
from uuid import uuid4

from .core import BLACK, RED, Rules, format_position, parse_position, terminal_status
from .game_analysis import GameRecordError, parse_game_record, replay_game
from .pdn import game_record_to_pdn


MAX_RECORD_BYTES = 4 * 1024 * 1024
MAX_RECORD_PLIES = 999  # GUI history API accepts at most 1,000 positions.


def export_game_pdn(payload: dict, *, event: str | None = None, site: str | None = None) -> str:
    """Export a ``thai-makhos-game-v1`` game record dictionary to Thai Makhos PDN/PGN text."""
    return game_record_to_pdn(payload, event=event, site=site)


def _replay_checked(payload: dict, rules: Rules):
    """Replay the record and check its position history; return the record, positions and rules status."""
    if not isinstance(payload, dict):
        raise GameRecordError("game record must be a JSON object")
    moves = payload.get("moves")
    if not isinstance(moves, list) or len(moves) > MAX_RECORD_PLIES:
        raise GameRecordError(f"moves must be an array of at most {MAX_RECORD_PLIES} plies")
    record = parse_game_record(payload)
    if record.final_position is None or record.final_reversible_plies is None:
        raise GameRecordError("final_position and reversible_plies are required")
    game = replay_game(record, rules=rules)
    positions = [record.start, *(ply.child for ply in game.plies)]
    history = payload.get("position_history")
    if not isinstance(history, list) or len(history) != len(positions):
        raise GameRecordError("position_history must contain the start and every completed ply")
    for text, state in zip(history, positions):
        if not isinstance(text, str) or parse_position(text).position_key != state.position_key:
            raise GameRecordError("position_history does not match the replayed moves")

    status = terminal_status(
        game.final, repetition_count=game.history[game.final.position_key], rules=rules,
    )
    winner = "black" if status.winner == BLACK else "red" if status.winner == RED else None
    return record, positions, status, winner


def autosave_game_record(payload: dict, directory: Path, *, rules: Rules, game_key: str) -> Path:
    """Keep the latest state of a game in progress in one file per game (replaced on every ply).

    Unlike save_game_record no result is needed: the stored result is the rules result, or null while
    the game is still running.  ``game_key`` names the file and must be 8-64 hex characters.
    """
    if not isinstance(game_key, str) or not 8 <= len(game_key) <= 64 or any(c not in "0123456789abcdef" for c in game_key):
        raise GameRecordError("autosave key must be 8-64 lowercase hex characters")
    record, positions, status, winner = _replay_checked(payload, rules)
    result = payload.get("result")
    user = isinstance(result, dict) and result.get("source") == "user" and result.get("winner") in ("black", "red", None)
    saved = {
        **payload,
        "game_id": record.game_id,
        "autosaved_at": datetime.now(timezone.utc).isoformat(),
        "in_progress": not status.terminal and not user,
        "position_history": [format_position(state) for state in positions],
        "result": ({"source": "user", "winner": result["winner"], "reason": "user_adjudication"} if user
                   else {"source": "rules", "winner": winner, "reason": status.reason} if status.terminal else None),
        "rules_result": {"terminal": status.terminal, "winner": winner, "reason": status.reason},
    }
    encoded = (json.dumps(saved, ensure_ascii=False, indent=2, allow_nan=False) + "\n").encode("utf-8")
    if len(encoded) > MAX_RECORD_BYTES:
        raise GameRecordError("game record is too large")
    directory.mkdir(parents=True, exist_ok=True)
    path = directory / f"autosave_{game_key}.json"
    partial = path.with_suffix(".json.part")
    try:
        partial.write_bytes(encoded)
        os.replace(partial, path)
    except OSError:
        partial.unlink(missing_ok=True)
        raise
    return path


def save_game_record(
    payload: dict,
    directory: Path,
    *,
    rules: Rules,
    write_pdn: bool = True,
) -> Path:
    """Replay first, then create a unique file; user results remain annotations."""
    record, positions, status, winner = _replay_checked(payload, rules)
    result = payload.get("result")
    if not isinstance(result, dict) or result.get("source") not in ("user", "rules"):
        raise GameRecordError("finish the game or select a user result before saving")
    if "winner" not in result or result["winner"] not in ("black", "red", None):
        raise GameRecordError("result.winner must be black, red, or null (draw)")
    if result["source"] == "rules" and (not status.terminal or result["winner"] != winner):
        raise GameRecordError("rules result does not match the replayed game")

    now = datetime.now(timezone.utc)
    saved = {
        **payload,
        "game_id": record.game_id,
        "saved_at": now.isoformat(),
        "position_history": [format_position(state) for state in positions],
        "result": {
            "source": result["source"],
            "winner": result["winner"],
            "reason": "user_adjudication" if result["source"] == "user" else status.reason,
        },
        # This is computed from the rules, never from the user's chosen label.
        "rules_result": {"terminal": status.terminal, "winner": winner, "reason": status.reason},
    }
    encoded = (json.dumps(saved, ensure_ascii=False, indent=2, allow_nan=False) + "\n").encode("utf-8")
    if len(encoded) > MAX_RECORD_BYTES:
        raise GameRecordError("game record is too large")
    directory.mkdir(parents=True, exist_ok=True)
    path = directory / f"game_{now:%Y%m%dT%H%M%S%fZ}_{uuid4().hex}.json"
    # Exclusive creation prevents overwriting any previous record. Remove a
    # partial file on write failure, so the GUI can offer a clean retry.
    with path.open("xb") as stream:
        try:
            stream.write(encoded)
            stream.flush()
            os.fsync(stream.fileno())
        except OSError:
            stream.close()
            path.unlink(missing_ok=True)
            raise

    if write_pdn:
        pgn_bytes = game_record_to_pdn(saved).encode("utf-8")
        pgn_path = path.with_suffix(".pgn")
        with pgn_path.open("xb") as pgn_stream:
            try:
                pgn_stream.write(pgn_bytes)
                pgn_stream.flush()
                os.fsync(pgn_stream.fileno())
            except OSError:
                pgn_stream.close()
                pgn_path.unlink(missing_ok=True)
                path.unlink(missing_ok=True)
                raise
    return path
