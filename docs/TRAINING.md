# Training & Quantizing NNUE Models for Freed

This guide covers the exact binary contract, training requirements, quantization procedure,
parity checks, and model-pinning workflow for **Freed V2/V3** NNUE networks (`MKNNUE2`/`MKNNUE3`).
For the network topology and SIMD kernel architecture, see [NNUE.md](NNUE.md).

---

## 1. Supported Architectures & Cache Budget

Freed's C17 multi-ISA kernels (`native/makhos_nnue_scalar.c`, `native/makhos_nnue_avx2.c`,
`native/makhos_nnue_avx2_update.c`) compile for the following `U3` (`thai-makhos-pair-921-v3`)
dimensions via `-D` flags (or `NNUE_FT`, `NNUE_H`, `NNUE_BUCKETS` in `Makefile`):

| Parameter | Macro | Supported Values | Default (`v2.0.0`) |
| --- | --- | --- | --- |
| Input features | `MAKHOS_NNUE_U3=1` | `921` (`128` piece-sq + `9` clock + `784` diag pairs) | `921` |
| Feature width (`FT`) | `MAKHOS_NNUE_FEATURE_WIDTH` | `256`, `384`, `512` (multiple of `64`) | `256` |
| Hidden width (`H`) | `MAKHOS_NNUE_HIDDEN_WIDTH` | `32`, `64` | `32` |
| Output buckets (`B`) | `MAKHOS_NNUE_BUCKETS` | `1`, `2`, `5` | `2` |

Exact `MKNNUE3` payload sizes (`total = 188 + payload` bytes):

- `U3B2` (`256×32`, `B=2`): `496,144` B payload (`496,332` B total) — **fits 512 KB L2 cache**
- `U3B5` (`256×32`, `B=5`): `532,264` B payload (`532,452` B total; hot FT weights stay `471,552` B)
- `U3B2` (`384×32`, `B=2`): `740,368` B payload
- `U3B2` (`512×64`, `B=2`): `1,017,680` B payload

> **Cache budget note:** On CPUs with 512 KB per-core L2 cache (e.g., Zen 3), `FT=512`
> (~1,018 KB) spills out of L2 and reduces NPS by ~19–27%. At longer time controls where
> most games reach 6-piece tablebases, that NPS loss cancels out modest validation-loss
> gains. Prefer L2-resident `FT=256` designs and spend capacity on bucketization, better
> activation/data, and selfplay diversity rather than raw FT width.

---

## 2. Quantization Constants & Output Buckets

All `U2`/`U3` networks share fixed integer quantization scales (enforced by
`native/makhos_nnue_scalar.c`):

| Constant | Value | Meaning |
| --- | ---: | --- |
| `FEATURE_SCALE` | `512` | `int16` FT weight & bias scale |
| `ACTIVATION_SCALE` | `128` | `uint8` pairwise CReLU & L1 activation scale |
| `HIDDEN_WEIGHT_SCALE` | `128` | `int8` L1 weight scale |
| `OUTPUT_WEIGHT_SCALE` | `128` | `int8` L2 output weight scale |
| `NONTERMINAL_CP_BOUND` | `30000` | Clamped non-terminal centipawn bound |

Pairwise activation (per perspective, `PAIR_WIDTH = FT / 2`):

```text
y[i] = clamp( (clamp(a[i], 0, 511) * clamp(b[i], 0, 511)) >> 11, 0, 127 )
```

Piece-count bucket mapping (`B` = total pieces on board, `1..16`):

- **`OUTPUT_BUCKETS == 1`:** all positions → bucket `0`
- **`OUTPUT_BUCKETS == 2`:** `<= 7` pieces → bucket `0`; `8..16` pieces → bucket `1`
- **`OUTPUT_BUCKETS == 5`:** `<= 6` → `0`, `7..8` → `1`, `9..10` → `2`, `11..12` → `3`, `13..16` → `4`

When quantizing:
1. Verify no `int16` accumulator overflow across the training/validation sample:
   `max(|acc|) <= 32767`.
2. Verify `int8` clipping rates for L1 and L2 weights stay negligible and check sign-mismatch
   rate against the float checkpoint.
3. For `B=2` models, verify evaluation continuity across the `7p`/`8p` bucket boundary.

---

## 3. Binary Format (`MKNNUE3`, 188-Byte Header)

All integer header and payload fields are little-endian.

| Offset | Size | Field | Value / Notes |
| ---: | ---: | --- | --- |
| `0` | `8` | Magic | `"MKNNUE3\0"` (`B > 1`), `"MKNNUE2\0"` (`B == 1`), `"MKNNUE1\0"` (V1) |
| `8` | `4` | Format version | `3` (`B > 1`), `2` (`B == 1`), `1` (V1) |
| `12` | `4` | Header bytes | `188` |
| `16` | `4` | Input dimensions | `921` (`U3`) or `137` (`U2`/`V1`) |
| `20` | `4` | Feature width | `FT` (`256`, `384`, `512`) |
| `24` | `4` | Hidden width | `H` (`32`, `64`) |
| `28` | `4` | Output width | `OUTPUT_BUCKETS` (`1`, `2`, `5`) |
| `32` | `4` | `FEATURE_SCALE` | `512` (`U2`/`U3`) |
| `36` | `4` | `ACTIVATION_SCALE` | `128` (`U2`/`U3`) |
| `40` | `4` | `HIDDEN_WEIGHT_SCALE` | `128` (`U2`/`U3`) |
| `44` | `4` | `OUTPUT_WEIGHT_SCALE` | `128` (`U2`/`U3`) |
| `48` | `4` | `NONTERMINAL_CP_BOUND` | `30000` |
| `52` | `32` | Feature spec SHA-256 | `SHA-256("thai-makhos-pair-921-v3")` for `U3` |
| `84` | `32` | Ruleset SHA-256 | `SHA-256(RULESET.json)` raw bytes |
| `116` | `32` | Source model SHA-256 | Digest of the float checkpoint before quantization |
| `148` | `8` | Payload length | `uint64` exact byte size of payload |
| `156` | `32` | Payload SHA-256 | Digest of bytes `[188 : 188 + payload_length]` |

Payload layout order (`U2`/`U3`):
1. `feature_weights[INPUT_DIMENSIONS][FEATURE_WIDTH]` (`int16`)
2. `feature_bias[FEATURE_WIDTH]` (`int16`)
3. For each bucket `b` in `0 .. OUTPUT_BUCKETS - 1`:
   - `hidden_weights[b][HIDDEN_WIDTH][HIDDEN_INPUT_WIDTH]` (`int8`)
   - `hidden_bias[b][HIDDEN_WIDTH]` (`int32`)
   - `output_weights[b][HIDDEN_WIDTH]` (`int8`)
   - `output_bias[b]` (`int32`)
4. `psqt_weights[INPUT_DIMENSIONS][OUTPUT_BUCKETS]` (`int32`)

Every native loader checks the magic, dimensions, scales, feature SHA-256, ruleset SHA-256,
pinned source-model SHA-256, and payload SHA-256 before accepting a model.

---

## 4. Contract Hash Header (`gen_nnue_sha_header.py`)

`native/makhos_nnue_known_hashes.h` is auto-generated from `RULESET.json` and the frozen
feature-ABI digests. Never edit it by hand:

```bash
# Regenerate after an intentional, verified contract change (rare)
python -B tools/nnue2/gen_nnue_sha_header.py

# Verify no drift (also run in CI via `make check-nnue`)
python -B tools/nnue2/gen_nnue_sha_header.py --check
```

---

## 5. Model Pinning & Candidate Builds

Each compiled search binary pins exactly one `.mknnue` model via a small C header passed
with `-include` (never silently accepts arbitrary weights). Generate a pin header for your
quantized `model.mknnue` containing:

```c
#ifndef MAKHOS_NNUE_MODEL_PIN_H
#define MAKHOS_NNUE_MODEL_PIN_H

#define MAKHOS_NNUE_MODEL_PINNED 1
#define MAKHOS_NNUE_PIN_MODEL_SHA256_TEXT "<UPPERCASE_MODEL_SHA256>"
#define MAKHOS_NNUE_PIN_MODEL_SHA256 { 0x.., /* 32 bytes */ }
#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256_TEXT "<UPPERCASE_HEADER_BYTES_116_148_SHA256>"
#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256 { 0x.., /* 32 bytes */ }

#endif
```

Pass the pin header into either the Universal bundle builder or the standalone binary build:

```bash
# Linux/macOS: Universal 6-tier shared libraries
bash tools/build/build_universal.sh \
  --output build/candidate \
  --tiers x86-64,sse41-popcnt,avx2,bmi2,avxvnni,avx512vnni \
  --feature-width 256 --hidden-width 32 --nnue-buckets 5 \
  --model-pin path/to/model_pin.h \
  --model path/to/model.mknnue \
  --speedpack-v3b --persistent-smp-pool --lto

# Linux/macOS: Standalone 6-tier single binary (freed)
make standalone STANDALONE_NNUE=1 NNUE_FT=256 NNUE_H=32 NNUE_BUCKETS=5 \
  MODEL_PIN=path/to/model_pin.h
```

```powershell
# Windows: Universal 6-tier bundle
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\build\build_universal.ps1 `
    -OutputDirectory build\candidate `
    -FeatureWidth 256 -HiddenWidth 32 -NnueBuckets 5 `
    -ModelPin path\to\model_pin.h -Model path\to\model.mknnue `
    -SpeedPackV3B -PersistentSmpPool -Lto
```

---

## 6. Parity & Promotion Requirements

Before testing a candidate net in SPRT:
1. Run C17 parity checks comparing `makhos_nnue_scalar.c` against the SIMD backend
   (`avx2`/`sse41-popcnt`/`avxvnni`/`avx512vnni`) and full vs incremental evaluation over
   at least 50,000 real positions — require **`0` mismatches**.
2. Measure search NPS against the current production baseline at fixed depth to confirm
   cache/ISA behavior matches expectations.
3. Gate promotion using the Double-Confirmation SPRT protocol documented in
   [TESTING.md](TESTING.md). Do not promote based on validation loss, AUC, or NPS alone.
