# Changelog

All notable changes to **Freed** are documented here.

## [3.1.0] - 2026-12-31 — Freed V3.1

Major NNUE distillation + no-TB endgame overhaul, search/time-management upgrade, single-file embedded NNUE, and 5-platform ARM64/x64 release.

### NNUE & Endgame Strength (`V4_b18_s1_b0master`, `MKNNUE9 B=8 FT=384`)
- **Triple-FT512 Distilled Net on 49.46M Positions:** distilled a 3-teacher `FT=512` ensemble trained on 49.46M positions (including 6.0M fresh Gen-17 natural-draw games) back into the L2-resident `520,316 B` `921f FT=384` architecture (`model_pin=C3496DE6D5067ACD`, `0` NPS penalty, `0/69,632` 5-ISA parity drift).
- **Eliminated V3.0.0's No-TB Endgame Weakness:**
  - Surgical clock hydration on rows `129..136` (`0`-bit drift on `clk0`) for `project` `80-ply` rules.
  - Dedicated **Bucket-0 (`2–6` pieces) no-TB specialist head** trained on `600,000` real `2–6p` `project`-rules positions (`85.1% clk>0`, offline TB2–6 draw anchoring to `0 cp` + smooth progress-aware `search_cp`/`outcome` blend for wins/losses) with `0/870,645` integer diffs on `B1..B7` (`7–16p`).
  - Result vs V3.0.0 without tablebases (`project`, 800 games): **`+40.13 ± 10.24 Elo`** (`+95.23 nElo`, `79.87%` decisive pair win rate, `0` forfeits).

### Search, Time Management & SMP
- **Search & Speed Pack:** SPSA-60K pruning margins (`LMR 77/208 x100`, `RFP 131`, `NMP div 129`, `ProbCut 149`, `Razor 175`), 14-bit NNUE evaluation memoization, capture-chain delta folding, all-depth staged quiet TT-move decoding, aspiration window `50`, and max search depth lifted from `64` to `90` (`+10.9%` to `+21.3%` faster live NPS vs V3.0.0 at `3868f65`).
- **Bit-Exact Hot-Path Cleanup & Hygiene (`eb0e682`, `88c23d4`, `4677474`):** compact 11-bit quiet killers & deferred quiet child creation, paired H2 lane broadcasts, lazy LMR threat/capture probes (all verified node- and score-identical at `bench 16 = 1,194,865` and `bench 20 = 4,444,180`), mechanical strip of dead legacy `NNUE_V1..V8` branches (`13/13` TUs token-identical via `-E -P`), and automated `make check-pins` CI contract verification.
- **`ET2K` Time Management & Clock Guard:** TB-gated clockless time allocation (`invincible2` + TB2–6), 1,024-node helper-thread deadline polling (slashing 12T time overshoot), 1 ms zero-clock clamp, and shared `MAKHOS_MAX_SEARCH_TIME_MS = 3,600,000` clamp for multi-hour clocks.
- **Aggregate SMP Telemetry:** `info string smp_stats agg_nodes ... leader_nodes ...` for accurate multi-thread NPS reporting.

### Single-File Embedded Net, 5-Platform ARM64 & Integrator Contract
- **Embedded Default NNUE (Stockfish `EvalFile` style):** single non-LTO host `.incbin` object (`+520 KB`, 1 copy across all ISA tiers, 0 static constructors) across ELF, Mach-O, and COFF. Copy `freed` / `freed.exe` alone into any GUI and play immediately; stale adjacent `model.mknnue` files are safely ignored while explicit `--nnue-model` / `NnueFile` overrides remain SHA-256 verified and fail closed.
- **Linux ARM64 & Windows ARM64 Support:** added Windows ARM64 `IsProcessorFeaturePresent(PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE)` DotProd dispatch, `build.ps1 -Arch auto|x64|arm64` with PE `0xAA64` validation, and native `ubuntu-24.04-arm` + `windows-11-arm` jobs in CI and Release workflows.
- **External Integrator Contract:** added 1-page [docs/INTERFACE.md](docs/INTERFACE.md) documenting `1..32` notation, UCI options, stable `info string` lines, and `MKNNUE9` / `.mkbook.gz` / `MKTBCL01` binary compatibility.

### Verified V3.1.0 Results vs Published V3.0.0 (`accept_2000`, Single-File Embedded, Book OFF)
- **Standalone No-TB (`project`, `1T 1s+0.05s`, 800 games):** **`171W–550D–79L`**, **`+40.13 ± 10.24 Elo`** (`+95.23 ± 24.08 nElo`, Penta `[1, 29, 250, 117, 3]`, `0/0` forfeits, `+21.30%` NPS).
- **Ultra-Short Blitz (`invincible2` + TB2–6, `1T 1s+0.05s`, 3,000 games):** **`469W–2,271D–260L`**, **`+24.24 ± 4.41 Elo`** (forfeit-free `1,481p`: **`+25.62 ± 4.35 Elo`**, `+73.98 nElo`, Penta `[0, 83, 1098, 299, 1]`, **`0 LL`**, `+12.57%` NPS).
- **1T Standard (`invincible2` + TB2–6, `1T 6s+0.06s`, 3,000 games):** **`403W–2,382D–215L`**, **`+21.80 ± 3.62 Elo`** (forfeit-free `1,493p`: **`+22.14 ± 3.58 Elo`**, `+77.37 nElo`, `LLR +30.18`, Penta `[0, 37, 1231, 223, 2]`, **`0 LL`**, `6.08×`, `+10.93%` NPS).
- **12T Multi-Thread (`invincible2` + TB2–6, `12T 6s+0.06s`, Hash `512 MiB`, 2,000 games):** **`180W–1,697D–123L`**, **`+9.90 ± 3.30 Elo`** (forfeit-free `997p`: **`+9.93 ± 3.27 Elo`**, **`+46.30 ± 15.25 nElo`**, `LLR +11.58`, Penta `[0, 19, 902, 76, 0]`, **`0 LL`**, `4.00×`, `+12.84%` leader NPS).
- **Per-ISA 1T Median NPS (measured at `3868f65`, `bench 20`, 7 rotated rounds, Ryzen 5 5600H / Win11 / Clang 22.1.6, `bench 16 = 1,194,865` invariant):** `x86-64` `763k` (`1.00×`), `sse41-popcnt` `4.15M` (`5.44×`), `avx2` `5.21M` (`6.83×`), `bmi2` `5.20M` (`6.82×`); `12T` aggregate `36.31M` NPS (`avxvnni`/`avx512vnni` compile-only verified).

## [3.0.0] - 2026-12-25 — Freed V3

Major NNUE architecture, search, Lazy SMP, pure-C17 standalone, and cross-platform release.

### NNUE & Evaluation (`MKNNUE9` + `SpeedPackV4-NNUE`)
- **MKNNUE9 Hybrid Architecture (`B=8`, `FT=384`, `H1=32`, `H2=16`, `508.1 KB` L2-fit):**
  upgraded from V2's `U3B2` (`B=2`, `FT=256`) to a 137-base `int16` + 784-pair `int8`
  hybrid feature transformer with 8 piece/king output buckets, dual CReLU+SCReLU skip
  layer, PSQT linear skip, and `cp_scale = 285` (`model.mknnue` SHA-256 `0D8F04A8…E024`).
- **`SpeedPackV4-NNUE`:** compact hot-weight layout (`508.1 KB` L2-resident), SIMD
  kernels across all 6 x86-64 tiers (`x86-64`, `sse41-popcnt`, `avx2`, `bmi2`,
  `avxvnni`, `avx512vnni`) and 2 ARM64 tiers (`arm64-neon`, `arm64-dotprod`) with
  0-drift scalar parity verified across host-supported tiers.
- **No-TB Endgame & Clock-Row Integrity:** hydrated untrained `<= 6p` Bucket 0 from
  Bucket 3 and pinned clock rows `129..136` to trained clock-0 row `128`, delivering
  `99.67%` draw-holding and `97.67%` win-conversion on unseen `<= 6p` TB-oracle
  endgames with 0-node drift under `invincible2` + TB2–6.

### Search & Multi-Threading
- **`C3 + C6d` Search & LMR Overhaul:** baked `75/223` log-formula LMR table
  (`2,048/2,048` exact), tuned `NMP=5`, `RFP=130`, and zero external `.tune` file
  dependency via single-source `native/freed_config.h`.
- **`NULL_VERIFY_V2`:** sharper null-move verification (`-12.36%` nodes on `BENCH_D20`,
  `+6.11 nElo` across 4,000 paired games).
- **`LAZY_SMP_V3`:** 1T warmup + pre-zero frontier vote on persistent worker pool
  (`0` 1T drift, `+7.35 ply` deeper average search than V2 at 12T, `0` time overruns).

### Pure-C17 Standalone Architecture & Cross-Platform Cleanup
- **Stockfish-Grade Pure-C17 Repository:** removed legacy Python wrapper, duplicate C
  build paths, and dead experimental flags; single-binary `freed` / `freed.exe`
  (`KERNEL32.dll`-only on Windows) with baseline-safe CPUID/XGETBV + Zen 1/2 slow-PEXT
  dispatch, UTF-8 Windows path handling (`GetCommandLineW` / `_wfopen_s`),
  executable-relative `model.mknnue` auto-load, and explicit 4 MiB worker stacks on
  both Windows and POSIX/macOS Apple Silicon.
- **Reproducible Builders & 4-Job CI:** unified `Makefile` (Linux x64 + macOS ARM64,
  per-tier isolated PGO, 6-tier x86-64 / 2-tier ARM64 compilation + host-supported
  runtime SIMD parity, ASan/UBSan, 4T TSan) and Windows `build.ps1` (Clang ThinLTO +
  per-tier PGO).

### Verified V3.0.0 Results (Bare Engine — Book OFF)
- **vs Freed V2 (`v2.0.0`) Sealed Proof (1T/64MB, `6s+0.06s`, `invincible2` + TB2–6, 8,000 games, parent `D7A41809`, verified `0/100` diffs vs shipped `0D8F04A8`):**
  **`1,462W–5,928D–610L`** (`+852` net, `55.33%`, **`+99.76 ± 7.61 nElo`**, `+37.14 ± 2.86 Elo`,
  `LLR +57.15`, Penta `[0, 185, 2808, 977, 30]`, **`0 LL` vs `30 WW`**).
- **vs Freed V2 (`v2.0.0`) No-TB Proof (1T/64MB, `0.8s+0.02s`, `project`, zero TB, 1,000 games):**
  **`257W–641D–102L`** (`+155` net, `57.75%`, **`+105.0 ± 21.5 nElo`**, `+54.3 ± 11.3 Elo`,
  `95% LB +43.0`, Penta `[4, 44, 267, 163, 22]`).
- **vs Future (`hosbase.com`, 12T/512MB, `15s+0.3s`, TB2–6, 100 games — final release benchmarked against HosBase):**
  **100/100 undefeated (`0W–100D–0L`)** — Black `0–48–0`, Red `0–52–0`.
- **12T Multi-Threaded Validation:** 12T H2H vs V2 (`2s+0.05s`, 200g) **`+55.41 ± 48.15 nElo`**
  (`25W–161D–14L`, `0` overruns); Unseen 12T Cold Exam **`78/78` (`100.0%`, `+7.35 ply` deeper)**;
  Standard 12T Cold Exam **`77/78` (`98.72%`)**.

## [2.0.0] - 2026-12-17 — Freed V2

Major engine, NNUE, multi-ISA, protocol, and tooling release.

### Engine & Search
- **NNUE `U3B2-Gen6` (`thai-makhos-pair-921-v3`):** 921 sparse diagonal-pair features,
  `FT=256`, `H=32`, 2 piece-count buckets (`<=7` / `8..16`), 496 KB L2-resident model
  (`E4D75EA2…EFE8`), PSQT linear skip.
- **Universal 6-Tier x86-64 ISA Auto-Dispatch (`makhos_cpuid`):** automatically selects
  the fastest safe binary (`avx512vnni` -> `avxvnni` -> `bmi2` with AMD Zen 1/2 slow-PEXT
  guard -> `avx2` -> `sse41-popcnt` -> `x86-64` scalar, plus optional `znver3`).
- **`SpeedPackV2` + `SpeedPackV3` + `SpeedPackV3B` (100% bit-exact)** and
  **`PersistentSmpPool` Lazy SMP** scaling to 33.35M median / 67.90M peak NPS on 12 threads.
- **Clockless TB2–6 Support:** full support for `invincible2` clockless rules and WDL+distance tables.

### Verified V2.0.0 Results (Bare — Book OFF)
- **vs Invincible II (12T/512MB, `60s+1s`):** **100/100 undefeated (`0W–100D–0L`)**
- **vs Freed V1 (`v1.0.2`) Direct H2H (1T/128MB, `2s+0.05s`, 100 games):**
  **`79W–20D–1L` (`89.00%`, `+363.2 ± 68.2 Elo`, Penta `[0,0,1,20,29]`, 0 lost pairs)**

## [1.0.2] - 2026-10-17

- First mover displayed as Red (แดง เดินก่อน) and second mover as Black.
- Free numeric Threads (1–12) and Hash (4–1024 MB) entry in the Web GUI.

## [1.0.0] - 2026-10-16

- Initial public release of Freed V1 (`nnue-v1-20260908`, `thai-makhos-shared-137-v1`, TB3–6).
