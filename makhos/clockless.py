"""Rules without a no-progress clock, as the Invincible II page plays them.

The page declares a draw on the third occurrence of a position and has no
draw after a number of reversible plies. One king against one king is an
ordinary position: play goes on and a capture wins (in 40 relayed games the
page let king against king continue for 1-12 plies before declaring a draw at
its own discretion, and in 10 others its king captured ours), so these rules
have no lone-kings draw. The
profile that says so is ``Rules(no_progress_plies=NO_PROGRESS_UNLIMITED)``:
``Rules`` is frozen and demands a positive limit, so "no limit" is a limit no
game reaches. Every Python comparison (``reversible_plies >= limit``,
``reversible_plies + depth < limit``) then needs no special case, and the clock
of a real game may grow beyond 255 without a counter that wraps, because
nothing narrows it.

Narrow places get their own translation, kept here:

* the native cores store the clock and the limit in a byte; they read the
  limit ``NATIVE_CLOCK_OFF`` (255) as "the clock rule is off" (see
  ``MAKHOS_NO_PROGRESS_OFF`` in ``native/makhos_types.h``), take the root clock
  as 0 and read the tablebases as if the clock were 0 -- ``native_clock_arguments`` produces
  that pair;
* the 80-ply tablebases were built with the 80-ply rule, so their horizon
  stays 80 (``tablebase_horizon``) and every probe must happen at clock 0;
  the engine uses them under these rules only when the clockless tables
  (``makhos.clockless_tablebase``, ``makhos.native_clockless``) are switched
  off, see ``engine_manager.ensure_clockless_tablebase``.

Under these rules the reversible clock is never an input: ``without_clock``
gives the root a clock of 0 and the line clock only delimits the repetition
window.
"""

from __future__ import annotations

from dataclasses import replace

from .core import (
    BLACK_KING,
    DEFAULT_RULES,
    RED_KING,
    Rules,
    State,
    TerminalStatus,
    terminal_status,
)

NO_PROGRESS_UNLIMITED = 1 << 30
NATIVE_CLOCK_OFF = 255
# The tablebases ``build/tb{4,5,6}_np80.compact.bin`` and TB3 know this horizon only.
TABLEBASE_HORIZON = DEFAULT_RULES.no_progress_plies
# A line this many plies deep keeps every quiet clock below the NNUE clock
# buckets (they end at 80) in the native cores.
CLOCKLESS_MAX_DEPTH = 64


def is_clockless(rules: Rules) -> bool:
    return rules.no_progress_plies >= NO_PROGRESS_UNLIMITED


def tablebase_horizon(rules: Rules) -> int:
    """The no-progress horizon the tablebases of an engine playing ``rules`` must have."""

    return TABLEBASE_HORIZON if is_clockless(rules) else rules.no_progress_plies


def without_clock(state: State) -> State:
    return state if state.reversible_plies == 0 else replace(state, reversible_plies=0)


def is_lone_kings(state: State) -> bool:
    """One king against one king and nothing else on the board."""

    pieces = [piece for piece in state.board if piece]
    return len(pieces) == 2 and sorted(pieces) == [RED_KING, BLACK_KING]


def native_clock_arguments(state: State, no_progress_plies: int) -> tuple[int, int]:
    """The (root clock, limit) pair for a native call; unchanged unless the limit is unlimited."""

    if no_progress_plies >= NO_PROGRESS_UNLIMITED:
        return 0, NATIVE_CLOCK_OFF
    return state.reversible_plies, no_progress_plies


def rules_terminal_status(
    state: State,
    *,
    repetition_count: int = 1,
    rules: Rules = DEFAULT_RULES,
) -> TerminalStatus:
    """``terminal_status``: the clockless rules add no terminal of their own.

    Kept as the one place every clockless caller asks, so a page rule found
    later has a single home.
    """

    return terminal_status(state, repetition_count=repetition_count, rules=rules)
