# NNUE in Freed

Freed scores non-terminal positions with a compact integer NNUE (efficiently updatable
neural network). Terminal positions, draw rules, proofs, and endgame tablebases always
take precedence over NNUE.

This document covers both the **V2 U3B2 architecture** (`thai-makhos-pair-921-v3`, active on
`swarm/base-9`) and the historical **V1 architecture** (`thai-makhos-shared-137-v1`, shipped
in `v1.0.x`).

---

## V2 Architecture: U3B2 (`thai-makhos-pair-921-v3`)

### Input features (921 sparse inputs per perspective)

Each position is evaluated from both perspectives (side to move first, opponent second):

| Inputs | Count | Meaning |
|---|---|---|
| Piece on square | 128 | 4 relative piece kinds (own man/king, opponent man/king) × 32 dark squares |
| Reversible clock | 9 | 0, 1–9, 10–19, …, 70–79 reversible plies |
| Occupied adjacent diagonal pairs | 784 | 49 adjacent diagonal board edges × 16 ordered `(cat_a, cat_b)` piece-kind combinations |

- **Board mirroring:** Black indexes squares `0..31`; Red mirrors squares as `31 - sq` and
  swaps perspective color bits so both views share one feature transformer.
- **Incremental updates:** Moves only touch changed squares and their incident diagonal edges
  (pre-filtered in `SpeedPackV3B` by active-edge bitboard masks, cutting empty-edge iterations
  by ~74%). A full refresh happens once at the search root (`ref = 1`).

### Network shape (`FT=256`, 2 output buckets, PSQT linear skip)

```
side to move: 921 sparse inputs ─► FT 256 (int16) ─► Pairwise CReLU (128 u8) ─┐
                                                                              ├─► 256 ─► Sparse L1 (32 u8, linear CReLU) ─► L2 (1) + PSQT[bucket]
opponent:     921 sparse inputs ─► FT 256 (int16) ─► Pairwise CReLU (128 u8) ─┘
```

- **Feature Transformer (`FT=256`):** `921 × 256` `int16` weights (`FEATURE_SCALE = 512`),
  split into two 128-wide halves multiplied pairwise (`clamp(a,0,511) * clamp(b,0,511) >> 11`,
  clamped to `[0, 127]`, yielding 128 `uint8` activations per perspective = 256 hidden inputs).
  Total model payload is **496,144 bytes** (fits cleanly inside a 512 KB per-core L2 cache).
- **Hidden Layer (`L1`, 256 → 32):** `int8` weights (`HIDDEN_WEIGHT_SCALE = 128`) with
  linear clipped ReLU `(clamp(sum, 0, 16319) + 64) >> 7` (`u2_crelu_l1`, `ACTIVATION_SCALE = 128`).
  Because pairwise activations are ~78% zero, Freed uses a Stockfish-style **4-byte-chunk
  Sparse L1** (`MAKHOS_NNUE_SPARSE_L1`) plus deterministic **load-time Co-Activation neuron
  permutation** (`SpeedPackV3B`), packing co-active pairs into contiguous 4-byte chunks
  without modifying `.mknnue` files on disk.
- **Output Buckets & PSQT:** 2 piece-count output buckets (`OUTPUT_BUCKETS = 2`) plus an
  incrementally updated linear PSQT skip connection `(psqt_stm - psqt_opp) / 2`.
- **Centipawn mapping:** Raw output sum maps via a load-time precomputed `600 × atanh(s / 16384)`
  lookup table clipped to `±2000 cp` (`MAKHOS_NNUE_FAST_AVX2`).

### Universal 6-Tier x86-64 SIMD Backends (100% Bit-Exact)

All 6 compiled tiers produce **bit-exact** outputs matching `native/makhos_nnue_scalar.c`
(verified across 494×2 positions and `MAKHOS_NNUE_PARITY_GUARD=1`):

| Tier | Compiler target | Accumulator update (`FT=256`) | Sparse L1 / L2 kernel |
|---|---|---|---|
| `avx512vnni` | `-march=x86-64-v4 -mavx512vnni` | 8× ZMM single-pass | 2× ZMM `vpdpbusd` + `vpmovdb` |
| `avxvnni` | `-march=x86-64-v3 -mavxvnni` | 16× YMM single-pass | 4× YMM `{vex} vpdpbusd` |
| `bmi2` | `-march=x86-64-v3` (fast PEXT) | 16× YMM single-pass | Dual-chain `tzcnt`/`blsr` `vpmaddubsw`+`vpmaddwd` |
| `avx2` | `-march=x86-64-v3 -mno-bmi2` (Zen 1/2 safe) | 16× YMM single-pass | Dual-chain `tzcnt`/`blsr` `vpmaddubsw`+`vpmaddwd` |
| `sse41-popcnt` | `-march=x86-64-v2` | 2× 16 XMM | 8× XMM `pmaddubsw`+`pmaddwd` |
| `x86-64` | `-march=x86-64` | Scalar incremental | Scalar sparse-chunk fallback (no AVX2 required) |

Runtime tier detection is performed once at startup by baseline-compiled `makhos_cpuid`
(`native/makhos_cpuid_inline.h`, `MAKHOS_NO_AVX_TARGET`), validating OS XCR0 YMM/ZMM state
and guarding AMD Family `< 0x19` (Zen 1/+/2) slow microcoded `PEXT`.

---

## Source Layout

- [`native/makhos_nnue_scalar.c`](../native/makhos_nnue_scalar.c): `.mknnue` SHA-256 + bounds
  validator, quantization constants, and exact scalar reference evaluator.
- [`native/makhos_nnue_incremental.c`](../native/makhos_nnue_incremental.c): 64B-aligned
  incremental model, load-time CoAct permutation, lane-folded transposed L1 weights, and
  accumulator state.
- [`native/makhos_nnue_avx2.c`](../native/makhos_nnue_avx2.c): 6-tier SIMD/scalar L0/L1/L2
  evaluators and register-resident fused leaf evaluator (`evaluate_leaf_delta_fast_avx2`).
- [`native/makhos_nnue_avx2_update.c`](../native/makhos_nnue_avx2_update.c): 6-tier
  single-pass and dual-perspective incremental accumulator + PSQT update kernels.
- [`native/makhos_cpuid_inline.h`](../native/makhos_cpuid_inline.h): shared `MAKHOS_NO_AVX_TARGET`
  CPUID/XGETBV feature detector preventing `SIGILL` on unsupported hosts.

---

## Historical V1 Reference (`thai-makhos-shared-137-v1`, `v1.0.x`)

The original V1 network (`build/nnue_quantized_v1/model_a.mknnue`, SHA-256 `07B9AB0F…164C`,
43,872 bytes, magic `MKNNUE1\0`) used 137 sparse inputs (`128` piece-square + `9` clock buckets,
reference oracle in [`makhos/nnue_features.py`](../makhos/nnue_features.py)), two 128-wide
`int16` accumulators (`FEATURE_SCALE = 2048`), a dense `256 → 32 → 1` head (`ACTIVATION_SCALE = 127`,
`HIDDEN_WEIGHT_SCALE = 256`, `OUTPUT_WEIGHT_SCALE = 192`), and gained ~+80 Elo over HCE at 12T
(see [`releases/nnue-v1-20260908`](../releases/nnue-v1-20260908/)). Its training and audit scripts
are archived on the [`research-archive`](https://github.com/1112eee2/Freed/tree/research-archive) branch.
