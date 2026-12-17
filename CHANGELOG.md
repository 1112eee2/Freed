# Changelog

All notable changes to **Freed** are documented here.

## [2.0.0] - 2026-12-17 — Freed V2

Major engine, NNUE, multi-ISA, protocol, and tooling release.

### Engine & Search
- **NNUE `U3B2-Gen6` (`thai-makhos-pair-921-v3`):** 921 sparse diagonal-pair features,
  `FT=256`, `H=32`, 2 piece-count buckets (`<=7` / `8..16`), 496 KB L2-resident model
  (`E4D75EA2…EFE8`), PSQT linear skip.
- **Universal 6-Tier x86-64 ISA Auto-Dispatch (`makhos_cpuid`):** automatically selects
  the fastest safe binary (`avx512vnni` -> `avxvnni` -> `bmi2` with AMD Zen 1/2 slow-PEXT
  guard -> `avx2` -> `sse41-popcnt` -> `x86-64` scalar, plus optional `znver3`), built
  deterministically with LLVM Clang 22.1.6 + ThinLTO + Fresh PGO. Override anytime with
  `--isa <tier>` or `FREED_ISA_TIER`.
- **`SpeedPackV2` + `SpeedPackV3` + `SpeedPackV3B` (100% bit-exact):**
  - Load-time Co-Activation neuron permutation + lane-folded 4-byte Sparse L1 AVX2
  - 16-YMM single-pass accumulator update & register-resident fused leaf delta evaluation
  - U3 3-mask empty-edge filter, 32-bit PEXT/Magic king rays, bitboard movegen
  - 16-byte 4-way cluster lockless TT with Windows 2 MiB Large Pages + TT cluster prefetch
  - Deferred movegen past NMP, staged quiet TT moves (`d<=2`), lazy tie-preserving picker,
    contiguous `move_arena`, and 6-flag `QsearchFast`
- **`PersistentSmpPool` Lazy SMP + SMP-only Safeguards:** persistent worker thread pool
  with 64-byte aligned `NativeLazySmpHandle`, SMP-only `FrontierVote` and `NmpTaintVerify`
  (0% overhead on 1T), scaling to **33.35M median / 67.90M peak NPS** on 12 threads.
- **SmartTime v2:** front-loaded middlegame clock allocation + next-iteration abort prediction.
- **C4 Native Endgame Overhaul:** `-O3 -flto=thin + FAST_AVX2 + SPARSE_L1` (**+505% / 6.05× NPS**),
  plus TB4–6 win progress ordering fix for `-TbWinBand`.
- **Clockless TB2–6 Support:** full support for `invincible2` clockless rules and WDL+distance tables.

### Protocol, Replay, Book & GUI
- **Official Thai Makhos PDN/PGN Codec (`makhos/pdn.py`):** parser, serializer, match
  summarizer, companion `.pgn` export on game save, `/api/pgn/parse` and `/api/game/export-pgn`,
  and interactive multi-game replay viewer + scoreboard in the Web GUI.
- **Per-Ply Game Autosave:** prevents losing in-progress browser games.
- **DOE Opening Book V2 Support (`makhos/opening_book.py`):** safe / sharp / sharp-varied
  selection with `min_safe_cp` floor and `require_expanded=True` frontier safety (default OFF).
- **UCI CLI Enhancements:** `--isa`, `--own-book`, `--book-mode`, `--book-seed`,
  `--no-learned-losses`, `--rules-profile`, and `OwnBook` preservation across `ucinewgame`.
- **Cross-Platform & Code Hardening (Tech Debt Phases 1–2):** eliminated DLL `exit()` calls,
  `_Thread_local` NNUE errors, `makhos_os_sync.h` (Win32 + POSIX SMP/Pool), strict-aliasing-free
  `union NativeTTEntry`, heap-allocated search context, `tools/build/build_universal.sh`,
  GitHub Actions CI (`.github/workflows/ci.yml`), and companion desktop GUI
  [**MakhosArena**](https://github.com/1112eee2/MakhosArena).

### Verified Results (Bare — Book OFF, Learned Losses OFF)
- **vs Invincible II (12T/512MB, `60s+1s`):** **100/100 undefeated (`0W–100D–0L`)**
- **Open-Source Thai Makhos Gauntlet (1T/128MB, `300ms/move`, 200 games):**
  **`183W–17D–0L` (`95.75%`, `+541.1` agg. Elo)**
- **vs Freed V1 (`v1.0.2`) Direct H2H (1T/128MB, `2s+0.05s`, `project` + TB3–6, 100 games):**
  **`79W–20D–1L` (`89.00%`, `+363.2 ± 68.2 Elo`, Penta `[0,0,1,20,29]`, 0 lost pairs)**
- **Double-Confirmation SPRT vs `swarm/base-8`:** Screen PASS `+25.15 ± 11.00 Elo` (`256p`),
  Confirm PASS `+14.86 ± 8.77 Elo` (`351p`, 0 LL).

## [1.0.2] - 2026-10-17

- First mover displayed as Red (แดง เดินก่อน) and second mover as Black.
- Free numeric Threads (1–12) and Hash (4–1024 MB) entry in the Web GUI.

## [1.0.0] - 2026-10-16

- Initial public release of Freed V1 (`nnue-v1-20260908`, `thai-makhos-shared-137-v1`, TB3–6).
