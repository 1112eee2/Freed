## Summary

<!-- Briefly describe what this PR changes and why. One focused change per PR. -->

## Type of Change

- [ ] Functional / strength change (search, time management, NNUE, eval)
- [ ] Non-functional refactor / speed optimization (must preserve exact `bench` nodes)
- [ ] Correctness / rules / verification
- [ ] Build / CI / documentation / tooling

## Verification Checklist

- [ ] `make build perft verify` passes (`depth 10: 861842812`)
- [ ] `make sanitize` (ASan + UBSan) passes
- [ ] `make format-check` passes
- [ ] `make check-nnue` passes (`tools/nnue2/gen_nnue_sha_header.py --check`)
- [ ] `make test` passes
- [ ] No immutable files modified (`RULESET.json`, `makhos/core.py`, `config/gui_release.json`, `releases/freed-v2.0.0/manifest.json`)

## Standard `bench` Signature

<!-- Required for native/search/speed changes. Run: ./build/makhos_native bench -->

| Build | Compiler / Flags | Nodes searched | Nodes/second | Notes |
| --- | --- | ---: | ---: | --- |
| Base (`origin/main`) | | | | |
| PR Branch | | | | |

## SPRT Evidence (Required for Functional / Strength Changes)

<!-- Leave N/A for non-functional PRs. Both Screen and Confirm must pass before promoting strength changes. -->

| Gate | Time Control | Rules | Threads / Hash | W-D-L | Pentanomial `[LL,LD,DD,WD,WW]` | Elo ± 95% CI | LLR | Status |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Screen | `2s+0.05s` | `invincible2` + TB2-6 | 1T | | | | | |
| Confirm | `6s+0.06s` | `invincible2` + TB2-6 | 1T | | | | | |
