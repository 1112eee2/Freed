# Freed

> 🌐 **Language:** **🇺🇸 English** | **[🇹🇭 คู่มือภาษาไทย — วิธีโหลดไปเล่นทันที (README_TH.md)](README_TH.md)**

[![Freed CI](https://github.com/1112eee2/Freed/actions/workflows/ci.yml/badge.svg)](https://github.com/1112eee2/Freed/actions/workflows/ci.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Version](https://img.shields.io/badge/version-3.0.0-brightgreen.svg)](CHANGELOG.md)

**Strong, rules-exact open-source engine for Thai Makhos (หมากฮอสไทย / Thai checkers).**

> เอนจิ้นหมากฮอสไทย สำหรับคนไทย เพื่อคนไทย โดยคนไทย

Freed V3 is a standalone **pure C17** UCI engine (`freed` / `freed.exe`, zero Python dependency) built around an incrementally updated **MKNNUE9 (`B=8`, `FT=384`)** neural evaluator, single-binary **Multi-ISA auto-dispatch** (6 x86-64 tiers + 2 ARM64 Apple Silicon tiers), **`LAZY_SMP_V3`** multi-threading, and optional clockless 2–6 piece endgame tablebases. Pair it with [**MakhosArena**](https://github.com/1112eee2/MakhosArena) or any UCI-compatible match manager.

## Downloads

- **Windows All-in-One (`MakhosArena` + `Freed V3`):** Download **`Freed-v3.0.0-PlayNow-win-x64.zip`** from [Releases](https://github.com/1112eee2/Freed/releases/tag/v3.0.0), extract, and run **`MakhosArena.exe`** (zero setup, zero Python).
- **Standalone UCI Engine (`freed` + pinned `model.mknnue`):**
  - Windows x64: **`Freed-v3.0.0-win-x64.zip`**
  - macOS Apple Silicon (ARM64): **`Freed-v3.0.0-macos-arm64.tar.gz`**
  - Linux x64 (static): **`Freed-v3.0.0-linux-x64.tar.gz`**

## Verified V3.0.0 Benchmarks (Bare Engine — Book OFF)

![Freed Elo Evolution (v1.0 to v3.0.0)](assets/elo_progression.gif)

| Match | Settings | Score (W–D–L) | Strength / Notes |
|---|---|---|---|
| **vs Freed V2 (`v2.0.0`) — TB2–6 Sealed Proof**\* | 1T / 64 MB, `6s+0.06s`, `invincible2`, 8,000 games | **`1,462W – 5,928D – 610L`** (`+852`) | **`+99.76 ± 7.61 nElo`** (`+37.14 ± 2.86 Elo`, `0 LL` vs `30 WW`) |
| **vs Freed V2 (`v2.0.0`) — Standalone No-TB** | 1T / 64 MB, `0.8s+0.02s`, `project`, 1,000 games | **`257W – 641D – 102L`** (`+155`) | **`+105.0 ± 21.5 nElo`** (`+54.3 ± 11.3 Elo`, `22 WW` vs `4 LL`) |
| **vs Freed V2 (`v2.0.0`) — 12T Validation** | 12T / 512 MB, `2s+0.05s` H2H (200g) & Cold Exams | H2H **`25W – 161D – 14L`**<br>Unseen **`78/78`** · Std **`77/78`** | **`+55.41 ± 48.15 nElo`** (`0` overruns), `+7.35 ply` deeper avg than V2 |
| **vs Future** (`hosbase.com`)\*\* | 12T / 512 MB, `15s+0.3s` (`4×` faster than V2's `60s+1s`), 100 games | **`0W – 100D – 0L`** (`0.00%` loss) | **UNDEFEATED 100/100** (Black `0–48–0`, Red `0–52–0`, TB2–6) |

\* *Played on parent model `D7A41809…3C17`; shipped `0D8F04A8…E024` hydrates only untrained `<= 6p` Bucket 0 and `project` clock rows `129..136`, verified `0/100` diffs across `2,782,840` nodes on `invincible2` + TB2–6.*  
\*\* *`v3.0.0` is the final release benchmarked against HosBase.*

## Compiling & Running

Requires **LLVM Clang 18+** (or GCC on Linux). Zero external libraries or Python required.

```bash
# Linux / macOS
make net && make profile-build     # download pinned model.mknnue & build PGO binary -> build/freed
./build/freed --version
./build/freed bench
./build/freed uci
```

```powershell
# Windows (PowerShell + LLVM Clang)
Invoke-WebRequest -Uri https://github.com/1112eee2/Freed/releases/download/net-0d8f04a8/model.mknnue -OutFile .\model.mknnue
.\build.ps1 -OutputDir build\standalone -Lto -Pgo -PgoModel .\model.mknnue -PgoDepth 18
```

Run `freed --help` for CLI flags (`--isa`, `--nnue-model`, `--book`, `--rules`, `--tb-dir`) and `uci` for UCI options (`Threads`, `Hash`, `Rules`, `OwnBook`, `BookFile`, `BookMode`, `BookSeed`, `NnueFile`, `ClocklessTbDir`). See [CHANGELOG.md](CHANGELOG.md) for architecture details and [RULESET.json](RULESET.json) for the canonical Thai Makhos rules contract.

## License

[GPL-3.0](LICENSE) — see [AUTHORS](AUTHORS).
