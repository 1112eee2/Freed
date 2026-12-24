"""UCI-style text protocol: a match manager drives the release engine over stdin/stdout.

The framing is UCI; positions and moves use the project's own text
(``B:BM25,26:RK1`` and ``22-18`` / ``11x18x25``):

    uci                       -> id name, id author, option lines, uciok
    isready                   -> loads the engine and TB3, then readyok
    setoption name Threads value N
    setoption name Hash value MB
    setoption name Rules value project|invincible2
    ucinewgame                -> clears hash and search history
    position startpos [moves 22-18 11x18 ...]
    position fen B:BM25,26:RK1 [moves ...]
    go [depth N] [movetime MS] [btime MS] [wtime MS] [binc MS] [winc MS] [movestogo N] [infinite]
    stop | quit

btime/binc belong to side B of the position text (the side that moves first
from startpos) and wtime/winc to side R. Every go streams per-depth ``info``
lines (when supported by the active engine/DLL) followed by ``bestmove <move>``,
or ``bestmove (none)`` after an ``info string`` saying why. ``stop`` and ``quit``
signal the running search to abort immediately via atomic stop flags (falling
back gracefully to waiting on older V2 DLLs), and ``go infinite`` searches
until ``stop`` or max depth. ``ponder`` is refused.
"""

from __future__ import annotations

from collections import Counter
from collections.abc import Iterable
import random
import threading
from typing import TextIO

from . import engine_manager
from .clockless import is_clockless, rules_terminal_status
from .core import BLACK, EMPTY, apply_move, initial_state, legal_moves, parse_position
from .opening_book import BOOK_MODES, OpeningBook
from .parallel_native import MAX_PARALLEL_NATIVE_THREADS
from .search import Mode, SearchLimits, TimeManager

ENGINE_NAME = "Freed"
ENGINE_AUTHOR = "1112eee2"
# The rules a match manager may select; the GUI's other profiles stay GUI-only.
UCI_RULES = ("project", "invincible2")
GO_FIELDS = frozenset(("depth", "movetime", "btime", "wtime", "binc", "winc", "movestogo"))


class UciSession:
    """One protocol connection; each search runs on a worker thread."""

    def __init__(
        self,
        output: TextIO,
        release: dict | None = None,
        *,
        own_book: str | None = None,
        book_mode: str = "sharp-varied",
        book_seed: int = 0,
        rules_profile: str | None = None,
    ) -> None:
        settings = {} if release is None else release["settings"]
        self.name = ENGINE_NAME if release is None else f"{ENGINE_NAME} {release['release_id']}"
        self.threads = int(settings.get("threads", engine_manager.DEFAULT_ENGINE_THREADS))
        self.hash_mb = int(settings.get("hash_mb_total", engine_manager.DEFAULT_ENGINE_HASH_MB))
        self.mode = Mode(settings.get("mode", Mode.WIN.value))
        selected_rules = rules_profile or settings.get("rules_profile", "project")
        if selected_rules not in engine_manager.RULE_PROFILES:
            raise ValueError(f"unsupported rules_profile: {selected_rules}")
        self.rules_profile = selected_rules
        self.rules = engine_manager.RULE_PROFILES[self.rules_profile]
        self._options = {
            "threads": (1, MAX_PARALLEL_NATIVE_THREADS),
            "hash": (engine_manager.MIN_ENGINE_HASH_MB, engine_manager.MAX_ENGINE_HASH_MB),
        }
        self._output = output
        self._output_lock = threading.Lock()
        self._search: threading.Thread | None = None
        self._stop_requested = False
        self._active_engine = None
        self.state = initial_state(rules=self.rules)
        self.history = Counter({self.state.position_key: 1})
        if book_mode not in BOOK_MODES:
            raise ValueError(f"unsupported book_mode: {book_mode}")
        self.book_mode = book_mode
        self._book_rng: random.Random | None = None if book_seed <= 0 else random.Random(book_seed)
        self._book: OpeningBook | None = OpeningBook(own_book) if own_book else None
        self.own_book = self._book is not None

    def run(self, lines: Iterable[str]) -> int:
        try:
            for line in lines:
                if not self.handle(line):
                    break
        finally:
            self._request_stop()
            self._finish_search()
            engine_manager.close_global_engine()
        return 0

    def handle(self, line: str) -> bool:
        """Process one command line; False after quit."""

        tokens = line.split()
        if not tokens:
            return True
        command, args = tokens[0], tokens[1:]
        if command == "isready" and self._search is not None and self._search.is_alive():
            self._send("readyok")  # UCI: answer at once, the search keeps running
            return True
        if command == "stop":
            self._request_stop()
            self._finish_search()
            return True
        if command == "quit":
            self._request_stop()
            self._finish_search()
            return False
        self._finish_search()
        handler = getattr(self, f"_cmd_{command}", None)
        if handler is None:
            self._send(f"info string unknown command: {command}")
        else:
            handler(args)
        return True

    def _send(self, text: str) -> None:
        with self._output_lock:
            self._output.write(text + "\n")
            self._output.flush()

    def _request_stop(self) -> None:
        self._stop_requested = True
        engine = self._active_engine
        if engine is None:
            engine = engine_manager.GLOBAL_ENGINE
        if engine is not None:
            stopper = getattr(engine, "request_stop", None)
            if callable(stopper):
                try:
                    stopper()
                except Exception:
                    pass

    def _finish_search(self) -> None:
        if self._search is not None:
            self._search.join()
            self._search = None
        self._active_engine = None

    def _engine(self):
        return engine_manager.get_default_engine(
            threads=self.threads, hash_mb=self.hash_mb, rules_profile=self.rules_profile)

    def _cmd_uci(self, args: list[str]) -> None:
        self._send(f"id name {self.name}")
        self._send(f"id author {ENGINE_AUTHOR}")
        for name, current in (("Threads", self.threads), ("Hash", self.hash_mb)):
            low, high = self._options[name.lower()]
            self._send(f"option name {name} type spin default {current} min {low} max {high}")
        choices = " ".join(f"var {rules}" for rules in UCI_RULES)
        self._send(f"option name Rules type combo default {self.rules_profile} {choices}")
        own_book_default = "true" if self.own_book else "false"
        self._send(f"option name OwnBook type check default {own_book_default}")
        self._send("option name BookFile type string default <empty>")
        book_modes = " ".join(f"var {mode}" for mode in BOOK_MODES)
        self._send(f"option name BookMode type combo default {self.book_mode} {book_modes}")
        self._send("option name BookSeed type spin default 0 min 0 max 2147483647")
        self._send("uciok")

    def _cmd_isready(self, args: list[str]) -> None:
        # Load what the first search needs now, as the GUI server's warm-up does.
        loading = engine_manager.start_native_tablebase_warmup()
        if loading is not None:
            loading.join(engine_manager.TB3_SERVICE.timeout_sec)
        clockless_line = None
        try:
            with engine_manager.ENGINE_SEARCH_LOCK:
                engine = self._engine()
                tb3_ready = engine_manager.ensure_native_tablebase_ready(engine)
                if is_clockless(self.rules) and engine_manager.clockless_tablebase_enabled():
                    # Map and verify the clockless tables now (about 10 GB read
                    # once) and attach them to the main search.
                    engine_manager.ensure_clockless_tablebase(engine)
                    engine_manager.ensure_search_tablebase(engine)
                if is_clockless(self.rules):
                    clockless_line = engine_manager.clockless_tablebase_status(engine)
        except Exception as error:
            self._send(f"info string error: {error}")
        else:
            if clockless_line is not None:
                self._send(f"info string {clockless_line}")
            elif not tb3_ready:
                status = engine_manager.TB3_SERVICE.status()
                self._send(f"info string TB3 {status['state']}: {status['error']}; "
                           "endgame roots will be refused")
        self._send("readyok")

    def _cmd_stop(self, args: list[str]) -> None:
        """Nothing left to do: handle() already waited for the search to report."""

    def _cmd_setoption(self, args: list[str]) -> None:
        if len(args) < 4 or args[0] != "name" or args[2] != "value":
            self._send("info string error: use setoption name <Threads|Hash|Rules|OwnBook|BookFile|BookPath|BookMode|BookSeed> value <...>")
            return
        name = args[1].lower()
        if name in ("bookfile", "bookpath"):
            raw_path = " ".join(args[3:]).strip()
            if not raw_path or raw_path.lower() in ("none", "<empty>"):
                self._book = None
                self._send("info string book unloaded")
                return
            try:
                self._book = OpeningBook(raw_path)
            except Exception as error:
                self._book = None
                self._send(f"info string error: BookFile load failed: {error}")
            else:
                self._send(f"info string book loaded {len(self._book)} positions from {self._book.path}")
            return
        if len(args) != 4:
            self._send("info string error: use setoption name <Threads|Hash|Rules> value <N|project|invincible2>")
            return
        if name == "ownbook":
            val = args[3].lower()
            if val not in ("true", "false"):
                self._send("info string error: OwnBook must be true or false")
                return
            self.own_book = val == "true"
            self._send(f"info string ownbook {val}")
            return
        if name == "bookmode":
            val = args[3].lower()
            if val not in BOOK_MODES:
                self._send(f"info string error: BookMode must be one of {', '.join(BOOK_MODES)}")
                return
            self.book_mode = val
            self._send(f"info string bookmode {val}")
            return
        if name == "bookseed":
            try:
                seed_val = int(args[3])
            except ValueError:
                self._send("info string error: BookSeed must be a non-negative integer")
                return
            if seed_val < 0:
                self._send("info string error: BookSeed must be a non-negative integer")
                return
            self._book_rng = None if seed_val == 0 else random.Random(seed_val)
            self._send(f"info string bookseed {seed_val}")
            return
        if name == "rules":
            value = args[3].lower()
            if value not in UCI_RULES:
                self._send(f"info string error: Rules must be one of {', '.join(UCI_RULES)}")
                return
            # Takes effect for every later position and go; the engine itself
            # switches (and clears what is not portable) at its next use.
            self.rules_profile = value
            self.rules = engine_manager.RULE_PROFILES[value]
            self._send(f"info string rules {value}")
            return
        if name not in self._options:
            self._send(f"info string error: unknown option {args[1]}")
            return
        low, high = self._options[name]
        try:
            value = int(args[3])
        except ValueError:
            value = None
        if value is None or not low <= value <= high:
            self._send(f"info string error: {args[1]} must be an integer in {low}..{high}")
            return
        if name == "threads":
            self.threads = value
        else:
            self.hash_mb = value

    def _cmd_ucinewgame(self, args: list[str]) -> None:
        with engine_manager.ENGINE_SEARCH_LOCK:
            if engine_manager.GLOBAL_ENGINE is not None:
                engine_manager.GLOBAL_ENGINE.clear()
        self.state = initial_state(rules=self.rules)
        self.history = Counter({self.state.position_key: 1})

    def _cmd_position(self, args: list[str]) -> None:
        try:
            if args[:1] == ["startpos"]:
                state, rest = initial_state(rules=self.rules), args[1:]
            elif args[:1] == ["fen"] and len(args) >= 2:
                state, rest = parse_position(args[1]), args[2:]
            else:
                raise ValueError("expected position startpos|fen <position> [moves ...]")
            history = Counter({state.position_key: 1})
            if rest and rest[0] != "moves":
                raise ValueError(f"expected moves, got {rest[0]}")
            for text in rest[1:]:
                move = next((m for m in legal_moves(state) if m.notation == text.lower()), None)
                if move is None:
                    raise ValueError(f"illegal move {text}")
                state = apply_move(state, move, validate=False)
                history[state.position_key] += 1
        except ValueError as error:
            self.state = None  # never search a position the manager did not send
            self._send(f"info string error: {error}")
            return
        self.state, self.history = state, history

    def _cmd_go(self, args: list[str]) -> None:
        try:
            if self.state is None:
                raise ValueError("no valid position")
            status = rules_terminal_status(self.state, repetition_count=self.history[self.state.position_key],
                                           rules=self.rules)
            if status.terminal:
                raise ValueError(f"game over: {status.reason}")
            limits, is_infinite = self._limits(args)
        except ValueError as error:
            self._send(f"info string error: {error}")
            self._send("bestmove (none)")
            return
        if not is_infinite and self.own_book and self._book is not None:
            hit = self._book.probe(
                self.state,
                mode=self.book_mode,
                history=self.history,
                repetition_limit=self.rules.repetition_limit,
                rng=self._book_rng,
            )
            if hit is not None:
                self._send(
                    f"info depth {hit.depth} score cp {hit.minimax_cp} nodes 0 nps 0 time 0 "
                    f"pv {hit.move.notation}"
                )
                self._send(
                    f"info string book hit mode {hit.mode} sharp {hit.sharp_pressure:.1f} "
                    f"candidates {hit.candidates}"
                )
                self._send(f"bestmove {hit.move.notation}")
                return
        self._stop_requested = False
        self._search = threading.Thread(
            target=self._search_and_report, args=(self.state, self.history.copy(), limits),
            name="makhos-uci-search", daemon=True)
        self._search.start()

    def _limits(self, args: list[str]) -> tuple[SearchLimits, bool]:
        fields: dict[str, int] = {}
        is_infinite = False
        index = 0
        while index < len(args):
            key = args[index]
            if key == "infinite":
                is_infinite = True
                index += 1
                continue
            if key not in GO_FIELDS:
                raise ValueError(f"unsupported go parameter: {key}")
            try:
                fields[key] = int(args[index + 1])
            except (IndexError, ValueError):
                raise ValueError(f"{key} needs a non-negative integer") from None
            if fields[key] < 0:
                raise ValueError(f"{key} needs a non-negative integer")
            index += 2
        if is_infinite:
            return (
                SearchLimits(
                    depth=fields.get("depth", engine_manager.MAX_SEARCH_DEPTH),
                    time_ms=None,
                    soft_time_ms=None,
                ),
                True,
            )
        own, other = ("b", "w") if self.state.turn == BLACK else ("w", "b")
        time_ms = fields.get("movetime")
        soft_time_ms: int | None = None
        if time_ms is None and f"{own}time" in fields:
            use_smart = False
            use_smart_v2 = False
            use_smart_v3 = False
            use_smart_v4 = False
            native_search = None
            if engine_manager.GLOBAL_ENGINE is not None:
                native_search = engine_manager.GLOBAL_ENGINE.native_search
                use_smart = bool(
                    getattr(
                        native_search,
                        "supports_smart_time",
                        False,
                    )
                )
                use_smart_v2 = bool(
                    getattr(
                        native_search,
                        "supports_smart_time_v2",
                        False,
                    )
                )
                use_smart_v3 = bool(
                    getattr(
                        native_search,
                        "supports_smart_time_v3",
                        False,
                    )
                )
                use_smart_v4 = bool(
                    getattr(
                        native_search,
                        "supports_smart_time_v4",
                        False,
                    )
                )
            if use_smart_v4:
                pieces = sum(p != EMPTY for p in self.state.board)
                soft_time_ms, time_ms = TimeManager.allocate_time_bounds_v4(
                    native_search=native_search,
                    my_time_ms=fields[f"{own}time"],
                    opp_time_ms=fields.get(f"{other}time", 0),
                    my_inc_ms=fields.get(f"{own}inc", 0),
                    opp_inc_ms=fields.get(f"{other}inc", 0),
                    moves_to_go=fields.get("movestogo"),
                    pieces=pieces,
                    clock_off=(self.rules_profile == "invincible2"),
                )
            elif use_smart_v2:
                pieces = sum(p != EMPTY for p in self.state.board)
                soft_time_ms, time_ms = TimeManager.allocate_time_bounds_v2(
                    my_time_ms=fields[f"{own}time"],
                    opp_time_ms=fields.get(f"{other}time", 0),
                    my_inc_ms=fields.get(f"{own}inc", 0),
                    opp_inc_ms=fields.get(f"{other}inc", 0),
                    moves_to_go=fields.get("movestogo"),
                    pieces=pieces,
                    clock_off=(use_smart_v3 and self.rules_profile == "invincible2"),
                )
            elif use_smart:
                pieces = sum(p != EMPTY for p in self.state.board)
                soft_time_ms, time_ms = TimeManager.allocate_time_bounds(
                    my_time_ms=fields[f"{own}time"],
                    opp_time_ms=fields.get(f"{other}time", 0),
                    my_inc_ms=fields.get(f"{own}inc", 0),
                    opp_inc_ms=fields.get(f"{other}inc", 0),
                    moves_to_go=fields.get("movestogo"),
                    pieces=pieces,
                )
            else:
                time_ms = TimeManager.allocate_time(
                    my_time_ms=fields[f"{own}time"],
                    opp_time_ms=fields.get(f"{other}time", 0),
                    my_inc_ms=fields.get(f"{own}inc", 0),
                    opp_inc_ms=fields.get(f"{other}inc", 0),
                    moves_to_go=fields.get("movestogo"),
                )
        depth = fields.get("depth")
        if depth is None and time_ms is None:
            raise ValueError(f"go needs depth, movetime or {own}time")
        if depth is not None and not 1 <= depth <= engine_manager.MAX_SEARCH_DEPTH:
            raise ValueError(f"depth must be in 1..{engine_manager.MAX_SEARCH_DEPTH}")
        if time_ms == 0:
            raise ValueError("movetime must be positive")
        # Like the GUI, a timed search is not cut short by a fixed depth cap.
        return (
            SearchLimits(
                depth=engine_manager.GUI_SEARCH_DEPTH if depth is None else depth,
                time_ms=time_ms,
                soft_time_ms=soft_time_ms,
            ),
            False,
        )

    def _search_and_report(self, state, history: Counter, limits: SearchLimits) -> None:
        streamed_depths: set[int] = set()
        try:
            with engine_manager.ENGINE_SEARCH_LOCK:
                engine = self._engine()
                self._active_engine = engine
                if self._stop_requested:
                    engine.request_stop()
                if engine_manager.prepare_root_search(engine, state) is False:
                    if is_clockless(engine.rules) and engine_manager.clockless_tablebase_enabled():
                        raise RuntimeError(
                            "clockless tablebases unavailable, endgame roots are not searched without them: "
                            f"{getattr(engine, 'clockless_tablebase_error', None)}")
                    status = engine_manager.TB3_SERVICE.status()
                    raise RuntimeError(f"TB3 {status['state']}: endgame roots are not searched without it")
                before = engine_manager.search_tablebase_provenance(engine)

                def _on_info(depth: int, score: int, nodes: int, elapsed_ms: int, pv) -> None:
                    streamed_depths.add(depth)
                    line = (
                        f"info depth {depth} score cp {score} nodes {nodes} "
                        f"nps {nodes * 1000 // max(1, elapsed_ms)} time {elapsed_ms}"
                    )
                    if pv:
                        line += " pv " + " ".join(move.notation for move in pv)
                    self._send(line)

                result = engine.search(
                    state,
                    limits=limits,
                    mode=self.mode,
                    history=history,
                    info_callback=_on_info,
                )
                engine_manager.checked_search_provenance(engine)
                after = engine_manager.search_tablebase_provenance(engine)
        except Exception as error:  # every go must still end with bestmove
            self._send(f"info string error: {error}")
            self._send("bestmove (none)")
            return
        finally:
            self._active_engine = None
        if result.depth not in streamed_depths:
            info = (f"info depth {result.depth} score cp {result.score} nodes {result.nodes} "
                    f"nps {result.nodes * 1000 // max(1, result.elapsed_ms)} time {result.elapsed_ms}")
            if result.pv:
                info += " pv " + " ".join(move.notation for move in result.pv)
            self._send(info)
        self._send(f"info string wdl {result.bound.text}")
        if after["search_tablebase_attached"]:
            # Counters of this search only: the engine's own are cumulative.
            delta = {key: (after[key] or 0) - (before[key] or 0) for key in (
                "search_tablebase_probes", "search_tablebase_exact_draws",
                "search_tablebase_decisive_cutoffs", "search_tablebase_errors")}
            self._send("info string tablebase probes {search_tablebase_probes} "
                       "draws {search_tablebase_exact_draws} "
                       "decisive {search_tablebase_decisive_cutoffs} "
                       "errors {search_tablebase_errors}".format(**delta))
        self._send(f"bestmove {result.move.notation}")


def run_protocol(
    input_stream: TextIO,
    output: TextIO,
    *,
    native_library: str | None = None,
    nnue_model: str | None = None,
    release_pointer: str | None = None,
    release_profile: str | None = None,
    own_book: str | None = None,
    book_mode: str = "sharp-varied",
    book_seed: int = 0,
    rules_profile: str | None = None,
    isa_tier: str | None = None,
) -> int:
    """Serve the protocol with the same release selection as the GUI server."""

    extra = {"isa_tier": isa_tier} if isa_tier is not None else {}
    release = engine_manager.configure_engine_release(
        native_library,
        nnue_model,
        release_pointer=release_pointer,
        release_profile=release_profile,
        **extra,
    )
    return UciSession(
        output,
        release,
        own_book=own_book,
        book_mode=book_mode,
        book_seed=book_seed,
        rules_profile=rules_profile,
    ).run(iter(input_stream.readline, ""))
