"""UCI, interactive play, verification, and perft CLI command handlers."""

from __future__ import annotations

import argparse
from collections import Counter
import sys

from ..core import (
    BLACK,
    DEFAULT_RULES,
    RED,
    apply_move,
    format_board,
    legal_moves,
    parse_position,
    perft,
    terminal_status,
)
from ..exact import ExactSolver
from ..native_verify import verify_native_moves
from ..search import SearchLimits
from .common import _get_engine, _get_state


def _player(value: str) -> int:
    normalized = value.lower()
    if normalized in ("black", "b", "ดำ"):
        return BLACK
    if normalized in ("red", "r", "แดง"):
        return RED
    raise argparse.ArgumentTypeError("use black or red")


def _print_result(result) -> None:
    pv = " ".join(move.notation for move in result.pv)
    print(f"move: {result.move.notation}")
    print(f"score: {result.score}")
    exact = result.bound.exact_outcome
    if exact is not None:
        wdl_text = exact.name
    elif result.bound.lower == -1 and result.bound.upper == 1:
        wdl_text = "UNKNOWN"
    else:
        wdl_text = f"{result.bound.lower.name}..{result.bound.upper.name}"
    print(f"wdl: {wdl_text}")
    if result.distance.dtm is not None:
        print(f"DTM: {result.distance.dtm} plies (exact under no-progress rules)")
    elif result.distance.dtr is not None:
        print(
            f"DTR: {result.distance.dtr} plies "
            "(exact to reset/terminal under no-progress rules)"
        )
    else:
        print("endgame distance: unknown")
    print(
        f"depth: {result.depth}  nodes: {result.nodes}  "
        f"tablebase hits: {result.tablebase_hits}  time: {result.elapsed_ms} ms"
    )
    print(f"pv: {pv}")


def command_perft(args: argparse.Namespace) -> int:
    state = _get_state(args)
    for depth in range(1, args.depth + 1):
        print(f"depth {depth}: {perft(state, depth)}")
    return 0


def command_verify_native(args: argparse.Namespace) -> int:
    result = verify_native_moves(
        args.executable,
        samples=args.samples,
        seed=args.seed,
        exact_samples=args.exact_samples,
        exact_no_progress=args.exact_no_progress,
    )
    print(f"positions compared: {result.samples}")
    print(f"legal moves compared: {result.compared_moves}")
    print(f"exact 3-piece positions compared: {result.exact_samples}")
    print("native differential verification: PASS")
    return 0


def command_bestmove(args: argparse.Namespace) -> int:
    state = _get_state(args)
    engine = _get_engine(args)
    result = engine.search(
        state,
        SearchLimits(args.depth, args.time_ms, args.win_margin),
        mode=args.mode,
    )
    print(format_board(state))
    _print_result(result)
    return 0


def command_play(args: argparse.Namespace) -> int:
    state = _get_state(args)
    engine = _get_engine(args)
    history: Counter = Counter({state.position_key: 1})
    while True:
        print()
        print(format_board(state))
        status = terminal_status(
            state,
            repetition_count=history[state.position_key],
            rules=engine.rules,
        )
        if status.terminal:
            if status.winner is None:
                print(f"draw: {status.reason}")
            else:
                winner = "BLACK" if status.winner == BLACK else "RED"
                print(f"winner: {winner} ({status.reason})")
            return 0

        moves = legal_moves(state)
        if state.turn == args.human:
            print("legal moves:", " ".join(move.notation for move in moves))
            entered = input("your move (or quit): ").strip().lower()
            if entered in ("q", "quit", "exit"):
                return 0
            move = next((move for move in moves if move.notation.lower() == entered), None)
            if move is None:
                print("invalid move")
                continue
        else:
            result = engine.search(
                state,
                SearchLimits(args.depth, args.time_ms, args.win_margin),
                mode=args.mode,
                history=history,
            )
            move = result.move
            _print_result(result)
        state = apply_move(state, move, validate=False)
        history[state.position_key] += 1


def command_solve(args: argparse.Namespace) -> int:
    if not args.position:
        raise SystemExit("solve requires --position")
    state = parse_position(args.position, reversible_plies=args.clock)
    rules = DEFAULT_RULES.__class__(
        name=DEFAULT_RULES.name + "-exact",
        starting_player=DEFAULT_RULES.starting_player,
        repetition_limit=None,
        no_progress_plies=args.no_progress,
    )
    result = ExactSolver(rules, max_states=args.max_states).solve(state)
    print(format_board(state))
    print(f"outcome for side-to-move: {result.outcome.name}")
    print(f"distance: {result.distance if result.distance is not None else '-'}")
    print(f"states: {result.states}")
    print("best moves:", " ".join(move.notation for move in result.best_moves) or "-")
    return 0


def command_uci(args: argparse.Namespace) -> int:
    from ..uci import run_protocol

    isa = getattr(args, "isa", None)
    extra = {"isa_tier": isa} if isa is not None else {}
    return run_protocol(
        sys.stdin,
        sys.stdout,
        native_library=args.native_library,
        nnue_model=args.nnue_model,
        release_pointer=args.release_pointer,
        release_profile=args.release_profile,
        own_book=args.own_book,
        book_mode=args.book_mode,
        book_seed=args.book_seed,
        rules_profile=args.rules_profile,
        **extra,
    )
