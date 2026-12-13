# Freed

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Release](https://img.shields.io/badge/release-v1.0.2-green.svg)](https://github.com/1112eee2/Freed/releases)

**Freed** is a strong, rules-exact engine for **Thai Makhos** (หมากฮอสไทย, Thai checkers),
made by Thai people, for Thai people.

> เอนจิ้นหมากฮอสไทย สำหรับคนไทย เพื่อคนไทย โดยคนไทย

- **Exact rules:** forced captures and multi-jumps, flying kings that must land right
  behind the captured piece, immediate piece removal, promotion that ends the move,
  and draws by threefold repetition or 80 plies without progress
- **Native search:** C17 alpha-beta (PVS, TT, null move, LMR, quiescence on forced captures)
  with multi-threaded search
- **NNUE evaluation:** incrementally updated network with AVX2 inference
  ([how it works and how it was trained](docs/NNUE.md))
- **Endgame tablebases:** exact win/draw/loss readers and generators for 3–6 pieces
  (4.85 billion positions for 6 pieces)

## Releases (Windows App, Web GUI & Binaries)

Prebuilt Windows binaries, standalone Web GUI bundles (`Freed.exe`), and quantized NNUE weights are distributed in [Releases](https://github.com/1112eee2/Freed/releases) — keeping `main` focused on clean engine source code.

## From source

Requires Python 3.11+ (no third-party packages for play) and LLVM Clang for native builds.

```powershell
git clone https://github.com/1112eee2/Freed.git
cd Freed
python -m makhos perft --depth 6          # move-generation check
python -m makhos bestmove --depth 8       # best move from the start position
python -m makhos uci                      # UCI/UGI text protocol
```

Build native libraries with LLVM Clang:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\build\build_orchestrator.ps1 nnue_search_candidate
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\build_endgame_c4.ps1
```

## Tests

```powershell
python -m pytest -q
```

Tests that require compiled native binaries or tablebases skip automatically when absent.

## Rules

8×8 board, 32 dark squares, 8 men per side, Black moves first.
Men move and capture forward only. Captures are compulsory and must continue with the
same piece, but any capture chain may be chosen (no maximum-capture rule). Kings move
any distance diagonally but land on the first square behind a captured piece.
Full definition: [RULESET.json](RULESET.json).

## Repository layout

| Path | Contents |
|---|---|
| `native/` | C17 search, AVX2 NNUE inference, tablebase readers and generators |
| `makhos/` | Python engine core, UCI/CLI, native & tablebase bindings |
| `tools/` | Reproducible native build orchestrator and tablebase builders |
| `tests/` | Engine and native test suite |
| `docs/` | Technical notes ([NNUE](docs/NNUE.md)) |

## License

[GPL-3.0](LICENSE)

---

**ภาษาไทย:** Freed คือเอนจิ้นหมากฮอสไทยที่ใช้กติกาถูกต้องแม่นยำ ค้นหาด้วย alpha-beta ภาษา C แบบ native ประเมินกระดานด้วย NNUE และรองรับ tablebase 3–6 ตัว
โค้ดบน `main` เก็บเฉพาะซอร์สโค้ดหลักของเอนจิ้น ส่วนตัวเล่นผ่านเบราว์เซอร์ (Web GUI) และไฟล์พร้อมใช้งานสำหรับ Windows ดาวน์โหลดได้จากหน้า [Releases](https://github.com/1112eee2/Freed/releases)
