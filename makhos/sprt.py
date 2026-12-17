"""SPRT (Sequential Probability Ratio Test) Testing Harness for Thai Makhos Engine.

Used for rigorous, statistical hypothesis testing (Fishtest-style) to verify whether
candidate evaluation tweaks or search changes yield statistically significant Elo gains.

Protocol:
- Time Control: 10 seconds + 0.1 second increment per move (10s + 0.1s)
- Paired games (Dev as Black / Master as Red, then Master as Black / Dev as Red)
- Hash: 64 MB
- LLR bounds: H0 (Elo = 0) vs H1 (Elo = 5), alpha=0.05, beta=0.05 -> [-2.94, +2.94]
"""

from __future__ import annotations

from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import math
import random
import time
from typing import Callable, Sequence

from .core import (
    BLACK,
    RED,
    DEFAULT_RULES,
    Move,
    Rules,
    State,
    apply_move,
    initial_state,
    legal_moves,
    terminal_status,
)
from .search import Engine, Mode, SearchLimits, TimeManager

# One game per logical thread at most on the 12-thread host (1T engines).
MAX_PARALLEL_GAMES = 12


@dataclass(frozen=True, slots=True)
class SPRTResult:
    status: str  # "PASS", "FAIL", or "INCONCLUSIVE"
    llr: float
    elo: float
    elo_error: float
    wins: int
    draws: int
    losses: int
    games: int
    pentanomial: tuple[int, int, int, int, int] = (0, 0, 0, 0, 0)


def elo_from_score(score: float) -> float:
    if score <= 0.0:
        return -MATE_SCORE
    if score >= 1.0:
        return MATE_SCORE
    return -400.0 * math.log10(1.0 / score - 1.0)


def _regularize(results: tuple[int, ...]) -> tuple[float, ...]:
    if len(results) not in (3, 5):
        raise ValueError("SPRT results must be trinomial or pentanomial")
    if any(result < 0 for result in results):
        raise ValueError("SPRT frequencies cannot be negative")
    return tuple(1e-3 if result == 0 else float(result) for result in results)


def _results_pdf(results: tuple[int, ...]) -> tuple[float, tuple[tuple[float, float], ...]]:
    regularized = _regularize(results)
    total = sum(regularized)
    denominator = len(regularized) - 1
    return total, tuple(
        (index / denominator, frequency / total)
        for index, frequency in enumerate(regularized)
    )


def _mle_expected(
    pdf: tuple[tuple[float, float], ...],
    expected_score: float,
) -> tuple[tuple[float, float], ...]:
    """Fishtest generalized-MLE distribution at a fixed expectation."""

    shifted = tuple((value - expected_score, probability) for value, probability in pdf)
    negative = min(value for value, _ in shifted)
    positive = max(value for value, _ in shifted)
    if negative >= 0 or positive <= 0:
        raise ValueError("SPRT expectation must lie inside the outcome support")
    epsilon = 1e-12
    low = -1.0 / positive + epsilon
    high = -1.0 / negative - epsilon

    def secular(multiplier: float) -> float:
        return sum(
            probability * value / (1.0 + multiplier * value)
            for value, probability in shifted
        )

    for _ in range(100):
        middle = (low + high) / 2.0
        if secular(middle) > 0:
            low = middle
        else:
            high = middle
    multiplier = (low + high) / 2.0
    return tuple(
        (
            value,
            probability / (1.0 + multiplier * (value - expected_score)),
        )
        for value, probability in pdf
    )


def _logistic_llr(
    results: tuple[int, ...],
    elo0: float,
    elo1: float,
) -> float:
    """Exact generalized logistic LLR used by official Fishtest."""

    total, pdf = _results_pdf(results)
    score0 = 1.0 / (1.0 + 10.0 ** (-elo0 / 400.0))
    score1 = 1.0 / (1.0 + 10.0 ** (-elo1 / 400.0))
    mle0 = _mle_expected(pdf, score0)
    mle1 = _mle_expected(pdf, score1)
    return total * sum(
        empirical_probability * math.log(mle1[index][1] / mle0[index][1])
        for index, (_, empirical_probability) in enumerate(pdf)
    )


def _elo_estimate(results: tuple[int, ...]) -> tuple[float, float]:
    """Logistic Elo and 95% CI half-width, preserving paired variance."""

    regularized = _regularize(results)
    samples = sum(regularized)
    games_per_sample = (len(regularized) - 1) / 2.0
    games = samples * games_per_sample
    score = sum(
        frequency * (index / 2.0)
        for index, frequency in enumerate(regularized)
    ) / games
    sample_mean = games_per_sample * score
    variance = sum(
        frequency * (index / 2.0 - sample_mean) ** 2
        for index, frequency in enumerate(regularized)
    ) / games
    standard_error = math.sqrt(variance / games)
    low = max(0.001, score - 1.959963984540054 * standard_error)
    high = min(0.999, score + 1.959963984540054 * standard_error)
    return elo_from_score(score), (elo_from_score(high) - elo_from_score(low)) / 2.0


def _calculate_sprt_results(
    results: tuple[int, ...],
    elo0: float = 0.0,
    elo1: float = 2.0,
    alpha: float = 0.05,
    beta: float = 0.05,
) -> tuple[str, float, float, float]:
    if sum(results) == 0:
        return "INCONCLUSIVE", 0.0, 0.0, 0.0
    if not 0.0 < alpha < 1.0 or not 0.0 < beta < 1.0:
        raise ValueError("alpha and beta must lie in 0..1")
    if elo1 <= elo0:
        raise ValueError("elo1 must be greater than elo0")

    llr = _logistic_llr(results, elo0, elo1)
    elo, elo_error = _elo_estimate(results)

    # Bounds
    lower_bound = math.log(beta / (1.0 - alpha))  # ~ -2.944
    upper_bound = math.log((1.0 - beta) / alpha)  # ~ +2.944

    status = "INCONCLUSIVE"
    if llr >= upper_bound:
        status = "PASS"
    elif llr <= lower_bound:
        status = "FAIL"

    return status, llr, elo, elo_error


def calculate_sprt(
    wins: int,
    draws: int,
    losses: int,
    elo0: float = 0.0,
    elo1: float = 2.0,
    alpha: float = 0.05,
    beta: float = 0.05,
) -> tuple[str, float, float, float]:
    """Calculate a generalized trinomial SPRT for compatibility callers."""

    return _calculate_sprt_results(
        (losses, draws, wins), elo0, elo1, alpha, beta
    )


def calculate_pentanomial_sprt(
    pentanomial: tuple[int, int, int, int, int],
    elo0: float = 0.0,
    elo1: float = 2.0,
    alpha: float = 0.05,
    beta: float = 0.05,
) -> tuple[str, float, float, float]:
    """Calculate Fishtest paired-game SPRT from 0..2 pair-score buckets."""

    return _calculate_sprt_results(
        pentanomial, elo0, elo1, alpha, beta
    )


def pentanomial_index(first_score: float, second_score: float) -> int:
    """Map two candidate game scores to LL..WW bucket 0..4."""

    index = round(2.0 * (first_score + second_score))
    if index not in range(5):
        raise ValueError("game scores must each be 0, 0.5, or 1")
    if first_score not in (0.0, 0.5, 1.0) or second_score not in (0.0, 0.5, 1.0):
        raise ValueError("game scores must each be 0, 0.5, or 1")
    return index


def play_timed_game(
    state: State,
    history: Counter,
    *,
    black_engine: Engine,
    black_mode: Mode,
    red_engine: Engine,
    red_mode: Mode,
    initial_time_ms: int = 10000,
    inc_ms: int = 100,
    rules: Rules = DEFAULT_RULES,
    max_game_plies: int = 300,
    move_time_cap_ms: int | None = None,
    fixed_move_time_ms: int | None = None,
    workload_checkpoint: Callable[[str], None] | None = None,
    transcript: list[dict] | None = None,
) -> tuple[int | None, str]:
    """Play one game under timed clock controls (10s + 0.1s).

    When ``transcript`` is a list, one entry per played ply is appended; the
    game itself is unaffected.
    """

    if fixed_move_time_ms is not None:
        if type(fixed_move_time_ms) is not int or fixed_move_time_ms < 1:
            raise ValueError("fixed_move_time_ms must be a positive integer")
        if move_time_cap_ms is not None:
            raise ValueError("fixed move time and clock cap are mutually exclusive")
    black_time = initial_time_ms
    red_time = initial_time_ms

    for ply_index in range(max_game_plies):
        if workload_checkpoint is not None:
            workload_checkpoint(f"SPRT game ply {ply_index + 1}")
        status = terminal_status(
            state,
            repetition_count=history[state.position_key],
            rules=rules,
        )
        if status.terminal:
            return status.winner, status.reason

        turn = state.turn
        if turn == BLACK:
            alloc_time = fixed_move_time_ms if fixed_move_time_ms is not None else TimeManager.allocate_time(
                black_time, red_time, inc_ms, inc_ms
            )
            if move_time_cap_ms is not None:
                alloc_time = min(alloc_time, move_time_cap_ms)
            start = time.perf_counter()
            result = black_engine.search(
                state,
                SearchLimits(depth=64, time_ms=alloc_time),
                mode=black_mode,
                history=history,
            )
            used_ms = int((time.perf_counter() - start) * 1000)
            black_time = max(10, black_time - used_ms + inc_ms)
        else:
            alloc_time = fixed_move_time_ms if fixed_move_time_ms is not None else TimeManager.allocate_time(
                red_time, black_time, inc_ms, inc_ms
            )
            if move_time_cap_ms is not None:
                alloc_time = min(alloc_time, move_time_cap_ms)
            start = time.perf_counter()
            result = red_engine.search(
                state,
                SearchLimits(depth=64, time_ms=alloc_time),
                mode=red_mode,
                history=history,
            )
            used_ms = int((time.perf_counter() - start) * 1000)
            red_time = max(10, red_time - used_ms + inc_ms)

        if transcript is not None:
            transcript.append(
                _transcript_entry(
                    state,
                    result,
                    black_engine if turn == BLACK else red_engine,
                    requested_ms=alloc_time,
                    elapsed_ms=used_ms,
                )
            )
        state = apply_move(state, result.move, validate=False)
        history[state.position_key] += 1

    return None, "sprt_max_plies"


def _transcript_entry(
    state: State,
    result,
    engine,
    *,
    requested_ms: int,
    elapsed_ms: int,
) -> dict:
    """Describe one engine ply; tolerate minimal search results from stubs."""

    entry: dict = {
        "player": "black" if state.turn == BLACK else "red",
        "notation": result.move.notation,
        "requested_time_ms": requested_ms,
        "elapsed_ms": elapsed_ms,
    }
    for field in ("score", "depth", "nodes", "tablebase_hits"):
        value = getattr(result, field, None)
        if isinstance(value, int) and not isinstance(value, bool):
            entry[field] = value
    pv = getattr(result, "pv", None)
    if pv:
        entry["pv"] = [move.notation for move in pv]
    bound = getattr(result, "bound", None)
    if bound is not None:
        entry["wdl"] = bound.text
    backend = getattr(engine, "last_search_backend", None)
    if isinstance(backend, str):
        entry["search_backend"] = backend
    return entry


def run_sprt_match(
    dev_factory: Callable[[], Engine],
    master_factory: Callable[[], Engine],
    *,
    max_pairs: int = 10000,
    elo0: float = 0.0,
    elo1: float = 2.0,
    initial_time_ms: int = 10000,
    inc_ms: int = 100,
    opening_plies: int = 4,
    seed: int = 1,
    verbose: bool = True,
    move_time_cap_ms: int | None = None,
    fixed_move_time_ms: int | None = None,
    parallel_games: int = 1,
    max_game_plies: int = 300,
    workload_checkpoint: Callable[[str], None] | None = None,
    resume_result: SPRTResult | None = None,
    on_pair_completed: Callable[[SPRTResult], None] | None = None,
    on_game_completed: Callable[[dict], None] | None = None,
    openings: Sequence[Sequence[str]] | None = None,
    stop_at_bounds: bool = True,
) -> SPRTResult:
    """Run an SPRT match between candidate dev engine and baseline master engine.

    ``on_game_completed`` receives each finished game of a complete pair
    (opening moves, per-ply transcript, result) before the pair is counted.
    With ``stop_at_bounds=False`` the match plays all ``max_pairs`` pairs
    (a fixed-length gate); the status still reports where the LLR ends.

    ``openings`` replaces the random openings: pair ``i`` plays
    ``openings[i - 1]`` (move notations from the initial position), so
    ``max_pairs`` may not exceed its length. A fixed-size measurement such as
    self-play uses it together with ``stop_at_bounds=False``.
    """

    if fixed_move_time_ms is not None:
        if type(fixed_move_time_ms) is not int or fixed_move_time_ms < 1:
            raise ValueError("fixed_move_time_ms must be a positive integer")
        if move_time_cap_ms is not None:
            raise ValueError("fixed move time and clock cap are mutually exclusive")
    rng = random.Random(seed)
    if parallel_games != 1 and (parallel_games % 2 or not 2 <= parallel_games <= MAX_PARALLEL_GAMES):
        raise ValueError(f"parallel_games must be 1 or an even number up to {MAX_PARALLEL_GAMES}")
    if max_game_plies < 1:
        raise ValueError("max_game_plies must be positive")
    if max_pairs < 1:
        raise ValueError("max_pairs must be positive")
    rules = DEFAULT_RULES
    fixed_openings = None if openings is None else [tuple(o) for o in openings]
    if fixed_openings is not None and max_pairs > len(fixed_openings):
        raise ValueError("max_pairs exceeds the number of fixed openings")
    if resume_result is None:
        wins = draws = losses = 0
        pentanomial = [0, 0, 0, 0, 0]
        completed_pairs = 0
    else:
        wins = resume_result.wins
        draws = resume_result.draws
        losses = resume_result.losses
        pentanomial = list(resume_result.pentanomial)
        completed_pairs = sum(pentanomial)
        if len(pentanomial) != 5 or any(
            not isinstance(value, int) or value < 0 for value in pentanomial
        ):
            raise ValueError("resume pentanomial must contain five nonnegative integers")
        if min(wins, draws, losses) < 0:
            raise ValueError("resume W/D/L counts must be nonnegative")
        if resume_result.games != wins + draws + losses:
            raise ValueError("resume game count does not match W/D/L")
        if resume_result.games != 2 * completed_pairs:
            raise ValueError("resume game count does not match completed pairs")
        if completed_pairs > max_pairs:
            raise ValueError("resume contains more pairs than max_pairs")
        status, llr, elo, elo_err = calculate_pentanomial_sprt(
            tuple(pentanomial), elo0=elo0, elo1=elo1
        )
        if (
            resume_result.status != status
            or not math.isclose(resume_result.llr, llr, rel_tol=1e-12, abs_tol=1e-12)
            or not math.isclose(resume_result.elo, elo, rel_tol=1e-12, abs_tol=1e-12)
            or not math.isclose(
                resume_result.elo_error,
                elo_err,
                rel_tol=1e-12,
                abs_tol=1e-12,
            )
        ):
            raise ValueError("resume statistics do not match the pentanomial")
        if (stop_at_bounds and status != "INCONCLUSIVE") or completed_pairs == max_pairs:
            return resume_result

    opening_index = 0

    def generate_opening() -> tuple[State, Counter, tuple[str, ...]]:
        nonlocal opening_index
        state = initial_state(rules=rules)
        history = Counter({state.position_key: 1})
        played: list[str] = []
        if fixed_openings is not None:
            line = fixed_openings[opening_index]
            opening_index += 1
            for notation in line:
                matches = [m for m in legal_moves(state) if m.notation == notation]
                if len(matches) != 1:
                    raise ValueError(
                        f"opening {opening_index}: {notation!r} is not a unique legal move"
                    )
                played.append(notation)
                state = apply_move(state, matches[0], validate=False)
                history[state.position_key] += 1
            return state, history, tuple(played)
        for _ in range(opening_plies):
            moves = legal_moves(state)
            if not moves:
                break
            move = rng.choice(moves)
            played.append(move.notation)
            state = apply_move(state, move, validate=False)
            history[state.position_key] += 1
        return state, history, tuple(played)

    for _ in range(completed_pairs):
        generate_opening()

    if verbose:
        print("==================================================", flush=True)
        print("  Starting SPRT Match: Candidate Dev vs Master", flush=True)
        if fixed_move_time_ms is None:
            print(f"  Time Control: {initial_time_ms / 1000:g}s + {inc_ms / 1000:g}s increment per move", flush=True)
        else:
            print(f"  Time Control: fixed {fixed_move_time_ms} ms per move (no clock allocation)", flush=True)
        print(f"  STC Bounds: H0 ({elo0:g} Elo) vs H1 ({elo1:g} Elo) -> LLR [-2.94, +2.94]", flush=True)
        print("==================================================", flush=True)

    # Games run in threads (the native search releases the GIL).  Pairs are played
    # in batches of parallel_games // 2 and recorded in pair order, so openings,
    # resume-by-count and the LLR sequence are the same as one pair at a time;
    # a batch cut short by a bound or an error records nothing past that pair.
    pairs_in_flight = max(1, parallel_games // 2)
    executor = (
        ThreadPoolExecutor(max_workers=parallel_games, thread_name_prefix="makhos-sprt")
        if parallel_games > 1 else None
    )

    def play_assignment(state, history, transcripts, dev_is_black: bool) -> tuple[int | None, str]:
        dev_engine = dev_factory()
        master_engine = master_factory()
        recording = {}
        if on_game_completed is not None:
            transcripts[dev_is_black] = []
            recording["transcript"] = transcripts[dev_is_black]
        try:
            return play_timed_game(
                state,
                Counter(history),
                black_engine=dev_engine if dev_is_black else master_engine,
                black_mode=Mode.WIN,
                red_engine=master_engine if dev_is_black else dev_engine,
                red_mode=Mode.WIN,
                initial_time_ms=initial_time_ms,
                inc_ms=inc_ms,
                rules=rules,
                move_time_cap_ms=move_time_cap_ms,
                fixed_move_time_ms=fixed_move_time_ms,
                max_game_plies=max_game_plies,
                workload_checkpoint=workload_checkpoint,
                **recording,
            )
        finally:
            for engine in (dev_engine, master_engine):
                if getattr(engine, "native_endgame_search", None) is not None:
                    engine.native_endgame_search.close()
                if engine.native_search is not None:
                    engine.native_search.close()

    pair_idx = completed_pairs + 1
    stopped = False
    try:
        while pair_idx <= max_pairs and not stopped:
            batch = []
            for index in range(pair_idx, min(pair_idx + pairs_in_flight, max_pairs + 1)):
                if workload_checkpoint is not None:
                    workload_checkpoint(f"SPRT pair {index}")
                state, history, opening = generate_opening()
                transcripts: dict[bool, list[dict]] = {}
                if executor is None:
                    games = [play_assignment(state, history, transcripts, True),
                             play_assignment(state, history, transcripts, False)]
                else:
                    games = [executor.submit(play_assignment, state, history, transcripts, True),
                             executor.submit(play_assignment, state, history, transcripts, False)]
                batch.append((index, opening, transcripts, games))
            for index, opening, transcripts, games in batch:
                if executor is not None:
                    games = [future.result() for future in games]
                (winner1, reason1), (winner2, reason2) = games
                if reason1 == "sprt_max_plies" or reason2 == "sprt_max_plies":
                    raise RuntimeError(
                        f"SPRT pair {index} truncated at "
                        f"max_game_plies={max_game_plies}: "
                        f"candidate_black={reason1}, candidate_red={reason2}; "
                        "no result was recorded"
                    )

                if on_game_completed is not None:
                    for dev_is_black, winner, reason in (
                        (True, winner1, reason1),
                        (False, winner2, reason2),
                    ):
                        on_game_completed(
                            {
                                "pair": index,
                                "candidate_color": "black" if dev_is_black else "red",
                                "opening": opening,
                                "moves": tuple(transcripts.get(dev_is_black, ())),
                                "winner": (
                                    None if winner is None
                                    else "black" if winner == BLACK else "red"
                                ),
                                "reason": reason,
                            }
                        )

                if winner1 == BLACK:
                    wins += 1
                    first_score = 1.0
                elif winner1 == RED:
                    losses += 1
                    first_score = 0.0
                else:
                    draws += 1
                    first_score = 0.5

                if winner2 == RED:
                    wins += 1
                    second_score = 1.0
                elif winner2 == BLACK:
                    losses += 1
                    second_score = 0.0
                else:
                    draws += 1
                    second_score = 0.5

                pentanomial[pentanomial_index(first_score, second_score)] += 1

                # Evaluate SPRT condition
                status, llr, elo, elo_err = calculate_pentanomial_sprt(
                    tuple(pentanomial), elo0=elo0, elo1=elo1
                )
                total_games = wins + draws + losses
                pair_result = SPRTResult(
                    status=status,
                    llr=llr,
                    elo=elo,
                    elo_error=elo_err,
                    wins=wins,
                    draws=draws,
                    losses=losses,
                    games=total_games,
                    pentanomial=tuple(pentanomial),
                )
                if on_pair_completed is not None:
                    on_pair_completed(pair_result)

                if verbose:
                    print(
                        f"Pair {index:3d} ({total_games:3d} games) | "
                        f"W: {wins:3d} D: {draws:3d} L: {losses:3d} | "
                        f"Ptnml: {'/'.join(str(value) for value in pentanomial)} | "
                        f"LLR: {llr:+6.2f} | Elo: {elo:+5.1f} +/-95% {elo_err:4.1f} | "
                        f"Status: {status}",
                        flush=True,
                    )

                if stop_at_bounds and status != "INCONCLUSIVE":
                    stopped = True
                    break
            pair_idx += len(batch)
    finally:
        if executor is not None:
            executor.shutdown(wait=True, cancel_futures=True)
    return pair_result
