# Changelog

All notable changes to **Freed** are documented here.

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
  0-drift scalar parity verified across every tier.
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
  dispatch, UTF-8 Windows path handling (`GetModuleFileNameW` / `_wfopen_s`),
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
- **vs Future (`hosbase.com`, 12T/512MB, `15s+0.3s`, TB2–6, 100 games):**
  **100/100 undefeated (`0W–100D–0L`)** — Black `0–48–0`, Red `0–52–0`.
- **Open-Source Thai Makhos Gauntlet (1T/128MB, `300ms/move`, `project`, zero TB, 200 games):**
  **`192W–7D–1L`** (`97.75%`, **`+655.3` agg. Elo**, Penta `[0, 0, 2, 5, 93]`, `0` lost pairs,
  `0/0/0` illegal/TO/crash): AlphaZero `49–1–0`, MakHosFish-E2 `47–3–0`, Limakhos `47–2–1`,
  next-move `49–1–0`.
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
- **Open-Source Thai Makhos Gauntlet (1T/128MB, `300ms/move`, +TB4–6, 200 games):**
  **`183W–17D–0L` (`95.75%`, `+541.1` agg. Elo)**
- **vs Freed V1 (`v1.0.2`) Direct H2H (1T/128MB, `2s+0.05s`, 100 games):**
  **`79W–20D–1L` (`89.00%`, `+363.2 ± 68.2 Elo`, Penta `[0,0,1,20,29]`, 0 lost pairs)**

## [1.0.2] - 2026-10-17

- First mover displayed as Red (แดง เดินก่อน) and second mover as Black.
- Free numeric Threads (1–12) and Hash (4–1024 MB) entry in the Web GUI.

## [1.0.0] - 2026-10-16

- Initial public release of Freed V1 (`nnue-v1-20260908`, `thai-makhos-shared-137-v1`, TB3–6).
