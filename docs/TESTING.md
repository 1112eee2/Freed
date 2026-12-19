# Testing, Benchmarking & SPRT Protocol

This guide documents Freed's verification suite, standard `bench` signature, PGO parity
check, standalone UCI tests, and the Double-Confirmation SPRT protocol required for
strength changes.

---

## 1. Local Verification Suite

All checks require **Python 3.11+** (standard library only) and **LLVM Clang** (or GCC)
for native C17 builds.

### Linux / macOS (`Makefile`)

```bash
make format-check          # Verify C17 formatting against .clang-format
make build perft verify    # Build + Perft(1..10) == 861842812 + differential movegen vs core.py
make sanitize              # ASan + UBSan: Perft(8) + NNUE scalar + standalone smoke
make check-nnue            # Verify native/makhos_nnue_known_hashes.h matches RULESET.json
make test                  # Full Python & native unittest suite
```

### Windows (PowerShell)

```powershell
# HCE native build, Perft(10), and differential movegen verification
clang -O3 -std=c17 -Wall -Wextra -Werror -Wno-unused-function native/makhos_native.c -o build/makhos_native.exe
.\build\makhos_native.exe perft 10
python -B -m makhos verify-native --executable build/makhos_native.exe
.\build\makhos_native.exe bench

# Unit tests and generated SHA-256 header check
python -B -m unittest discover -s tests -p "test_*.py" -v
python -B tools/nnue2/gen_nnue_sha_header.py --check
```

Expected reference values:
- `perft 8` → `depth 8: 14533014`
- `perft 10` → `depth 10: 861842812`

---

## 2. Standard `bench` Signature

Both `makhos_native` and the standalone `freed` binary implement a locked 8-position
multi-phase benchmark suite (`native/freed_bench_suite.h`, default depth `16`):

- `startpos`, `opening`, `middlegame_a`, `middlegame_b`
- `tactical_king`, `promotion_race`, `pre_tb_7`, `king_endgame_6`

```bash
./build/makhos_native bench        # Default depth 16
./build/makhos_native bench 12     # Custom depth (1..24)
./build/freed bench 12             # Standalone binary (HCE or NNUE)
```

Every **non-functional** refactor or speed patch must report **identical `Nodes searched`**
against `origin/main` using the same compiler/flags and evaluation model.

---

## 3. PGO Parity (`make profile-build`)

`make profile-build` instruments the binary, runs the locked `bench` suite, merges profile
data (`llvm-profdata` on Clang, automatic `.gcda` on GCC), and rebuilds both CLI and shared
library. Verify node-count parity against the non-PGO build:

```bash
./build/makhos_native bench | tee build/bench_std.txt
make profile-build ARCH=x86-64 CC=clang BUILD_DIR=build/pgo_check
./build/pgo_check/makhos_native bench | tee build/bench_pgo.txt
```

CI checks both **Clang** and **GCC** PGO builds for 100% node-count parity and records the
NPS delta.

---

## 4. Standalone C17 UCI Binary Tests

Build the 6-tier static-dispatch standalone binary and verify it has zero static constructors
(so AVX-512/AVX-VNNI code cannot execute before CPUID dispatch on older CPUs):

```bash
make standalone CC=clang STANDALONE_NNUE=0 BUILD_DIR=build/standalone
for obj in build/standalone/freed_objs/tier_*.o; do
  ! readelf -S "$obj" | grep -q '\.init_array'
done
FREED_STANDALONE_BIN=build/standalone/freed python -B -m unittest tests/test_freed_standalone.py -v
```

To test the standalone binary against real NNUE weights, opening book, and clockless TB2–6:

```bash
make standalone CC=clang STANDALONE_NNUE=1 MODEL_PIN=path/to/model_pin.h BUILD_DIR=build/standalone_nnue
./build/standalone_nnue/freed \
  --model path/to/model.mknnue \
  --book path/to/freed_opening_book.mkbook.gz --own-book \
  --rules invincible2 --tb-dir path/to/tb_clockless_v2
```

Verify `--isa x86-64`, `--isa sse41-popcnt`, `--isa avx2`, and `--isa bmi2` produce
identical `bench 12` node counts on the host CPU.

---

## 5. Double-Confirmation SPRT Protocol (Strength Changes)

Validation loss, AUC, NPS, and fixed-depth score differences are diagnostic signals only.
Any non-functional-preserving search, time-management, or NNUE change must pass **paired
Double-Confirmation SPRT** (Book OFF, alternating colors on balanced opening pairs) before
promotion:

| Gate | Time Control | Rules / TB | Elo Bounds `(H0, H1)` | Error `(alpha, beta)` | Purpose |
| --- | --- | --- | --- | --- | --- |
| **Screen** | `2s+0.05s` | `invincible2` + TB2–6 | `(0, +5)` | `(0.05, 0.05)` | Fast filter for weak/neutral patches |
| **Confirm** | `6s+0.06s` | `invincible2` + TB2–6 | `(0, +5)` | `(0.05, 0.05)` | Verify gains survive longer TC / TB conversion |
| **Exam** | `12T` fixed/TC | `invincible2` + TB2–6 | Paired H2H | — | Catch SMP / cache scaling regressions |

SPRT discipline:
- Run **one SPRT at a time** at `BelowNormal` priority so timing variance stays low.
- Report exact **W–D–L**, **pentanomial `[LL, LD, DD, WD, WW]`**, **Elo ± 95% CI**, **LLR**,
  and **stop status** in the PR template (`.github/PULL_REQUEST_TEMPLATE.md`).
- If a candidate passes Screen but fails Confirm (e.g., an L2-spilling wider NNUE whose NPS
  loss cancels eval gains at longer TC), it is **not promoted**.
- Keep negative results documented so the same dead end is not repeated.

---

## 6. CI Jobs

Every push to `main` and every pull request runs three required GitHub Actions jobs
(`.github/workflows/ci.yml`):

1. **`Linux x64`:** `format-check`, `build_universal.sh --verify-only`, Clang & GCC
   `build`/`perft`/`verify`/PGO parity, 6-tier Universal bundle, `check-nnue`, 6-tier
   standalone HCE + NNUE link & zero-ctor check, `make sanitize`, and `make test`.
2. **`Windows x64`:** PowerShell AST check, HCE `perft 10` + `verify-native` + `bench`,
   `build_orchestrator.ps1` (`cpuid` + `x86-64`/`bmi2`), 6-tier standalone `freed.exe` build,
   and full Python unittest suite.
3. **`Packaging Metadata`:** `pyproject.toml` validation, non-isolated install check, and
   `freed --help`.
