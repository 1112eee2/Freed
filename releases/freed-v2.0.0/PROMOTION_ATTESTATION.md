# Freed V2 (`v2.0.0`) Promotion Attestation

- **Release ID:** `freed-v2.0.0`
- **Date (UTC):** 2026-12-17
- **Promotion Status:** `PROMOTED_OWNER_APPROVED`
- **Baseline Replaced:** `base7-20261212` (and GitHub V1 `v1.0.2`)

## 1. Binary & Model Identity

All 15 Windows x64 DLLs (1 baseline `makhos_cpuid.dll`, 7 search tiers, 7 C4 endgame tiers) were compiled deterministically with **LLVM Clang 22.1.6** (`-O3 -flto=thin /Brepro`, Fresh PGO profile `6BA29227C7017E53D18887EC69026928444F369690B1E2449ACE77954FA54CEA`) and verified byte-reproducible (`repro_a == repro_b`).

- **NNUE Model (`U3B2-Gen6`, `thai-makhos-pair-921-v3`, `FT=256`, `H=32`, 2 buckets, 496,332 B L2-fit):**
  `E4D75EA255C5FC947632E9C18E784DE3D1391887BDB051C1A305A876A08AEFE8`
- **Search Tunables (`.tune` alongside every search DLL, SHA-256 `035A941B…5C77`):**
  `lmr_base 75`, `lmr_div 223`, `null_deep_reduction 5`, `null_deep_depth 6`, `history_bonus 32`
- **CPUID Helper (`makhos_cpuid.dll`):** `A2617592D1F0AAB5CFF585BA22FCDFC9BDF955B42FFEE105A2A11D60C10F0588`
- **Default Search Tier (`bmi2`):** `671FB4BDBB24DD5C218331B4220303258EBAE598E926AB2E8369D4CC6328C1E2`
- **Default C4 Endgame Tier (`bmi2`, `-TbWinBand`):** `083F502F082DBF169FA71F5BA8F28E4005C07CB948916C567900614D2F375DEE`
- **HCE Rollback Profile (`build/makhos_native_accepted.dll`):** `FEEDD39CF16E5F5ABC236452BE897ABE1ECF26B8BA7ADCDA4A25022B868C3DDD` (unchanged)
- **Immutable Rules (`RULESET.json`):** `77528ADDC0E08B17217346C511C7C4084BAD4AF48789955C3EC85EF76A64871F` (unchanged)

## 2. Verification & Strength Evidence

| Gate | Configuration | Result |
|---|---|---|
| Correctness & Parity | `Perft(1..10)`, `verify-native`, `494×2` (`project` + `invincible2`) | `861,842,812`, `0` eval / `0` search mismatches across all runnable ISA tiers |
| Sanitizers | Clang `ASan + UBSan` (`-fno-sanitize-recover=all`) | `0` traps (`NativeLazySmpHandle` 64B alignment fix verified) |
| Double-SPRT Screen (Cycle 48) | 1T, `2s+0.05s`, `invincible2` + TB2–6 vs `swarm/base-8` | **PASS** at 251p (256p final: **`+25.15 ± 11.00 Elo`**, `LLR +3.001`, `139W-271D-102L`) |
| Double-SPRT Confirm (Cycle 48) | 1T, `6s+0.06s`, `invincible2` + TB2–6 vs `swarm/base-8` | **PASS** at 346p (351p final: **`+14.86 ± 8.77 Elo`**, `LLR +3.129`, **0 LL**, `180W-372D-150L`) |
| 12T Head-to-Head (Cycle 49) | 12T/512MB, `10s+0.1s`, 100 pairs vs `swarm/base-8` | **`+6.95 ± 10.69 Elo`**, `37W-130D-33L`, Penta `[0,3,90,7,0]` (0 LL, 0 time overruns) |
| Open-Source Gauntlet (Cycle 51) | **1T/128MB**, Book OFF, `project`, `300ms/move`, 200 games | **UNDEFEATED `183W–17D–0L`** (`95.75%`, **`+541.1` agg. Elo**, 0 losses vs CU_Makhos AlphaZero, MakHosFish-E2, Limakhos, makhos-thai-next-move) |
| Invincible II Match (Cycle 55) | **12T/512MB**, `60s+1s`, **Bare** (Book OFF, Learned Losses OFF) | **UNDEFEATED `100 / 100` (`0W–100D–0L`, 0.00% loss)** — Black `0-48-0`, Red `0-52-0`, median `33.35M` / peak `67.90M NPS`, avg `d46.6` |
| Direct V2 vs V1 (`v1.0.2`) Match (Cycle 56) | **1T/128MB**, `2s+0.05s`, `project` + TB3–6 + C4, **Bare**, 100 games | **`79W–20D–1L` (`89.00%`, `+363.2 ± 68.2 Elo`)**, Penta `[0,0,1,20,29]` (0 lost pairs / 50, 0 illegal/TO) |

## 3. Rollback Contract

- Instant fallback to HCE baseline: pass `--release-profile hce` to `server.py` or `python -m makhos uci`.
- Instant disable of C4 native endgame: pass `--no-native-endgame`.
- Manual ISA tier override: pass `--isa <tier>` (`avx512vnni`, `avxvnni`, `bmi2`, `avx2`, `sse41-popcnt`, `x86-64`, `znver3`) or set `FREED_ISA_TIER`.
