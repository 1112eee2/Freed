# Freed

> 🌐 **Language:** **🇺🇸 English** | **[🇹🇭 คู่มือภาษาไทยแบบจับมือสอน — วิธีโหลดไปเล่นทันที (README_TH.md)](README_TH.md)**

[![Freed CI](https://github.com/1112eee2/Freed/actions/workflows/ci.yml/badge.svg)](https://github.com/1112eee2/Freed/actions/workflows/ci.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Version](https://img.shields.io/badge/version-3.0.0-brightgreen.svg)](CHANGELOG.md)

**First strong, rules-exact open-source engine for Thai Makhos (หมากฮอสไทย / Thai checkers).**

> เอนจิ้นหมากฮอสไทย สำหรับคนไทย เพื่อคนไทย โดยคนไทย

Freed V3 is a **pure C17** standalone alpha-beta engine (`freed` / `freed.exe`, zero Python dependency, `KERNEL32.dll`-only on Windows) combining an incrementally updated **MKNNUE9 (`B=8`, `FT=384`)** neural evaluator, **Multi-ISA auto-dispatch** (6 x86-64 tiers + 2 ARM64 Apple Silicon / Linux tiers), **`LAZY_SMP_V3`** persistent-pool multi-threading, and optional **clockless 2–6 piece endgame tablebases**. Designed to pair with [**MakhosArena**](https://github.com/1112eee2/MakhosArena) or any UCI-compatible match manager.

## Verified V3.0.0 Benchmarks (Bare Engine — Book OFF)

| Match / Benchmark | Settings | Score (W–D–L) | Strength / Notes |
|---|---|---|---|
| **vs Freed V2 (`v2.0.0`) — Sealed Proof (TB2–6)**\* | 1T / 64 MB, `6s+0.06s`, `invincible2`, 8,000 games | **`1,462W – 5,928D – 610L`** (`+852` net, `55.33%`) | **`+99.76 ± 7.61 nElo`** (`+37.14 ± 2.86 Elo`, `LLR +57.15`), Penta **`[0, 185, 2808, 977, 30]`** (**`0 LL` vs `30 WW`**) |
| **vs Freed V2 (`v2.0.0`) — Standalone No-TB Proof** | 1T / 64 MB, `0.8s+0.02s`, `project` (no TB), 1,000 games | **`257W – 641D – 102L`** (`+155` net, `57.75%`) | **`+105.0 ± 21.5 nElo`** (`+54.3 ± 11.3 Elo`, `95% LB +43.0`), Penta **`[4, 44, 267, 163, 22]`** (`22 WW` vs `4 LL`) |
| **vs Future** (`hosbase.com`) | 12T / 512 MB, **`15s+0.3s`** (`4×` faster than V2's `60s+1s`), 100 games | **`0W – 100D – 0L`** (`0.00%` loss) | **UNDEFEATED 100/100** (Black `0–48–0`, Red `0–52–0`, TB2–6) |
| **Open-Source Thai Makhos Gauntlet** (200 games, **No TB**) | **1T** / 128 MB, `300ms/move`, `project`, zero TB | **`192W – 7D – 1L`** (`97.75%`) | **`+655.3` agg. Elo**, Penta **`[0, 0, 2, 5, 93]`** (`93 WW`, `0` lost pairs, `0/0/0` illegal/TO/crash):<br>• vs `CU_Makhos AlphaZero` (RTX 3060): **`49W–1D–0L`** (`99.0%`)<br>• vs `MakHosFish-E2` (C++20 `-O3 -flto`): **`47W–3D–0L`** (`97.0%`)<br>• vs `Limakhos Engine` (Rust): **`47W–2D–1L`** (`96.0%`)<br>• vs `makhos-thai-next-move` (Rust + 3–4p TB): **`49W–1D–0L`** (`99.0%`) |
| **12T Multi-Threaded Validation** vs Freed V2 | 12T / 512 MB, `2s+0.05s` H2H (200g) & Unseen Cold Exam (78 trials) | H2H **`25W – 161D – 14L`**<br>Unseen Exam **`78/78`** | **H2H `+55.41 ± 48.15 nElo`** (`0` overruns)<br>**Unseen Exam `100.0%`** (`+7.35 ply` deeper avg than V2; Standard Exam **`77/78`**) |

\* *The 8,000-game TB2–6 Sealed Proof ran on parent model `D7A41809…3C17`; shipped model `0D8F04A8…E024` hydrates only untrained `<= 6p` Bucket 0 and `project` clock rows `129..136`, verified `0/100` diffs across `2,782,840` nodes on `invincible2` + TB2–6.*

## Quick Start & Downloads

> 🇹🇭 **ผู้ใช้ทั่วไป (ภาษาไทย):** อ่านวิธีดาวน์โหลดและเปิดเล่นกับบอททีละขั้นได้ที่ **[README_TH.md](README_TH.md)**

- **Windows All-in-One Desktop App (`MakhosArena` + `Freed V3`):** Download **`Freed-v3.0.0-PlayNow-win-x64.zip`** from [Releases](https://github.com/1112eee2/Freed/releases/tag/v3.0.0), extract anywhere, and double-click **`MakhosArena.exe`** — Freed V3 is pre-configured automatically (zero Python required).
- **Standalone UCI Engine (`freed` / `freed.exe`):**
  - Windows x64: **`Freed-v3.0.0-win-x64.zip`** (`freed.exe` + `model.mknnue`)
  - macOS Apple Silicon (ARM64): **`Freed-v3.0.0-macos-arm64.tar.gz`** (`freed` + `model.mknnue`)
  - Linux x64: **`Freed-v3.0.0-linux-x64.tar.gz`** (`freed` + `model.mknnue`)

Each standalone archive auto-loads `model.mknnue` beside the executable (even when launched from another working directory or Unicode path) and verifies its pinned SHA-256 (`0D8F04A8…E024`) before searching.

## Engine Architecture

- **Exact rules:** forced captures and multi-jumps, flying kings that land immediately behind the captured piece, immediate piece removal, promotion ending the turn, threefold repetition, and 80-ply no-progress draws (`project` profile) plus the clockless `invincible2` profile. Full specification: [RULESET.json](RULESET.json).
- **MKNNUE9 (`B=8`, `FT=384`, `H1=32`, `H2=16`, `508.1 KB` L2-fit):** `thai-makhos-pair-921-v3` (137 base `int16` + 784 diagonal-pair `int8` hybrid feature transformer, 8 piece/king buckets, CReLU+SCReLU dual skip head, PSQT linear skip, load-time Co-Activation neuron permutation, 4-byte-chunk Sparse L1 SIMD, and register-resident leaf delta eval via `SpeedPackV4-NNUE`).
- **C17 Search (`C3 + C6d` + `NULL_VERIFY_V2` + `LAZY_SMP_V3`):** PVS alpha-beta, 16-byte 4-way cluster lockless TT with 2 MiB Large Pages, null-move pruning with `NULL_VERIFY_V2` verification, baked `75/223` log-formula LMR, singular extensions, 32-bit PEXT/Magic king rays, staged quiet TT moves, contiguous move arena, and `LAZY_SMP_V3` persistent worker pool (1T warmup + pre-zero frontier vote). All champion search parameters are compiled directly via `native/freed_config.h` (no external `.tune` file required).
- **Multi-ISA Auto-Dispatch (Single Binary):** runtime CPU feature detection selects the fastest safe tier automatically:
  - **x86-64 (6 tiers):** `avx512vnni` → `avxvnni` → `bmi2` (with AMD Zen 1/2 slow-PEXT guard) → `avx2` → `sse41-popcnt` → `x86-64` scalar
  - **ARM64 (2 tiers):** `arm64-dotprod` → `arm64-neon`

## Compiling from Source

Requires **LLVM Clang 18+** (or GCC on Linux). Zero external libraries or Python required to build or run `freed`.

### Linux / macOS (`Makefile`)

```bash
make net                   # download & SHA-256 verify pinned MKNNUE9 model.mknnue
make standalone            # build multi-ISA standalone binary -> build/freed
make profile-build         # build PGO-optimized multi-ISA binary (uses model.mknnue)
make bench                 # run locked 8-position benchmark (default depth 16)
make perft                 # verify Perft(1..10) == 861842812
make test-movegen          # verify LMR 75/223, 256 golden positions & 1M diff movegen
make nnue-parity           # verify 0-drift scalar-vs-SIMD parity across all ISA tiers
make sanitize              # ASan + UBSan on MKNNUE9 search, PARITY_GUARD & 4T SMP
make tsan                  # ThreadSanitizer on 4T Lazy SMP V3 + MKNNUE9
```

### Windows (PowerShell + LLVM Clang)

```powershell
# Download pinned MKNNUE9 model.mknnue and verify SHA-256 == 0d8f04a8...e024
Invoke-WebRequest -Uri https://github.com/1112eee2/Freed/releases/download/net-0d8f04a8/model.mknnue -OutFile .\model.mknnue
(Get-FileHash -Algorithm SHA256 .\model.mknnue).Hash

# Build 6-tier Multi-ISA ThinLTO + Per-Tier PGO freed.exe
.\build.ps1 -OutputDir build\standalone -Lto -Pgo -PgoModel .\model.mknnue -PgoDepth 18

# Quick non-PGO build
.\build.ps1 -OutputDir build\standalone -Lto
```

## CLI & UCI Reference

```bash
freed --version                 # print version, active ISA tier, config & model pin
freed bench [DEPTH]             # locked 8-position benchmark (default depth 16)
freed perft 10                  # verify Perft(1..10) == 861842812
freed uci                       # run UCI loop (default command)
```

| CLI Flag | Description |
|---|---|
| `--isa TIER` | Override auto-dispatch (`auto`, `x86-64`, `sse41-popcnt`, `avx2`, `bmi2`, `avxvnni`, `avx512vnni`, `arm64-neon`, `arm64-dotprod`) |
| `--nnue-model PATH` | Path to SHA-256-verified `.mknnue` file (auto-loads `model.mknnue` beside `freed` if omitted) |
| `--book PATH` | Optional DOE opening book (`.mkbook` or `.mkbook.gz`) |
| `--rules PROFILE` | `project` (default, 80-ply + 3-fold) or `invincible2` (clockless) |
| `--tb-dir DIR` | Optional clockless 2–6 piece tablebase directory (active under `invincible2`) |

| UCI Option | Type / Range | Default | Description |
|---|---|---|---|
| `Threads` | spin `1..max(12, cpu_count)` | `1` | Worker threads (`PersistentSmpPool` Lazy SMP V3 when `> 1`) |
| `Hash` | spin `4..1024` | `64` | Transposition table size in MiB |
| `Rules` | string `project \| invincible2` | `project` | Draw/clock rule profile |
| `OwnBook` | check | `false` | Enable opening book lookup when a book is loaded |
| `BookFile` / `BookPath` | string | `<empty>` | Load `.mkbook` or `.mkbook.gz` opening book |
| `BookMode` | string `safe \| sharp \| sharp-varied` | `sharp-varied` | Book move selection mode |
| `BookSeed` | spin `0..2147483647` | `0` | Deterministic PRNG seed for `sharp-varied` (`0` = random) |
| `NnueFile` | string | `<empty>` | Path to pinned `.mknnue` weights |
| `ClocklessTbDir` | string | `<empty>` | Clockless TB2–6 directory for `invincible2` |

## Repository Layout

| Path | Contents |
|---|---|
| `native/` | Pure C17 engine (`makhos_native.c`, `freed_config.h`, `freed_v3_model_pin.h`, multi-ISA dispatch, standalone UCI/book/inflate, MKNNUE9 scalar/AVX2/VNNI/NEON kernels, CPUID, Win32/POSIX sync, clockless TB2–6 probe) |
| `native/core/` | Modular engine core (reference & fast movegen, lockless 4-way TT, HCE, PVS search, `LAZY_SMP_V3` persistent pool, C ABI) |
| `tests/` | Pure-C17 differential movegen (`1M` pos + `256` golden + LMR `75/223`), 6-tier x86-64 / 2-tier ARM64 SIMD parity, `PARITY_GUARD=1` 1T/4T + sanitizer harness, and standalone UCI/CLI smoke tests |
| `Makefile` / `build.ps1` | Reproducible Linux/macOS and Windows Clang ThinLTO + per-tier PGO builders |
| `RULESET.json` | Canonical Thai Makhos rules contract (SHA-256 verified in CI) |

## License

[GPL-3.0](LICENSE) — see [AUTHORS](AUTHORS).

---

**ภาษาไทย:** **Freed V3** — *First Makhos-thai STRONG open source* — เอนจิ้นหมากฮอสไทยโอเพนซอร์สภาษา C17 แท้ (ไม่ต้องใช้ Python) ประเมินกระดานด้วย **MKNNUE9 (`B=8`, `FT=384`, `508 KB` L2-fit)** + เลือกชุดคำสั่ง CPU อัตโนมัติ (6 ระดับ x86-64 และ 2 ระดับ ARM64 Apple Silicon) + **`LAZY_SMP_V3`** ใช้งานร่วมกับ [**MakhosArena**](https://github.com/1112eee2/MakhosArena) ได้ทันที  
ผลการทดสอบแบบ Bare Engine (ปิดตำราเปิด): **แข็งแกร่งกว่า Freed V2 ถึง `+99.76 nElo` (`8,000` เกมบน TB2–6) และ `+105.0 nElo` (`1,000` เกมแบบไม่มี TB)**, **ไม่แพ้เลย `100/100` เกมกับ Future (`hosbase.com`) ที่เวลา `15s+0.3s`**, และ **ชนะ `192` เสมอ `7` แพ้ `1` (`97.75%`, `+655.3 Elo`) ใน Open-Source Gauntlet 200 เกมแบบไม่มี TB บน 1 เธรด**
