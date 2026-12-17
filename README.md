# Freed

[![Freed CI](https://github.com/1112eee2/Freed/actions/workflows/ci.yml/badge.svg)](https://github.com/1112eee2/Freed/actions/workflows/ci.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Version](https://img.shields.io/badge/version-2.0.0-brightgreen.svg)](pyproject.toml)

### **First Makhos-thai STRONG open source**

> เอนจิ้นหมากฮอสไทย สำหรับคนไทย เพื่อคนไทย โดยคนไทย

**Freed** is the first strong, rules-exact, open-source engine for **Thai Makhos** (หมากฮอสไทย, Thai checkers) — engineered in C17 + AVX2/Universal Multi-ISA NNUE + Persistent-Pool Lazy SMP + 2–6 piece endgame tablebases.

## Verified V2 Benchmarks (Bare Engine — Book OFF, Learned Losses OFF)

| Match / Benchmark | Settings | Score (W–D–L) | Strength / Notes |
|---|---|---|---|
| **vs Invincible II** (`hosbase.com/invincible2`) | 12T / 512 MB, `60s+1s`, 100 games | **`0W – 100D – 0L`** (`0.00%` loss) | **UNDEFEATED 100/100** (Black `0–48–0`, Red `0–52–0`, median `33.35M` / peak `67.90M` NPS, avg `d46.6`) |
| **Open-Source Thai Makhos Gauntlet** (200 games) | **1T** / 128 MB, `300ms/move`, `project` | **`183W – 17D – 0L`** (`95.75%`) | **UNDEFEATED**, **`+541.1` agg. Elo**, Penta `[0, 0, 0, 17, 83]`:<br>• vs `CU_Makhos AlphaZero` (`iter_268` RTX 3060): **`44W–6D–0L`** (`+478.0 Elo`)<br>• vs `MakHosFish-E2` (C++20 `-O3 -flto`): **`45W–5D–0L`** (`+511.5 Elo`)<br>• vs `Limakhos Engine` (Rust): **`45W–5D–0L`** (`+511.5 Elo`)<br>• vs `makhos-thai-next-move` (Rust + 3–4p TB): **`49W–1D–0L`** (`+798.3 Elo`) |
| **vs Freed V1 (`v1.0.2`) Direct H2H** | 1T / 128 MB, `2s+0.05s`, `project` + TB3–6 | **`79W – 20D – 1L`** (`89.00%`) | **`+363.2 ± 68.2 Elo` over V1**, Penta `[0, 0, 1, 20, 29]` (0 lost pairs / 50) |
| **Double-Confirmation SPRT** vs `swarm/base-8` | 1T, `2s+0.05s` & `6s+0.06s`, `invincible2` | Screen `139–271–102`<br>Confirm `180–372–150` | **Screen PASS** `+25.15 ± 11.00 Elo` (`256p`)<br>**Confirm PASS** `+14.86 ± 8.77 Elo` (`351p`, **0 LL**) |

All **400 verified games** (100g vs Invincible II, 200g Open-Source Gauntlet, 100g V2 vs V1) are attached as reproducible PDN/PGN archives in the [v2.0.0 Release](https://github.com/1112eee2/Freed/releases/tag/v2.0.0).

## Highlights

- **Exact rules:** forced captures and multi-jumps, flying kings that must land right
  behind the captured piece, immediate piece removal, promotion that ends the move,
  and draws by threefold repetition or 80 plies without progress (plus the `invincible2`
  clockless profile)
- **Native search (`SpeedPackV3B` + `PersistentSmpPool`):** C17 alpha-beta (PVS, 16-byte
  4-way cluster lockless TT with Windows 2 MiB Large Pages, null-move pruning + verification,
  log-formula LMR, singular extensions, 32-bit PEXT/Magic king rays, staged quiet TT moves,
  contiguous move arena, quiescence on forced captures) with persistent-pool Lazy SMP
  scaling to **33M+ median / 67M+ peak NPS** on 12 threads
- **NNUE evaluation (`U3B2`):** incrementally updated `thai-makhos-pair-921-v3` network
  (921 sparse diagonal-pair features, `FT=256`, `H=32`, 2 output buckets `<=7` / `8..16`,
  496 KB L2-resident, PSQT linear skip, load-time Co-Activation neuron permutation,
  4-byte-chunk Sparse L1 AVX2, register-resident leaf delta eval; [architecture & quantization](docs/NNUE.md))
- **Universal 6-Tier x86-64 ISA Auto-Dispatch:** automatically selects the fastest
  CPU-safe binary at startup via `makhos_cpuid` (`avx512vnni` -> `avxvnni` -> `bmi2`
  [guarded against AMD Zen 1/2 slow PEXT] -> `avx2` -> `sse41-popcnt` -> `x86-64` scalar,
  plus optional `znver3`), compiled deterministically with LLVM Clang 22 + ThinLTO + PGO;
  override anytime with `--isa <tier>` or `FREED_ISA_TIER`
- **Endgame tablebases & C4 Endgame:** exact win/draw/loss for every position with 3–6 pieces
  (4.85 billion positions under the 80-ply rule, plus clockless 2–6 piece WDL+distance tables
  under `invincible2`), accelerated by the overhauled **6.05× faster C4 native endgame**
  with `-TbWinBand` progress ordering
- **Official Thai Makhos PDN/PGN & Opening Book:** full PDN/PGN game export, Web GUI
  multi-game replay viewer, optional DOE Opening Book V2 (`6,000` positions, default OFF),
  and UCI-style text protocol (`python -m makhos uci`; [protocol](docs/PROTOCOL.md))
- **Desktop GUI (`MakhosArena`):** for an Arena-style standalone desktop GUI with engine
  tournaments, multi-engine UCI management, and game analysis, see our companion project
  [**MakhosArena**](https://github.com/1112eee2/MakhosArena)

## Quick start (Windows V2 Universal Release)

1. Download **`Freed-v2.0.0-win-x64-universal.zip`** from
   [Releases](https://github.com/1112eee2/Freed/releases) and extract it into the repository
   root (it places the verified 6-tier Universal DLLs, `.tune` files, `makhos_cpuid.dll`,
   C4 endgame DLLs, and `U3B2-Gen6` model into `build\freed_v2_0_0\`).
2. *(Optional, recommended for perfect 4–6 piece endgames)* Download the 80-ply tablebases from the
   [v1.0.0 release](https://github.com/1112eee2/Freed/releases/tag/v1.0.0) into `build\` and
   join the TB6 parts (see [Tablebases](#tablebases)).
3. *(Optional)* Download **`Freed-v2.0.0-doe-opening-book.mkbook.gz`** (6,000-position DOE
   opening book) and pass `--own-book <path>` to `python -m makhos uci` (or set UCI `OwnBook`).
4. Launch the built-in Web GUI with `python server.py` (opens <http://localhost:8000>),
   connect over UCI with `python -m makhos uci`, or load Freed inside
   [**MakhosArena**](https://github.com/1112eee2/MakhosArena).

## From source

Requires Python 3.11+ (no third-party packages for play) and LLVM Clang 18+ / 22+ for native builds.

```powershell
git clone https://github.com/1112eee2/Freed.git
cd Freed
python -m makhos perft --depth 6          # move-generation check
python -m makhos bestmove --depth 8       # best move from the start position
python server.py                          # Web GUI (supports --isa, --release-pointer, --release-profile)
python -m makhos uci                      # UCI protocol (supports --isa, --own-book, --rules-profile)
```

The GUI and UCI entrypoints load the release named by `config/gui_release.json` (or
`--release-pointer`), verify `makhos_cpuid` and the selected ISA variant against SHA-256
before loading, and never silently fall back to HCE on checksum drift.

Build a reproducible Universal 6-tier release bundle on Windows (`cpuid` + all 6 ISA tiers + matching `endgame_c4`):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\build\build_universal.ps1 `
    -OutputDirectory build\universal -SpeedPackV3B -PersistentSmpPool -Lto
```

Or on Linux:

```bash
bash tools/build/build_universal.sh --output build/universal --cc clang --speedpack-v3b --persistent-smp-pool
```

Install the CLI as a package: `pip install .`, then run `freed --help`.

## Tablebases

| File | Size | SHA-256 |
|---|---|---|
| `tb4_np80.compact.bin` | 12.4 MB | `650B0C86…30E9` |
| `tb5_np80.compact.bin` | 279 MB | `718763FB…F4CC` |
| `tb6_np80.compact.bin` | 4.85 GB | `17A0196F…4A4F` |

GitHub limits release files to 2 GiB, so TB6 is split into three parts. Join them in `build\`:

```powershell
cmd /c copy /b tb6_np80.compact.bin.part1+tb6_np80.compact.bin.part2+tb6_np80.compact.bin.part3 tb6_np80.compact.bin
```

The full hashes are in [TABLEBASE_PROVENANCE.json](TABLEBASE_PROVENANCE.json).
Tablebase results assume the 80-ply rule and ignore repetition.

## Tests

```powershell
python -m unittest discover -s tests
```

Tests that need optional local native binaries or tablebases skip themselves when those files are absent.

## Rules

8×8 board, 32 dark squares, 8 men per side, Black moves first (shown as Red / แดง เดินก่อน in
the Thai GUI). Men move and capture forward only. Captures are compulsory and must continue
with the same piece, but any capture chain may be chosen (no maximum-capture rule). Kings move
any distance diagonally and land on the first square behind a captured piece.
Full definition: [RULESET.json](RULESET.json).

## Repository layout

| Path | Contents |
|---|---|
| `makhos/` | Python engine, CLI, UCI protocol, PDN/PGN codec, OpeningBook, GUI server, hash-bound release/ISA loader |
| `native/` | C17 search, multi-ISA NNUE inference, CPUID detector, OS sync primitives, tablebase readers & builders |
| `web/` | Browser GUI with multi-game PDN/PGN replay viewer |
| `tests/` | Unit, parity, release, PDN/PGN, and native verification test suite |
| `tools/build/` | Reproducible build orchestrator (`build_orchestrator.ps1`) & Universal bundlers (`.ps1` / `.sh`) |
| `config/`, `releases/` | Hash-bound GUI release pointers, manifests, and promotion attestations |
| `docs/` | Architecture notes ([NNUE](docs/NNUE.md), [text protocol](docs/PROTOCOL.md)) |

Research notes, experiment evidence and SPRT records are on the
[`research-archive`](https://github.com/1112eee2/Freed/tree/research-archive) branch.

## License

[GPL-3.0](LICENSE)

---

**ภาษาไทย:** **Freed V2** — *First Makhos-thai STRONG open source* — เอนจิ้นหมากฮอสไทยโอเพนซอร์สที่ใช้กติกาถูกต้องแม่นยำ ค้นหาด้วย C17 Alpha-Beta + Persistent-Pool Lazy SMP ประเมินกระดานด้วย NNUE (`U3B2` พร้อมระบบเลือกชุดคำสั่ง CPU อัตโนมัติ Universal 6-Tier ISA) รองรับ PDN/PGN, Opening Book, Tablebase 2–6 ตัว และใช้งานร่วมกับแอปเดสก์ท็อป [**MakhosArena**](https://github.com/1112eee2/MakhosArena) ได้ทันที  
ผ่านการทดสอบแบบ Bare Engine: **ไม่แพ้เลย 100/100 เกมกับ Invincible II**, **ชนะ 183 เสมอ 17 แพ้ 0 ใน Open-Source Gauntlet บน 1 เธรด**, และ **แข็งแกร่งกว่า Freed V1 ถึง `+363.2 Elo` (`79W–20D–1L`, 89.0%)**
