# Freed

> 🌐 **Language:** **🇺🇸 English** | **[🇹🇭 คู่มือภาษาไทยแบบจับมือสอน — วิธีโหลดไปเล่นทันที (README_TH.md)](README_TH.md)**

[![Freed CI](https://github.com/1112eee2/Freed/actions/workflows/ci.yml/badge.svg)](https://github.com/1112eee2/Freed/actions/workflows/ci.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Version](https://img.shields.io/badge/version-2.0.0-brightgreen.svg)](pyproject.toml)

**First strong, rules-exact open-source engine for Thai Makhos (หมากฮอสไทย / Thai checkers).**

> เอนจิ้นหมากฮอสไทย สำหรับคนไทย เพื่อคนไทย โดยคนไทย

Freed is a C17 alpha-beta engine combining an incrementally updated **U3B2 NNUE** evaluator, **Universal 6-Tier x86-64 ISA** auto-dispatch, **Persistent-Pool Lazy SMP**, and **2–6 piece endgame tablebases**. It is distributed as a command-line UCI engine (`python -m makhos uci` / `freed uci`) designed to pair with [**MakhosArena**](https://github.com/1112eee2/MakhosArena) or any compatible match manager.

## Verified V2 Benchmarks (Bare Engine — Book OFF)

| Match / Benchmark | Settings | Score (W–D–L) | Strength / Notes |
|---|---|---|---|
| **vs Invincible II** (`hosbase.com/invincible2`) | 12T / 512 MB, `60s+1s`, 100 games | **`0W – 100D – 0L`** (`0.00%` loss) | **UNDEFEATED 100/100** (Black `0–48–0`, Red `0–52–0`, median `33.35M` / peak `67.90M` NPS, avg `d46.6`) |
| **Open-Source Thai Makhos Gauntlet** (200 games) | **1T** / 128 MB, `300ms/move`, `project` | **`183W – 17D – 0L`** (`95.75%`) | **UNDEFEATED**, **`+541.1` agg. Elo**, Penta `[0, 0, 0, 17, 83]`:<br>• vs `CU_Makhos AlphaZero` (`iter_268` RTX 3060): **`44W–6D–0L`** (`+478.0 Elo`)<br>• vs `MakHosFish-E2` (C++20 `-O3 -flto`): **`45W–5D–0L`** (`+511.5 Elo`)<br>• vs `Limakhos Engine` (Rust): **`45W–5D–0L`** (`+511.5 Elo`)<br>• vs `makhos-thai-next-move` (Rust + 3–4p TB): **`49W–1D–0L`** (`+798.3 Elo`) |
| **vs Freed V1 (`v1.0.2`) Direct H2H** | 1T / 128 MB, `2s+0.05s`, `project` + TB3–6 | **`79W – 20D – 1L`** (`89.00%`) | **`+363.2 ± 68.2 Elo` over V1**, Penta `[0, 0, 1, 20, 29]` (0 lost pairs / 50) |
| **Double-Confirmation SPRT** vs `swarm/base-8` | 1T, `2s+0.05s` & `6s+0.06s`, `invincible2` | Screen `139–271–102`<br>Confirm `180–372–150` | **Screen PASS** `+25.15 ± 11.00 Elo` (`256p`)<br>**Confirm PASS** `+14.86 ± 8.77 Elo` (`351p`, **0 LL**) |

All **400 verified games** are archived in the [v2.0.0 Release](https://github.com/1112eee2/Freed/releases/tag/v2.0.0).

## Engine Architecture

- **Exact rules:** forced captures and multi-jumps, flying kings that land immediately behind the captured piece, immediate piece removal, promotion ending the turn, threefold repetition, and 80-ply no-progress draws (plus the `invincible2` clockless profile).
- **C17 search (`SpeedPackV3B` + `PersistentSmpPool`):** PVS alpha-beta, 16-byte 4-way cluster lockless TT with Windows 2 MiB Large Pages, null-move pruning + verification, log-formula LMR, singular extensions, 32-bit PEXT/Magic king rays, staged quiet TT moves, contiguous move arena, and persistent-pool Lazy SMP (**33M+ median / 67M+ peak NPS** on 12 threads).
- **NNUE (`U3B2`):** `thai-makhos-pair-921-v3` (921 sparse diagonal-pair features, `FT=256`, `H=32`, 2 output buckets, 496 KB L2-resident, PSQT linear skip, load-time Co-Activation permutation, 4-byte-chunk Sparse L1 AVX2, register-resident leaf delta eval — see [docs/NNUE.md](docs/NNUE.md)).
- **Universal 6-Tier x86-64 ISA Auto-Dispatch:** runtime CPUID detection (`makhos_cpuid`) selects the fastest safe binary (`avx512vnni` → `avxvnni` → `bmi2` [Zen 1/2 slow-PEXT guard] → `avx2` → `sse41-popcnt` → `x86-64` scalar, plus optional `znver3`); override with `--isa <tier>` or `FREED_ISA_TIER`.
- **Endgame Tablebases & C4 Endgame:** exact WDL for 3–6 pieces (4.85B positions under 80-ply rules, plus clockless 2–6 piece WDL+distance tables under `invincible2`), accelerated by the **6.05× faster C4 native endgame** with `-TbWinBand` progress ordering.
- **Hash-Bound Release Integrity:** `python -m makhos uci` resolves `config/gui_release.json` (or `--release-pointer`), verifies `makhos_cpuid` and the selected ISA binaries against SHA-256 before loading, and refuses silent fallback on checksum drift.

## Compiling

Requires **LLVM Clang 18+** (or GCC) for native C17 builds and **Python 3.11+** (standard library only for runtime and tests).

### Linux / macOS (`Makefile`)

```bash
make help                # list all targets and supported ARCH values
make build ARCH=native   # build native CLI + shared library (or x86-64, sse41-popcnt, avx2, bmi2, avxvnni, avx512vnni, znver3)
make perft verify        # verify Perft(1..10) == 861842812 + differential movegen vs makhos/core.py
make sanitize            # ASan + UBSan build and Perft(8) + NNUE scalar smoke check
make universal           # build 6-tier Universal Linux bundle via tools/build/build_universal.sh
make test                # run full Python & native unittest suite
```

### Windows (PowerShell)

```powershell
# Build a reproducible 6-tier Universal bundle (makhos_cpuid + 6 ISA tiers + C4 endgame)
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\build\build_universal.ps1 `
    -OutputDirectory build\universal -SpeedPackV3B -PersistentSmpPool -Lto

# Run unit tests and NNUE SHA header check
python -B -m unittest discover -s tests -p "test_*.py"
python -B tools/nnue2/gen_nnue_sha_header.py --check
```

## Quick Start & Downloads

> 🇹🇭 **ผู้ใช้ทั่วไป (ภาษาไทย):** อ่านวิธีดาวน์โหลดและเปิดเล่นกับบอททีละขั้นได้ที่ **[README_TH.md](README_TH.md)**

### Option 1: Play Immediately on Windows (Zero Python Required)

- **All-in-One Desktop App (`MakhosArena` + `Freed V2`):** Download **`Freed-v2.0.0-PlayNow-win-x64.zip`** from [Releases](https://github.com/1112eee2/Freed/releases/tag/v2.0.0), extract anywhere, and double-click **`MakhosArena.exe`** — Freed V2 is pre-loaded automatically as your opponent (switch sides or switch to 2-player mode from **Game → Play Mode** or the toolbar bot icon).
- **Standalone UCI Engine (`freed.exe` — Stockfish-style single binary):** Download **`Freed-v2.0.0-win-x64.zip`** — pure C17 6-tier Multi-ISA binary (`x86-64` / `SSE4.1` / `AVX2` / `BMI2` / `AVX-VNNI` / `AVX-512 VNNI`, auto-dispatched via CPUID at startup, `KERNEL32.dll` only) bundled with `model.mknnue` and `freed.exe.tune`. Auto-loads `model.mknnue` beside `freed.exe` with zero Python installation.

### Option 2: Python CLI & Developer Setup (`freed setup`)

1. Download and verify the Python runtime bundle (and optional DOE Opening Book) automatically with `freed setup`:

```bash
python -m makhos setup --all             # downloads & verifies v2.0.0 Universal bundle + Opening Book (SHA-256)
python -m makhos setup --verify          # offline SHA-256 audit of installed binaries, NNUE model, book, and TBs
python -m makhos setup --join-tb6 build  # stream-join tb6_np80.compact.bin.part1..3 and verify SHA-256
```

   Or manually download **`Freed-v2.0.0-win-x64.zip`** (standalone `freed.exe`) and **`Freed-v2.0.0-doe-opening-book.mkbook.gz`** from [Releases](https://github.com/1112eee2/Freed/releases).
2. *(Optional)* Place the 4–6 piece 80-ply tablebases in `build\` (see [Tablebases](#tablebases)).
3. Run over UCI, play in the terminal, or connect from [**MakhosArena**](https://github.com/1112eee2/MakhosArena):

```bash
python -m makhos uci                     # UCI protocol (--isa, --own-book, --rules-profile; see docs/PROTOCOL.md)
python -m makhos perft --depth 6         # reference move-generation check
python -m makhos bestmove --depth 8      # best move from startpos
python -m makhos play                    # interactive terminal play
```

Install the `freed` console script: `pip install .`, then run `freed --help` (or `freed setup --all`).

## Tablebases

| File | Size | SHA-256 |
|---|---|---|
| `tb4_np80.compact.bin` | 12.4 MB | `650B0C86…30E9` |
| `tb5_np80.compact.bin` | 279 MB | `718763FB…F4CC` |
| `tb6_np80.compact.bin` | 4.85 GB | `17A0196F…4A4F` |

Because GitHub limits release assets to 2 GiB, TB6 is split into three parts. Join and SHA-256 verify them automatically:

```bash
python -m makhos setup --join-tb6 build
```

Full hashes and generator bindings are recorded in [TABLEBASE_PROVENANCE.json](TABLEBASE_PROVENANCE.json). Tablebase results assume the 80-ply no-progress rule and ignore repetition.

## Rules

8×8 board, 32 dark squares, 8 men per side; Black moves first (shown as Red / แดง เดินก่อน in Thai GUIs). Men move and capture forward only. Captures are mandatory and must continue with the same piece, with free choice among capture chains (no maximum-capture rule). Kings fly diagonally and land on the square immediately behind a captured piece. Full specification: [RULESET.json](RULESET.json).

## Repository Layout

| Path | Contents |
|---|---|
| `native/` | C17 unity driver (`makhos_native.c`), modular core (`native/core/`: movegen, TT, HCE, search, SMP, C ABI), multi-ISA NNUE kernels, CPUID detector, Win32/POSIX sync primitives, tablebases |
| `Makefile` | POSIX / Linux / macOS build, Perft, verification, sanitizer, and Universal bundle targets |
| `makhos/` | UCI protocol, CLI, OpeningBook, hash-bound release/ISA loader, native ctypes bridge, and reference rules |
| `tests/` | Unit, parity, release, UCI, and native verification suite (source-only safe) |
| `tools/` | Reproducible Windows build orchestrator, Linux/Windows Universal bundlers, and tablebase/NNUE utilities |
| `config/`, `releases/` | Hash-bound release pointers, manifests, and promotion attestations |
| `docs/` | Architecture & engineering guides ([NNUE](docs/NNUE.md), [Protocol](docs/PROTOCOL.md), [Training](docs/TRAINING.md), [Testing & SPRT](docs/TESTING.md)) |

Research notes, experiment logs, and SPRT records live on the [`research-archive`](https://github.com/1112eee2/Freed/tree/research-archive) branch.

## License

[GPL-3.0](LICENSE) — see [AUTHORS](AUTHORS) and [CONTRIBUTING.md](CONTRIBUTING.md).

---

**ภาษาไทย:** **Freed V2** — *First Makhos-thai STRONG open source* — เอนจิ้นหมากฮอสไทยโอเพนซอร์สที่ยึดกติกาถูกต้องแม่นยำ ค้นหาด้วย C17 Alpha-Beta + Persistent-Pool Lazy SMP ประเมินกระดานด้วย NNUE (`U3B2` พร้อมระบบเลือกชุดคำสั่ง CPU อัตโนมัติ Universal 6-Tier ISA) รองรับ Opening Book, Tablebase 2–6 ตัว และใช้งานร่วมกับแอปเดสก์ท็อป [**MakhosArena**](https://github.com/1112eee2/MakhosArena) ได้ทันที  
ผ่านการทดสอบแบบ Bare Engine: **ไม่แพ้เลย 100/100 เกมกับ Invincible II**, **ชนะ 183 เสมอ 17 แพ้ 0 ใน Open-Source Gauntlet บน 1 เธรด**, และ **แข็งแกร่งกว่า Freed V1 ถึง `+363.2 Elo` (`79W–20D–1L`, 89.0%)**
