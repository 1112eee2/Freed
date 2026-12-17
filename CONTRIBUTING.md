# Contributing to Freed

Thanks for helping build **Freed** — the first strong, rules-exact open-source engine for **Thai Makhos** (หมากฮอสไทย / Thai checkers).

Contributions of every size are welcome: rule edge cases, perft & differential verification, strength patches (with SPRT evidence), cross-platform / compiler portability, NNUE research, PDN/PGN tooling, and documentation.

## Ways to help

- **Rules & perft:** Verify positions against [RULESET.json](RULESET.json) and independent reference implementations. Any discrepancy in capture chains, king landings, promotion stops, or draw clocks is the highest-priority bug report this project can receive.
- **Playing strength (Search & NNUE):** Submit ideas with reproducible paired SPRT numbers (time control, rules profile, threads, hash, WDL, pentanomial, Elo ± 95% CI, LLR). Negative results are valuable too — documenting what *didn't* gain Elo saves everyone time.
- **Portability & ISA tiers:** Test builds on Linux/macOS/ARM64/RISC-V or compilers other than LLVM Clang 22 (`gcc`, `msvc`) and report warnings, sanitizer findings, or `makhos_cpuid` edge cases.
- **Protocol, PDN/PGN & GUI:** Improve UCI compatibility (e.g. with [MakhosArena](https://github.com/1112eee2/MakhosArena)), Thai Makhos PDN/PGN parsing/export, or the browser GUI.
- **Documentation:** Clarify anything in [README.md](README.md), [docs/NNUE.md](docs/NNUE.md), or [docs/PROTOCOL.md](docs/PROTOCOL.md).

## Development setup

Requires **Python 3.11+** (no third-party packages required to run or test) and **LLVM Clang** (or GCC) for native C17 builds.

### Windows (PowerShell)

```powershell
# 1. Build native HCE binary and verify Perft(1..10) + differential movegen
clang -O3 -std=c17 -Wall -Wextra -Werror -Wno-unused-function native/makhos_native.c -o build/makhos_native.exe
.\build\makhos_native.exe perft 10          # must end with: depth 10: 861842812
python -B -m makhos verify-native --executable build/makhos_native.exe

# 2. Build the Universal 6-tier release bundle (cpuid + 6 ISA tiers + C4 endgame)
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\build\build_universal.ps1 `
    -OutputDirectory build\universal -SpeedPackV3B -PersistentSmpPool -Lto

# 3. Run the Python & Node.js test suites
python -B -m unittest discover -s tests -p "test_*.py"
python -B tools/nnue2/gen_nnue_sha_header.py --check
```

### Linux / macOS

```bash
# 1. Build native binary + Perft(1..10) + differential check
mkdir -p build
clang -O3 -std=c17 -Wall -Wextra -Werror -Wno-unused-function -D_GNU_SOURCE \
    native/makhos_native.c -o build/makhos_native -lpthread -ldl -lm
./build/makhos_native perft 10
python3 -B -m makhos verify-native --executable build/makhos_native

# 2. Build Universal 6-tier Linux bundle
bash tools/build/build_universal.sh --output build/universal --cc clang \
    --speedpack-v3b --persistent-smp-pool

# 3. Run tests
python3 -B -m unittest discover -s tests -p "test_*.py"
```

## Engineering standards

- **Immutable rules & baseline:** Do not modify [RULESET.json](RULESET.json), `makhos/core.py`, or `build/makhos_native_accepted.dll` unless fixing a proven, independently verified rule bug.
- **Zero compiler warnings & sanitizer clean:** Native C17 changes must compile cleanly with `-Wall -Wextra -Werror` and pass `ASan + UBSan` (`-fsanitize=address,undefined -fno-sanitize-recover=all`, matching `.github/workflows/ci.yml`).
- **Bit-exact speed patches:** Pure performance optimizations (`SpeedPack*`, SIMD kernels, movegen) must prove `0` evaluation and `0` search mismatches across both `project` and `invincible2` rules before merging.
- **Double-Confirmation SPRT for strength changes:** Non-functional-preserving search, time-management, or NNUE changes must pass paired SPRT at both short (e.g. `2s+0.05s`) and longer (e.g. `6s+0.06s`) time controls with Book OFF and Learned Losses OFF.
- **No `exit()` in shared libraries:** Native DLLs/SOs must return structured error codes to the caller rather than terminating the host process.

## Pull requests

1. Open an issue first for large architectural changes (new NNUE topologies, protocol changes, or tablebase formats).
2. Keep pull requests focused on one change per PR.
3. Include your exact build/test commands and (for strength/speed PRs) benchmark or SPRT results in the PR description.
4. Make sure GitHub Actions CI (`Linux x64`, `Windows x64`, and `Packaging Metadata`) is green.

## License

By contributing to Freed, you agree that your contributions will be licensed under the [GPL-3.0](LICENSE) license.
