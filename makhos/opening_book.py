"""Minimax-backed Drop-Out Expansion (DOE) Opening Book lookup for Freed.

Supports three strictly minimax-safe selection modes:
  - `safe`:         deterministic; picks highest minimax move (tie-broken by coverage & sharp pressure).
  - `sharp`:        deterministic; among moves within `sharp_margin_cp` (default 6 cp) of safest minimax
                    (NEVER sacrificing safety!), picks highest opponent difficulty (`sh`).
  - `sharp-varied`: weighted random strictly over minimax-safe moves (within `sharp_margin_cp`,
                    NEVER playing a blunder!), weighted by `sharp_pressure` so multi-game matches
                    explore diverse sound lines and maximize practical wins.

Always verifies move legality and 3-fold repetition safety before returning a book move.
Disabled by default (`OwnBook = false`) so bare-engine benchmarks and Understanding Standard
testing remain 100% pure.
"""
from __future__ import annotations

import gzip
import json
import random
from dataclasses import dataclass
from pathlib import Path
from typing import Mapping

from .core import Move, State, apply_move, format_position, legal_moves

BOOK_MODES = ("safe", "sharp", "sharp-varied")


@dataclass(frozen=True, slots=True)
class BookProbeResult:
    move: Move
    minimax_cp: int
    depth: int
    sharp_pressure: float
    mode: str
    candidates: int


class OpeningBook:
    """In-memory fast lookup table compiled from Freed's DOE opening DAG (.mkbook.gz)."""

    def __init__(self, path: str | Path) -> None:
        self.path = Path(path)
        if not self.path.is_file():
            raise FileNotFoundError(f"Opening book not found: {self.path}")
        if self.path.suffix == ".gz":
            with gzip.open(self.path, "rt", encoding="utf-8") as f:
                data = json.load(f)
        else:
            data = json.loads(self.path.read_text(encoding="utf-8"))
        if data.get("format") != "freed-doe-book-v1":
            raise ValueError(f"Unsupported opening book format: {data.get('format')!r}")
        self.metadata = {k: v for k, v in data.items() if k != "entries"}
        self.entries: dict[str, list[dict]] = data["entries"]

    def __len__(self) -> int:
        return len(self.entries)

    def probe(
        self,
        state: State,
        *,
        mode: str = "sharp-varied",
        history: Mapping[tuple[tuple[int, ...], int], int] | None = None,
        repetition_limit: int | None = 3,
        min_depth: int = 14,
        sharp_margin_cp: int = 6,
        min_safe_cp: int = -15,
        require_expanded: bool = True,
        rng: random.Random | None = None,
    ) -> BookProbeResult | None:
        """Look up a strictly legal, repetition-safe, minimax-backed book move."""
        key = format_position(State(state.board, state.turn, 0, state.ply))
        raw = self.entries.get(key)
        if not raw:
            return None

        legal_map = {m.notation: m for m in legal_moves(state)}
        if not legal_map:
            return None

        valid: list[tuple[Move, dict]] = []
        for item in raw:
            mv = legal_map.get(item.get("m", ""))
            if mv is None:
                continue
            if int(item.get("d", 0)) < min_depth:
                continue
            if history and repetition_limit and repetition_limit > 0:
                child = apply_move(state, mv, validate=False)
                if history.get(child.position_key, 0) + 1 >= repetition_limit:
                    continue
            valid.append((mv, item))

        if not valid:
            return None

        best_mm = max(int(it["mm"]) for _, it in valid)
        if best_mm < min_safe_cp:
            return None

        if require_expanded:
            valid = [
                (mv, it) for mv, it in valid
                if int(it.get("sub", 0))
                and best_mm - int(it["mm"]) <= sharp_margin_cp
                and int(it["mm"]) >= min_safe_cp
            ]
            if not valid:
                return None
            best_mm = max(int(it["mm"]) for _, it in valid)

        if mode == "sharp-varied":
            pool = [
                (mv, it) for mv, it in valid
                if best_mm - int(it["mm"]) <= sharp_margin_cp and int(it["mm"]) >= min_safe_cp
            ]
            if not pool:
                return None
            if len(pool) == 1:
                chosen_mv, chosen_it = pool[0]
            else:
                weights = [
                    max(1.0, 15.0 + float(it.get("sh", 0.0)))
                    * (1.4 if int(it.get("sub", 0)) else 1.0)
                    * (0.85 ** max(0, best_mm - int(it["mm"])))
                    for _, it in pool
                ]
                chooser = rng if rng is not None else random
                chosen_mv, chosen_it = chooser.choices(pool, weights=weights, k=1)[0]
        elif mode == "sharp":
            pool = [
                (mv, it) for mv, it in valid
                if best_mm - int(it["mm"]) <= sharp_margin_cp and int(it["mm"]) >= min_safe_cp
            ]
            if not pool:
                return None
            pool.sort(
                key=lambda pair: (
                    float(pair[1].get("sh", 0.0)),
                    int(pair[1].get("sub", 0)),
                    int(pair[1]["mm"]),
                    int(pair[1].get("d", 0)),
                ),
                reverse=True,
            )
            chosen_mv, chosen_it = pool[0]
        else:
            valid.sort(
                key=lambda pair: (
                    int(pair[1]["mm"]),
                    int(pair[1].get("sub", 0)),
                    float(pair[1].get("sh", 0.0)),
                    int(pair[1].get("d", 0)),
                ),
                reverse=True,
            )
            chosen_mv, chosen_it = valid[0]

        return BookProbeResult(
            move=chosen_mv,
            minimax_cp=int(chosen_it["mm"]),
            depth=int(chosen_it.get("d", 0)),
            sharp_pressure=float(chosen_it.get("sh", 0.0)),
            mode=mode,
            candidates=len(valid),
        )
