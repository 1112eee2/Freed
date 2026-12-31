# Freed

> 🌐 **Language:** **🇺🇸 English** | **[🇹🇭 คู่มือภาษาไทย — วิธีโหลดไปเล่นทันที (README_TH.md)](README_TH.md)**

[![Freed CI](https://github.com/1112eee2/Freed/actions/workflows/ci.yml/badge.svg)](https://github.com/1112eee2/Freed/actions/workflows/ci.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Version](https://img.shields.io/badge/version-3.1.0-brightgreen.svg)](CHANGELOG.md)

**Strong, rules-exact open-source engine for Thai Makhos (หมากฮอสไทย / Thai checkers).**

> เอนจิ้นหมากฮอสไทย สำหรับคนไทย เพื่อคนไทย โดยคนไทย

Freed V3.1 is a standalone **pure C17** single-executable UCI engine (`freed` / `freed.exe`, zero Python dependency) with its **520 KB MKNNUE9 (`B=8`, `FT=384`)** neural evaluator **embedded directly inside the binary** (Stockfish `EvalFile` style — copy `freed.exe` alone into any GUI and play immediately). It ships single-binary **Multi-ISA auto-dispatch** (6 x86-64 tiers + 2 ARM64 NEON/DotProd tiers), **`LAZY_SMP_V3`** multi-threading with helper-thread deadline polling, **`ET2K`** clockless-TB time management, and optional clockless 2–6 piece endgame tablebases. Pair it with [**MakhosArena**](https://github.com/1112eee2/MakhosArena) or any UCI-compatible match manager.

## Downloads

Download the latest release from **[GitHub Releases (Latest)](https://github.com/1112eee2/Freed/releases/latest)**:

- **Windows All-in-One (`MakhosArena v0.2.2` + `Freed V3.1.0`):** Download **`Freed-v3.1.0-PlayNow-win-x64.zip`**, extract, and run **`MakhosArena.exe`** (zero setup, zero Python — embedded NNUE ready out of the box).
- **Standalone UCI Engine (single-file embedded NNUE, zero external model needed):**
  - **Windows x64:** **`Freed-v3.1.0-win-x64.zip`**
  - **Windows ARM64:** **`Freed-v3.1.0-win-arm64.zip`**
  - **macOS Apple Silicon (ARM64):** **`Freed-v3.1.0-macos-arm64.tar.gz`**
  - **Linux x64 (static):** **`Freed-v3.1.0-linux-x64.tar.gz`**
  - **Linux ARM64 (static):** **`Freed-v3.1.0-linux-arm64.tar.gz`**
- **Raw Pinned Weights (optional standalone download):** [`net-c3496de6/model.mknnue`](https://github.com/1112eee2/Freed/releases/download/net-c3496de6/model.mknnue) (`SHA-256: c3496de6d5067acd...e820c`)

## Verified V3.1.0 Benchmarks vs Published V3.0.0 (Bare Engine — Book OFF)

![Freed Elo Evolution (v1.0 to v3.1.0)](https://raw.githubusercontent.com/1112eee2/Freed/main/assets/elo_progression.gif)

All `v3.1.0` matches below were played by the frozen `3868f65` single-file embedded `freed.exe` (`SHA-256: AEF9F6E64E393CCF...`, no `--nnue-model` flag) against the published `Freed-v3.0.0-win-x64` release asset on the single-use `accept_2000` opening suite (`forfeit_grace_ms = 0`; `sealed_4000` remains sealed for `V4.0.0`). Subsequent `v3.1.0` release commits (`eb0e682` bit-exact speedpack and `88c23d4` mechanical dead-code strip) are verified node- and score-identical at `bench 16 = 1,194,865` and `bench 20 = 4,444,180` across all 8 positions and were not re-matched.

| Suite (`accept_2000`) | Settings | Games | Raw Elo (`±95% CI`) | Clean Elo (No-FF) | Clean nElo | Clean Pentanomial `[LL,LD,D,WD,WW]` | Speed vs V3.0.0 |
|---|---|---:|---:|---:|---:|---|---:|
| **Standalone No-TB (`project`)** | 1T / 64 MiB, `1s+0.05s`, zero TB | 800 | **`+40.13 ± 10.24`** | **`+40.13 ± 10.24`** | **`+95.23 ± 24.08`** | `[1, 29, 250, 117, 3]` (`4.03×`, `0/0` ff) | **`+21.30%`** |
| **Ultra-Short Blitz (TB2–6)** | 1T / 64 MiB, `1s+0.05s`, `invincible2` | 3,000 | **`+24.24 ± 4.41`** | **`+25.62 ± 4.35`** | **`+73.98 ± 12.51`** | `[0, 83, 1098, 299, 1]` (**`0 LL`**, `3.60×`) | **`+12.57%`** |
| **1T Standard (TB2–6)** | 1T / 64 MiB, `6s+0.06s`, `invincible2` | 3,000 | **`+21.80 ± 3.62`** | **`+22.14 ± 3.58`** | **`+77.37 ± 12.46`** | `[0, 37, 1231, 223, 2]` (**`0 LL`**, `6.08×`) | **`+10.93%`** |
| **12T Multi-Thread (TB2–6)** | 12T / 512 MiB, `6s+0.06s`, `invincible2` | 2,000 | **`+9.90 ± 3.30`** | **`+9.93 ± 3.27`** | **`+46.30 ± 15.25`** | `[0, 19, 902, 76, 0]` (**`0 LL`**, `4.00×`) | **`+12.84%`**\* |

\* *Per-thread leader NPS vs V3.0.0 (`2.30M` vs `2.04M`); `v3.1.0` 12T aggregate throughput reported via `smp_stats agg_nodes` averages `27.4M` NPS in live games (`36.3M` NPS on 12T bench). Forfeits (all `dev` forfeits were OS scheduling stalls under `grace=0ms`): No-TB `0/0`, Blitz `15/4` (`0.50%`), 1T `5/2` (`0.17%`), 12T `2/1` (`0.10%`).*

## Per-ISA Throughput (`v3.1.0`, Embedded Net, `bench 16 = 1,194,865` Nodes Invariant)

Idle-host baseline measured on AMD Ryzen 5 5600H · Windows 11 · Clang 22.1.6 (`3868f65`, `bench 20`, 1 warm-up discarded + 7 rotated rounds; `12T` UCI aggregate over 8 bench positions × 5,000 ms, 5 rounds). Subsequent bit-exact speedpack (`eb0e682`: 11-bit compact quiet killers & deferred quiet candidates, paired H2 broadcasts, lazy LMR capture checks) preserves exact `bench 16 = 1,194,865` and `bench 20 = 4,444,180` across all 8 positions; the table below was measured at `3868f65` and has not been re-measured on an idle host:

| ISA Tier | 1T Median NPS | Min – Max NPS | vs `x86-64` |
|---|---:|---:|---:|
| `x86-64` | `763,190` | `758,553 – 764,140` | `1.00×` |
| `sse41-popcnt` | `4,152,611` | `4,109,627 – 4,195,692` | `5.44×` |
| `avx2` | `5,213,956` | `5,135,705 – 5,288,407` | `6.83×` |
| `bmi2` | `5,203,915` | `5,141,377 – 5,218,245` | `6.82×` |
| `avxvnni` / `avx512vnni` | *compile-only verified (unsupported on host)* | — | — |
| **12T Aggregate (`bmi2`, Lazy SMP)** | **`36,305,698`** | `35,761,270 – 37,102,643` | — |

## Compiling & Running

Requires **LLVM Clang 18+** (or GCC on Linux). Zero external libraries or Python required.

```bash
# Linux / macOS (downloads pinned model.mknnue & embeds it into a single PGO binary -> build/freed)
make net && make profile-build EMBED_MODEL=model.mknnue
./build/freed --version
./build/freed bench 16
./build/freed uci
```

```powershell
# Windows x64 / ARM64 (PowerShell + LLVM Clang)
Invoke-WebRequest -Uri https://github.com/1112eee2/Freed/releases/download/net-c3496de6/model.mknnue -OutFile .\model.mknnue
.\build.ps1 -Arch auto -OutputDir build\standalone -Lto -Pgo -PgoModel .\model.mknnue -PgoDepth 16 -EmbedModel .\model.mknnue
```

## Integration & Contracts

- **External GUI / Bot / Web Integrators:** See **[docs/INTERFACE.md](docs/INTERFACE.md)** for the 1-page stable contract covering `1..32` Thai Makhos notation, UCI options & `info string` status lines, and `MKNNUE9` / `.mkbook.gz` / `MKTBCL01` binary formats.
- **Rules & History:** See [RULESET.json](RULESET.json) for the canonical Thai Makhos rules contract and [CHANGELOG.md](CHANGELOG.md) for full release notes.

## License

[GPL-3.0](LICENSE) — see [AUTHORS](AUTHORS).
