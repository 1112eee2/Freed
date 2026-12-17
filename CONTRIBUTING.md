# Contributing to Freed

Thanks for helping build **Freed** — the first strong, rules-exact open-source engine for **Thai Makhos** (หมากฮอสไทย / Thai checkers).

Contributions of every size are welcome: rule edge cases, perft & differential verification, strength patches (with SPRT evidence), cross-platform / compiler portability, NNUE research, PDN/PGN tooling, and documentation.

## Ways to help

- **Rules & perft:** Verify positions against [RULESET.json](RULESET.json) and independent reference implementations. Any discrepancy in capture chains, king landings, promotion stops, or draw clocks is the highest-priority bug report this project can receive.
- **Playing strength (Search & NNUE):** Submit ideas with reproducible paired SPRT numbers (time control, rules profile, threads, hash, WDL, pentanomial, Elo ± 95% CI, LLR). Negative results are valuable too — documenting what *didn't* gain Elo saves everyone time.
- **Portability & ISA tiers:** Test builds on Linux/macOS/ARM64/RISC-V or compilers other than LLVM Clang 22 (`gcc`, `msvc`) and report warnings, sanitizer findings, or `makhos_cpuid` edge cases.
- **Protocol & GUI integration:** Improve UCI compatibility (e.g. with [MakhosArena](https://github.com/1112eee2/MakhosArena)) and opening book tooling.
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

# 3. Run the Python & native unit test suite
python -B -m unittest discover -s tests -p "test_*.py"
python -B tools/nnue2/gen_nnue_sha_header.py --check
```

### Linux / macOS (`Makefile`)

```bash
# 1. Build native binary + verify Perft(1..10) + differential check
make build ARCH=native
make perft verify

# 2. Run ASan + UBSan smoke check
make sanitize

# 3. Build Universal 6-tier Linux bundle
make universal

# 4. Run tests and NNUE SHA header check
make test check-nnue
```

## Engineering standards

- **Immutable rules & release contracts:** Do not modify [RULESET.json](RULESET.json), `makhos/core.py`, `config/gui_release.json`, or `releases/freed-v2.0.0/manifest.json` unless fixing a proven, independently verified rule bug or cutting a new signed release.
- **Zero compiler warnings & sanitizer clean:** Native C17 changes must compile cleanly with `-Wall -Wextra -Werror` and pass `ASan + UBSan` (`-fsanitize=address,undefined -fno-sanitize-recover=all`, matching `.github/workflows/ci.yml`).
- **Bit-exact speed patches:** Pure performance optimizations (`SpeedPack*`, SIMD kernels, movegen) must prove `0` evaluation and `0` search mismatches across both `project` and `invincible2` rules before merging.
- **Double-Confirmation SPRT for strength changes:** Non-functional-preserving search, time-management, or NNUE changes must pass paired SPRT at both short (e.g. `2s+0.05s`) and longer (e.g. `6s+0.06s`) time controls with Book OFF.
- **No `exit()` in shared libraries:** Native DLLs/SOs must return structured error codes to the caller rather than terminating the host process.

## Pull requests

1. Open an issue first for large architectural changes (new NNUE topologies, protocol changes, or tablebase formats).
2. Keep pull requests focused on one change per PR.
3. Include your exact build/test commands and (for strength/speed PRs) benchmark or SPRT results in the PR description.
4. Make sure GitHub Actions CI (`Linux x64`, `Windows x64`, and `Packaging Metadata`) is green.

## License

By contributing to Freed, you agree that your contributions will be licensed under the [GPL-3.0](LICENSE) license.
