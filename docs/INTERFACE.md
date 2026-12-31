# Freed Engine — External Integrator Interface Contract (`v3.1.0`)

One-page stability contract for GUIs, web frontends, tournament runners, and helper tools (`MakhosArena`, `makhos-helper`, web wrappers). All identifiers below match `native/freed_uci.c`, `native/makhos_tbc_probe.c`, and `RULESET.json`.

---

## 1. Rules & Notation Contract (`RULESET.json`)

- **Ruleset SHA-256 (immutable):** `77528addc0e08b17217346c511c7c4084bad4af48789955c3ec85ef76a64871f`
- **Board & Squares (`1..32`):** 8×8 checkerboard, 32 playable dark squares numbered row-major top-to-bottom, left-to-right:
  - Square `1` = top-left playable dark square (`row 0, col 1`, chess `b8`); square `32` = bottom-right playable dark square (`row 7, col 6`, chess `g1`).
  - **RED** starts on `1..8` (moves downward toward `29..32`). **BLACK** starts on `25..32` (moves upward toward `1..4`, **moves first**).
- **Move Notation (both input `position ... moves` and output `pv` / `bestmove`):**
  - Strictly numeric `1..32` Thai Makhos notation: quiet `21-17`, single capture `14x23`, multi-jump `7x14x23` (never algebraic `e5xd6`).
- **Core Thai Makhos Rules:**
  - Captures are mandatory; **no max-capture quantity rule** (any legal capture sequence is allowed, full multi-jump must be completed).
  - Flying king moves diagonally any empty distance and **halts directly behind** the captured piece (FMJD king-halt / Thai Makhos rule).
  - Promotion occurs upon reaching the far rank (and stops a man's jump chain on promotion).
- **Rules Profiles (`setoption name Rules value ...`):**
  - `project` (default): 80-ply no-progress draw clock + 3-fold repetition; clockless TB disabled.
  - `invincible2`: clockless (`no_progress` off) + 3-fold repetition; enables `ClocklessTbDir` TB2–6 (plus optional lazy 7p root probes).
- **FEN Format (`position fen <fen>`):**
  - `<B|R>[:BM...][:BK...][:RM...][:RK...]` (e.g. startpos `B:BM25,26,27,28,29,30,31,32:RM1,2,3,4,5,6,7,8`).

---

## 2. Stable UCI & CLI Contract

### CLI Flags & Environment
- `freed --version` -> single line containing `Freed <ver>`, `isa=<tier>`, `nnue=yes|no`, `cfg=<fingerprint>`, `model_pin=<16-hex>`, `net=embedded|external`.
- `freed --isa <x86-64|sse41-popcnt|avx2|bmi2|avxvnni|avx512vnni|arm64-neon|arm64-dotprod>`
- `freed --nnue-model <path>` | `freed --tb-dir <dir>` | `freed --skip-tb-verify` | `freed perft <depth>` | `freed bench <depth>`
- Environment variable `MAKHOS_CLOCKLESS_TB_DIR`: optional fallback directory for clockless TB2–6 files when `--tb-dir` is not supplied (`--tb-dir` takes precedence; UCI `setoption name ClocklessTbDir` overrides at runtime).

### Stable UCI Options (`uci` handshake)
| Option | Type | Default (`v3.1.0`) | Notes |
|---|---|---|---|
| `Threads` | spin | `1` (`1..max`) | Persistent-pool Lazy SMP |
| `Hash` | spin | `64` (`4..1024` MiB) | Shared transposition table |
| `Rules` | combo | `project` | `project` \| `invincible2` |
| `OwnBook` | check | `false` | Enables `.mkbook`/`.mkbook.gz` probing |
| `BookFile` (alias `BookPath`) | string | `<empty>` | Clear with `<empty>`, `none`, or empty |
| `BookMode` | combo | `sharp-varied` | `safe` \| `sharp` \| `sharp-varied` |
| `BookSeed` | spin | `0` (`0..2147483647`) | `0` = monotonic clock seed |
| `NnueFile` | string | `<embedded>` (release) / `<empty>` (external) | Sentinels `<embedded>`, `<empty>`, `none`, `""` select embedded net (or restore startup path in external builds). Explicit invalid path **fails closed** (`bestmove (none)`). |
| `ClocklessTbDir` | string | `<empty>` | Directory containing `MKTBCL01` TB2–6 files (active under `Rules=invincible2`); always send `isready` after setting. |

### Stable `info string` Status Patterns (for programmatic parsing)
- **NNUE loaded:** `info string nnue loaded <embedded> (thai-makhos-pair-921-v3)` or `info string nnue loaded <path> (<abi>)`
- **NNUE post-load verification:** `info string nnue file verified, identical to active net` / `info string nnue active <embedded>`
- **Tablebase ready:** `info string clockless TB2-6 ready (<N> signatures) from <dir>` (or `(..., verify skipped)`)
- **Opening book hit:** `info string book hit mode <mode> sharp <val> candidates <N>`
- **Root WDL:** `info string wdl WIN|DRAW|LOSS`
- **Multi-thread aggregate nodes:** `info string smp_stats agg_nodes <N> leader_nodes <M> ...` (use `agg_nodes`, not leader-only `info ... nps`, for true SMP throughput)
- **Errors:** Always prefixed with `info string error: <message>` (and fatal search/load errors return `bestmove (none)`).

---

## 3. Binary Formats & Engine Compatibility Matrix

| Artifact | Format / Magic | Compatibility (`v3.1.0`) | Notes |
|---|---|---|---|
| **NNUE Weights** (`model.mknnue`) | `MKNNUE9\0` (`520,316 B`, 921f FT=384 B=8 H1=32 H2=16) | **Embedded by default** in all `v3.1.0` binaries (`SHA-256` prefix `C3496DE6D5067ACD`). Raw asset published at tag `net-c3496de6`. | Incompatible with `v3.0.0` pin (`0D8F04A8`). Stale `model.mknnue` beside `freed.exe` is ignored when embedded net is active unless explicitly overridden. |
| **Opening Book** (`.mkbook` / `.mkbook.gz`) | JSON (`"format": "freed-doe-book-v1"`) | Compatible across `v3.0.0` and `v3.1.0`. | Optional gzip compression handled internally (`freed_inflate.c`). |
| **Clockless Tablebase** (`tbc_*.bin`) | `MKTBCL01` (`v1`, `80 B` header, `rule_flags = 0`, FNV-1a-64 verified) | Compatible across `v3.0.0` and `v3.1.0` (`Rules=invincible2`). | Files named `tbc_<bm><bk><rm><rk>.bin`; payload is LE `uint16` at `rank * 2 + (turn == BLACK)` (`0`=draw; `v>0` ends in `v-1` plies, STM wins iff `v-1` odd). All 2..6-piece canonical signatures required; optional 7p files in the same dir are probed lazily at root. |
