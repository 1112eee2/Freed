# Text protocol

`python -m makhos uci` (or `freed uci`) runs the same engine as the GUI over
stdin/stdout, for match managers and engine servers. It loads the release that
`config/gui_release.json` (or `--release-pointer`) names, verifies its hashes
(including `makhos_cpuid` and the selected ISA variant for Universal multi-ISA
manifests), and uses the release's Threads, Hash and play settings as defaults.

Pass `--isa <tier>` (or set `FREED_ISA_TIER=<tier>`) to override automatic CPUID
tier selection (`avx512vnni`, `avxvnni`, `bmi2`, `avx2`, `sse41-popcnt`, `x86-64`).

The framing is UCI. Positions and moves use the project's own text: a position
is `B:BM25,26:BK29:RM6:RK1` (side to move first, squares 1–32) and a move is
`22-18`, or `11x18x25` for a capture chain.

## Commands

| Command | Reply |
|---|---|
| `uci` | `id name`, `id author`, the `option` lines (`Threads`, `Hash`, `Rules`, `OwnBook`, `BookFile`, `BookMode`, `BookSeed`), `uciok` |
| `isready` | loads the engine and TB3 (or clockless tables under `invincible2`), then `readyok` |
| `setoption name Threads value N` | `1..max(12, cpu_count)` (capped at 1024 for Lazy SMP) |
| `setoption name Hash value MB` | `4..1024` (total, shared by all threads) |
| `setoption name Rules value project\|invincible2` | `info string rules <value>` at once; an unknown value gives `info string error: Rules must be one of project, invincible2` and changes nothing. It applies to every later `position` and `go` (see Rules) |
| `setoption name OwnBook value true\|false` | enables/disables opening-book probing (`info string ownbook true\|false`) |
| `setoption name BookFile value <path\|none\|<empty>>` | loads or unloads a `.mkbook.gz` opening book (`BookPath` is accepted as an alias) |
| `setoption name BookMode value safe\|sharp\|sharp-varied` | selects book move weighting policy |
| `setoption name BookSeed value N` | deterministic RNG seed (`0` = unseeded) for `sharp-varied` |
| `ucinewgame` | clears hash, search history, and book state |
| `position startpos [moves …]` | |
| `position fen <position> [moves …]` | |
| `go …` | per-depth `info` lines (live as each depth completes when supported), `info string wdl …`, `bestmove <move>` (and, when the search DLL has the main-search tablebase and it is attached, `info string tablebase probes P draws D decisive C errors E`: this search's counters) |
| `stop`, `quit` | immediately signals any running search to abort via atomic stop flag and emits `bestmove` |

`go` takes `depth N`, `movetime MS`, `btime MS`, `wtime MS`, `binc MS`,
`winc MS`, `movestogo N`, and `infinite`. `btime`/`binc` belong to side B of the position
text, the side that moves first from `startpos`; `wtime`/`winc` belong to
side R. `go infinite` bypasses opening book probing and searches until `stop`
(or `MAX_SEARCH_DEPTH`). A timed search is not cut short by a fixed depth.

Send the whole game as `position startpos moves …`: repetition and the 80-ply
rule are counted from the moves. A `fen` position starts with an empty history
and a zero clock.

## Rules

`project` (the default, or what the release's `rules_profile` names) is the
project rule set: a draw on the third occurrence of a position and after 80
reversible plies without progress.

`invincible2` is a test-only profile for matches against the Invincible II web
page, measured on 70 of its games: the page draws on the third occurrence of a
position and when one king faces one king and the side to move cannot capture
(with a capture available the game goes on and the capture wins), and it has
no draw after any number of reversible plies. Under this profile:

- there is no clock draw anywhere: Python search, native search, the endgame
  search and `go` (a position with a clock past 80 is not "game over"); the
  clock cannot wrap in the native one-byte counters. `Rules(no_progress_plies)`
  needs a positive limit, so the profile uses a limit no game reaches
  (`makhos.clockless.NO_PROGRESS_UNLIMITED`); the native cores get their
  "clock off" limit 255 instead (`MAKHOS_NO_PROGRESS_OFF`), which needs a DLL
  that exports `makhos_search_clock_off_version` (an older DLL is refused, not
  played with a real 255-ply limit);
- repetition is still a draw and still sees the whole `position … moves`
  history;
- one king against one king is an ordinary position (the page plays it on and
  a capture wins; it has no lone-kings draw), so `go` there returns a legal
  `bestmove`;
- every tablebase value for 2-6 pieces comes from the clockless WDL + distance
  tables (`makhos.clockless_tablebase`, built by `native/makhos_tb_clockless.c`
  under these rules), never from the 80-ply tables
  (`build/tb{4,5,6}_np80.compact.bin`, TB3) or the C4 endgame search, which
  stay the project profile's. A root of at most 6 pieces is answered by the
  table without a search (`makhos.search.Engine._clockless_root_result`): the
  shortest win, else a draw (preferring the move that leaves the most losing
  replies), else the longest loss, each with the game history (a third
  occurrence is a draw). A larger root goes to the native main search, which
  probes the same tables at every non-root node of at most 6 pieces (a DLL
  built with `-TablebaseClockless`, export `makhos_tbc_version`) and scores a
  win or loss as the tablebase band minus the plies to the end of the game
  from the root, so it prefers the shortest win and the longest loss. The
  tables are mapped and fully verified (headers, FNV-1a payload checksums,
  W/D/L counts) at `isready` or the first search, about 10 GB read once;
  `isready` then prints `info string tablebases: clockless 2-6 pieces, ...`.
  The directory is the release pointer's `clockless_tablebase_dir` (default
  `MAKHOS_TBC_DIR`, else local `build/tb_clockless_v2`, else parent checkout's
  `build/tb_clockless_v2` in a git worktree; header rule flags must be 0,
  so tables built with the retired lone-kings draw are refused); `"clockless_tablebase_dir": null`
  restores the old behaviour (80-ply tables read at clock 0). When the tables
  cannot be opened, roots of at most 6 pieces are refused (`info string error:
  clockless tablebases unavailable ...`) and the main search runs without any
  tablebase;
- `go depth N` is capped at 64 so a line stays below the NNUE clock buckets;
- provenance and the GUI `info` report `rules_profile`, `rules_no_progress_plies`
  (null for `invincible2`), `selected_isa_tier`, and exact `native_library_sha256`.

The profile can be chosen with `setoption name Rules value invincible2`
before `isready`, `position` and `go`, and a release may pin it in
`settings.rules_profile`. `info string rules <value>` confirms the option.

Known limits of `invincible2`: the clockless table value is history-free, so
a line that returns to a position already seen twice before the probe is
scored by the table, not as the repetition draw it would be (the root checks
history for its own moves); the NNUE sees clock bucket 0 at the root of every
search. With `clockless_tablebase_dir: null` the old limits apply: the 80-ply
tables read at clock 0 (TB6 at clock 0 unproven) and the Python fallback
exact solver plays the 80-ply horizon.

## Refusals

Every `go` ends with a `bestmove`. When there is nothing to search, the reply
is `info string error: …` followed by `bestmove (none)`:

- an illegal move or a bad position in the last `position` command;
- a finished game (no legal move, repetition, and under `project` the 80-ply rule);
- `go ponder` and other parameters not listed above;
- an endgame root while TB3 is not loaded (as in the GUI, such a root is not
  searched without it); under `invincible2`, a root of at most 6 pieces while
  the clockless tables are unavailable;
- a selected NNUE that did not run.

`stop` and `quit` interrupt an active search immediately (via atomic stop flags
in V3+ native builds and the Python fallback; older V2 DLLs without
`makhos_search_request_stop` gracefully fall back to waiting for their current
time limit). `isready` is answered at once, even during a search.

The protocol does not take the GUI's interactive lease, so batch work such as
an SPRT match keeps running beside it.
