/*
 * Bit-exact scalar-vs-SIMD NNUE parity harness (works on x86-64 and ARM64 NEON).
 *
 * Compiles makhos_nnue_avx2_update.c directly with the target ISA backend and
 * verifies 0-drift exact integer parity between the scalar reference path and
 * all SIMD fast paths (dense eval, sparse L1/L2 eval, dual accumulator/PSQT
 * update, and fused leaf-delta eval) across 200 deterministic test cases for
 * U3B2 (V2), MKNNUE4 (V4), MKNNUE5 (V5), and MKNNUE9 (V9 + SpeedPackV4-NNUE).
 */
#define MAKHOS_API static
#define MAKHOS_NNUE_SEARCH_CANDIDATE 1
#define MAKHOS_NNUE_FAST_AVX2 1
#define MAKHOS_NNUE_SPARSE_L1 1
#define MAKHOS_NNUE_U2 1
#define MAKHOS_NNUE_U3 1
#ifndef MAKHOS_NNUE_V9
#define MAKHOS_NNUE_V9 0
#endif
#ifndef MAKHOS_NNUE_V5
#define MAKHOS_NNUE_V5 0
#endif
#ifndef MAKHOS_NNUE_V4
#define MAKHOS_NNUE_V4 0
#endif
#if !MAKHOS_NNUE_V4 && !MAKHOS_NNUE_V5 && !MAKHOS_NNUE_V9
#ifndef MAKHOS_NNUE_BUCKETS
#define MAKHOS_NNUE_BUCKETS 2
#endif
#ifndef MAKHOS_NNUE_FEATURE_WIDTH
#define MAKHOS_NNUE_FEATURE_WIDTH 256
#endif
#endif
#ifndef MAKHOS_NNUE_HIDDEN_WIDTH
#define MAKHOS_NNUE_HIDDEN_WIDTH 32
#endif
#ifndef MAKHOS_SPEEDPACK_V3
#define MAKHOS_SPEEDPACK_V3 1
#endif
#ifndef MAKHOS_SPEEDPACK_V3B
#define MAKHOS_SPEEDPACK_V3B 1
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "makhos_nnue_avx2_update.c"

static uint64_t rng_state = UINT64_C(0x9E3779B97F4A7C15);

static uint32_t next_u32(void) {
    uint64_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    rng_state = x;
    return (uint32_t)(x >> 16);
}

static int32_t next_range(int32_t lo, int32_t hi) {
    uint32_t span = (uint32_t)(hi - lo + 1);
    return lo + (int32_t)(next_u32() % span);
}

static int populate_synthetic_model(MakhosNnueIncrementalModel *inc) {
    memset(inc, 0, sizeof(*inc));
    inc->magic = INCREMENTAL_MODEL_MAGIC;
#if MAKHOS_SPEEDPACK_V4_NNUE
    MakhosNnueScalar *m = (MakhosNnueScalar *)calloc(1U, sizeof(*m));
    if (m == NULL) return 0;
    inc->cold_scalar = m;
#else
    MakhosNnueScalar *m = &inc->scalar;
#endif

#if MAKHOS_NNUE_V9
    for (size_t row = 0U; row < PSQT_DIMS; ++row) {
        for (size_t col = 0U; col < FEATURE_WIDTH; ++col) {
            m->base_weights[row][col] = (int16_t)next_range(-420, 420);
        }
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            m->psqt_weights[row][b] = next_range(-1500, 1500);
        }
    }
    for (size_t row = 0U; row < INPUT_DIMENSIONS - PSQT_DIMS; ++row) {
        for (size_t col = 0U; col < FEATURE_WIDTH; ++col) {
            m->pair_weights[row][col] = (int8_t)next_range(-100, 100);
        }
    }
#else
    for (size_t row = 0U; row < INPUT_DIMENSIONS; ++row) {
        for (size_t col = 0U; col < FEATURE_WIDTH; ++col) {
            m->feature_weights[row][col] = (int16_t)next_range(-420, 420);
        }
        if (row < PSQT_DIMS) {
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
                m->psqt_weights[row][b] = next_range(-1500, 1500);
            }
        }
    }
#endif
    for (size_t col = 0U; col < FEATURE_WIDTH; ++col) {
        /* Mix negative, zero, and positive biases to exercise sparse chunks and clamping. */
        m->feature_bias[col] = (int16_t)next_range(-600, 600);
    }
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
            for (size_t c = 0U; c < HIDDEN_INPUT_WIDTH; ++c) {
                m->hidden_weights[b][r][c] = (int8_t)next_range(-64, 64);
            }
            m->hidden_bias[b][r] = next_range(-2000, 4000);
        }
#if MAKHOS_NNUE_V5
        for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
            for (size_t c = 0U; c < HIDDEN1_DUAL_WIDTH; ++c) {
                m->l2_weights[b][r2][c] = (int8_t)next_range(-64, 64);
            }
            m->l2_bias[b][r2] = next_range(-2000, 4000);
        }
#endif
        for (size_t c = 0U; c < OUTPUT_INPUT_WIDTH; ++c) {
            m->output_weights[b][c] = (int8_t)next_range(-64, 64);
        }
        m->output_bias[b] = next_range(-1000, 1000);
    }
#if MAKHOS_SPEEDPACK_V4_NNUE
    memcpy(inc->base_weights, m->base_weights, sizeof(inc->base_weights));
    memcpy(inc->pair_weights, m->pair_weights, sizeof(inc->pair_weights));
    memcpy(inc->feature_bias, m->feature_bias, sizeof(inc->feature_bias));
    memcpy(inc->psqt_weights, m->psqt_weights, sizeof(inc->psqt_weights));
#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI
    static const uint8_t PACK_CHUNK_SUB[16] = {0, 1, 8,  9,  2, 3, 10, 11,
                                               4, 5, 12, 13, 6, 7, 14, 15};
#elif MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
    static const uint8_t PACK_CHUNK_SUB[8] = {0, 1, 4, 5, 2, 3, 6, 7};
    static const uint8_t L1_OUT_PERM[32] = {0,  1,  2,  3,  8,  9,  10, 11, 16, 17, 18,
                                            19, 24, 25, 26, 27, 4,  5,  6,  7,  12, 13,
                                            14, 15, 20, 21, 22, 23, 28, 29, 30, 31};
    static const uint8_t H2_OUT_PERM[16] = {0, 1, 2, 3, 8, 9, 10, 11, 4, 5, 6, 7, 12, 13, 14, 15};
#endif
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        for (size_t k = 0U; k < HIDDEN_INPUT_WIDTH / 4U; ++k) {
#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI
            const size_t src_k = (k & ~(size_t)15U) | (size_t)PACK_CHUNK_SUB[k & 15U];
#elif MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_k = (k & ~(size_t)7U) | (size_t)PACK_CHUNK_SUB[k & 7U];
#else
            const size_t src_k = k;
#endif
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
                for (size_t c = 0U; c < 4U; ++c) {
                    inc->hidden_weights_t[b][k][r][c] = m->hidden_weights[b][r][src_k * 4U + c];
                }
            }
        }
        memcpy(inc->hidden_bias[b], m->hidden_bias[b], sizeof(inc->hidden_bias[b]));
        for (size_t c = 0U; c < HIDDEN_WIDTH / 4U; ++c) {
            for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
                for (size_t j = 0U; j < 4U; ++j) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
                    const size_t src_r = (size_t)L1_OUT_PERM[c * 4U + j];
#else
                    const size_t src_r = c * 4U + j;
#endif
                    inc->l2_weights_t[b][c][r2][j] = m->l2_weights[b][r2][src_r];
                    inc->l2_weights_t[b][HIDDEN_WIDTH / 4U + c][r2][j] =
                        m->l2_weights[b][r2][HIDDEN_WIDTH + src_r];
                }
            }
        }
        memcpy(inc->l2_bias[b], m->l2_bias[b], sizeof(inc->l2_bias[b]));
        for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            inc->output_weights_perm[b][r2] = m->output_weights[b][H2_OUT_PERM[r2]];
#else
            inc->output_weights_perm[b][r2] = m->output_weights[b][r2];
#endif
        }
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_r = (r & ~(size_t)31U) + (size_t)L1_OUT_PERM[r & 31U];
#else
            const size_t src_r = r;
#endif
            inc->output_weights_perm[b][HIDDEN2_WIDTH + r] =
                m->output_weights[b][HIDDEN2_WIDTH + src_r];
            inc->output_weights_perm[b][HIDDEN2_WIDTH + HIDDEN_WIDTH + r] =
                m->output_weights[b][HIDDEN2_WIDTH + HIDDEN_WIDTH + src_r];
        }
        inc->output_bias[b] = m->output_bias[b];
    }
#elif MAKHOS_SPEEDPACK_V3B
#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI
    static const uint8_t PACK_CHUNK_SUB[16] = {0, 1, 8,  9,  2, 3, 10, 11,
                                               4, 5, 12, 13, 6, 7, 14, 15};
#elif MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
    static const uint8_t PACK_CHUNK_SUB[8] = {0, 1, 4, 5, 2, 3, 6, 7};
    static const uint8_t L1_OUT_PERM[32] = {0,  1,  2,  3,  8,  9,  10, 11, 16, 17, 18,
                                            19, 24, 25, 26, 27, 4,  5,  6,  7,  12, 13,
                                            14, 15, 20, 21, 22, 23, 28, 29, 30, 31};
#endif
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        for (size_t k = 0U; k < HIDDEN_INPUT_WIDTH / 4U; ++k) {
#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI
            const size_t src_k = (k & ~(size_t)15U) | (size_t)PACK_CHUNK_SUB[k & 15U];
#elif MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_k = (k & ~(size_t)7U) | (size_t)PACK_CHUNK_SUB[k & 7U];
#else
            const size_t src_k = k;
#endif
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
                for (size_t c = 0U; c < 4U; ++c) {
                    inc->hidden_weights_t[b][k][r][c] = m->hidden_weights[b][r][src_k * 4U + c];
                }
            }
        }
#if MAKHOS_NNUE_V5
        for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
            inc->output_weights_perm[b][r2] = m->output_weights[b][r2];
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
                const size_t src_r = (r & ~(size_t)31U) + (size_t)L1_OUT_PERM[r & 31U];
#else
                const size_t src_r = r;
#endif
                inc->l2_weights_perm[b][r2][r] = m->l2_weights[b][r2][src_r];
                inc->l2_weights_perm[b][r2][HIDDEN_WIDTH + r] =
                    m->l2_weights[b][r2][HIDDEN_WIDTH + src_r];
            }
        }
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_r = (r & ~(size_t)31U) + (size_t)L1_OUT_PERM[r & 31U];
#else
            const size_t src_r = r;
#endif
            inc->output_weights_perm[b][HIDDEN2_WIDTH + r] =
                m->output_weights[b][HIDDEN2_WIDTH + src_r];
            inc->output_weights_perm[b][HIDDEN2_WIDTH + HIDDEN_WIDTH + r] =
                m->output_weights[b][HIDDEN2_WIDTH + HIDDEN_WIDTH + src_r];
        }
#else
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_r = (r & ~(size_t)31U) + (size_t)L1_OUT_PERM[r & 31U];
            inc->output_weights_perm[b][r] = m->output_weights[b][src_r];
#if MAKHOS_NNUE_V4
            inc->output_weights_perm[b][HIDDEN_WIDTH + r] =
                m->output_weights[b][HIDDEN_WIDTH + src_r];
#endif
#else
            inc->output_weights_perm[b][r] = m->output_weights[b][r];
#if MAKHOS_NNUE_V4
            inc->output_weights_perm[b][HIDDEN_WIDTH + r] = m->output_weights[b][HIDDEN_WIDTH + r];
#endif
#endif
        }
#endif
    }
#else
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        for (size_t k = 0U; k < HIDDEN_INPUT_WIDTH / 4U; ++k) {
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
                for (size_t c = 0U; c < 4U; ++c) {
                    inc->hidden_weights_t[b][k][r][c] = m->hidden_weights[b][r][k * 4U + c];
                }
            }
        }
    }
#endif
    return 1;
}

static void free_synthetic_model(MakhosNnueIncrementalModel *inc) {
    if (inc == NULL) return;
#if MAKHOS_SPEEDPACK_V4_NNUE
    free(inc->cold_scalar);
#endif
#if MAKHOS_SPEEDPACK_V3
    makhos_nnue_free_aligned64(inc);
#else
    free(inc);
#endif
}

static void scalar_apply_delta(const MakhosNnueScalar *m, const int16_t *src, int16_t *dst,
                               const uint16_t *rem, uint32_t rc, const uint16_t *add, uint32_t ac,
                               const int32_t *psqt_src, int32_t *psqt_dst) {
    memcpy(dst, src, sizeof(int16_t) * FEATURE_WIDTH);
    memcpy(psqt_dst, psqt_src, sizeof(int32_t) * OUTPUT_BUCKETS);
    for (uint32_t i = 0U; i < rc; ++i) {
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            dst[c] = (int16_t)((uint16_t)dst[c] - (uint16_t)nnue_ft_weight_i16(m, rem[i], c));
        }
        if (rem[i] < PSQT_DIMS) {
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
                psqt_dst[b] -= m->psqt_weights[rem[i]][b];
            }
        }
    }
    for (uint32_t i = 0U; i < ac; ++i) {
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            dst[c] = (int16_t)((uint16_t)dst[c] + (uint16_t)nnue_ft_weight_i16(m, add[i], c));
        }
        if (add[i] < PSQT_DIMS) {
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
                psqt_dst[b] += m->psqt_weights[add[i]][b];
            }
        }
    }
}

int main(void) {
#if MAKHOS_SPEEDPACK_V3
    MakhosNnueIncrementalModel *inc =
        (MakhosNnueIncrementalModel *)makhos_nnue_alloc_aligned64(sizeof(*inc));
#else
    MakhosNnueIncrementalModel *inc = (MakhosNnueIncrementalModel *)malloc(sizeof(*inc));
#endif
    if (inc == NULL || !populate_synthetic_model(inc)) {
        fprintf(stderr, "allocation failed\n");
        free_synthetic_model(inc);
        return 1;
    }
    const MakhosNnueScalar *m = MAKHOS_INC_SCALAR(inc);

    const char *backend_name =
#if MAKHOS_NNUE_BACKEND_NEON
#if defined(__ARM_FEATURE_DOTPROD)
        "arm64-dotprod";
#else
        "arm64-neon";
#endif
#elif MAKHOS_NNUE_BACKEND_AVX512VNNI
        "avx512vnni";
#elif MAKHOS_NNUE_BACKEND_AVXVNNI
        "avxvnni";
#elif MAKHOS_NNUE_BACKEND_AVX2
        "avx2";
#elif MAKHOS_NNUE_BACKEND_SSE41
        "sse41";
#else
        "scalar";
#endif

    for (int tc = 0; tc < 200; ++tc) {
        _Alignas(64) int16_t acc_r[FEATURE_WIDTH];
        _Alignas(64) int16_t acc_b[FEATURE_WIDTH];
        int32_t psqt_r[OUTPUT_BUCKETS];
        int32_t psqt_b[OUTPUT_BUCKETS];
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            /* Include edge values (negative, 0, 2047, >2047) on first case. */
            if (tc == 0) {
                acc_r[c] = (int16_t)((c % 5U == 0U) ? -100 : (c % 5U == 1U ? 0 : 2047));
                acc_b[c] = (int16_t)((c % 3U == 0U) ? 2500 : 1024);
            } else {
                acc_r[c] = (int16_t)next_range(-1500, 2600);
                acc_b[c] = (int16_t)next_range(-1500, 2600);
            }
        }
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            psqt_r[b] = next_range(-20000, 20000);
            psqt_b[b] = next_range(-20000, 20000);
        }
        size_t bucket = (size_t)(tc % OUTPUT_BUCKETS);

        int32_t ref_sum = 0;
        int32_t simd_dense = 0;
        if (!evaluate_accumulator_sums(m, acc_r, acc_b, bucket, psqt_r[bucket], psqt_b[bucket],
                                       &ref_sum)) {
            fprintf(stderr, "scalar eval failed at case %d\n", tc);
            free_synthetic_model(inc);
            return 1;
        }
        if (!evaluate_accumulator_sums_avx2(m, acc_r, acc_b, bucket, psqt_r[bucket], psqt_b[bucket],
                                            &simd_dense)) {
            fprintf(stderr, "simd dense eval failed at case %d\n", tc);
            free_synthetic_model(inc);
            return 1;
        }
        int32_t simd_sparse = evaluate_accumulator_sums_sparse_avx2(inc, acc_r, acc_b, bucket,
                                                                    psqt_r[bucket], psqt_b[bucket]);
        if (simd_dense != ref_sum || simd_sparse != ref_sum) {
            fprintf(stderr, "MISMATCH (%s) case=%d: scalar=%d dense=%d sparse=%d\n", backend_name,
                    tc, ref_sum, simd_dense, simd_sparse);
            free_synthetic_model(inc);
            return 1;
        }

        /* Test incremental dual update + fused leaf-delta parity. */
        uint16_t rem_r[8], rem_b[8], add_r[8], add_b[8];
#if (defined(MAKHOS_NNUE_V4) && MAKHOS_NNUE_V4) || (defined(MAKHOS_NNUE_V5) && MAKHOS_NNUE_V5) ||  \
    (defined(MAKHOS_NNUE_V9) && MAKHOS_NNUE_V9)
        uint32_t rc_base = (uint32_t)next_range(1, 3);
        uint32_t rc_pair = (uint32_t)next_range(0, 3);
        uint32_t rc = rc_base + rc_pair;
        uint32_t ac_base = (uint32_t)next_range(1, 3);
        uint32_t ac_pair = (uint32_t)next_range(0, 3);
        uint32_t ac = ac_base + ac_pair;
        for (uint32_t i = 0U; i < rc_base; ++i) {
            rem_r[i] = (uint16_t)next_range(0, PSQT_DIMS - 1);
            rem_b[i] = (uint16_t)next_range(0, PSQT_DIMS - 1);
        }
        for (uint32_t i = rc_base; i < rc; ++i) {
            rem_r[i] = (uint16_t)next_range(PSQT_DIMS, INPUT_DIMENSIONS - 1);
            rem_b[i] = (uint16_t)next_range(PSQT_DIMS, INPUT_DIMENSIONS - 1);
        }
        for (uint32_t i = 0U; i < ac_base; ++i) {
            add_r[i] = (uint16_t)next_range(0, PSQT_DIMS - 1);
            add_b[i] = (uint16_t)next_range(0, PSQT_DIMS - 1);
        }
        for (uint32_t i = ac_base; i < ac; ++i) {
            add_r[i] = (uint16_t)next_range(PSQT_DIMS, INPUT_DIMENSIONS - 1);
            add_b[i] = (uint16_t)next_range(PSQT_DIMS, INPUT_DIMENSIONS - 1);
        }
#else
        uint32_t rc = (uint32_t)next_range(1, 6);
        uint32_t ac = (uint32_t)next_range(1, 6);
        for (uint32_t i = 0U; i < rc; ++i) {
            rem_r[i] = (uint16_t)next_range(0, INPUT_DIMENSIONS - 1);
            rem_b[i] = (uint16_t)next_range(0, INPUT_DIMENSIONS - 1);
        }
        for (uint32_t i = 0U; i < ac; ++i) {
            add_r[i] = (uint16_t)next_range(0, INPUT_DIMENSIONS - 1);
            add_b[i] = (uint16_t)next_range(0, INPUT_DIMENSIONS - 1);
        }
#endif

        _Alignas(64) int16_t ref_r[FEATURE_WIDTH], ref_b[FEATURE_WIDTH];
        _Alignas(64) int16_t got_r[FEATURE_WIDTH], got_b[FEATURE_WIDTH];
        int32_t ref_pr[OUTPUT_BUCKETS], ref_pb[OUTPUT_BUCKETS];
        int32_t got_pr[OUTPUT_BUCKETS], got_pb[OUTPUT_BUCKETS];
        scalar_apply_delta(m, acc_r, ref_r, rem_r, rc, add_r, ac, psqt_r, ref_pr);
        scalar_apply_delta(m, acc_b, ref_b, rem_b, rc, add_b, ac, psqt_b, ref_pb);
#if MAKHOS_SPEEDPACK_V4_NNUE
        update_accumulator_dual_fast_v4(inc, acc_r, got_r, acc_b, got_b, rem_r, rem_b, rc_base, rc,
                                        add_r, add_b, ac_base, ac, psqt_r, got_pr, psqt_b, got_pb);
#else
        update_accumulator_dual_fast_avx2(m, acc_r, got_r, acc_b, got_b, rem_r, rem_b, rc, add_r,
                                          add_b, ac, psqt_r, got_pr, psqt_b, got_pb);
#endif
        if (memcmp(ref_r, got_r, sizeof(ref_r)) != 0 || memcmp(ref_b, got_b, sizeof(ref_b)) != 0 ||
            memcmp(ref_pr, got_pr, sizeof(ref_pr)) != 0 ||
            memcmp(ref_pb, got_pb, sizeof(ref_pb)) != 0) {
            fprintf(stderr, "DUAL UPDATE MISMATCH (%s) case=%d\n", backend_name, tc);
            free_synthetic_model(inc);
            return 1;
        }

        int32_t ref_child = 0;
        if (!evaluate_accumulator_sums(m, ref_r, ref_b, bucket, ref_pr[bucket], ref_pb[bucket],
                                       &ref_child)) {
            fprintf(stderr, "scalar child eval failed at case %d\n", tc);
            free_synthetic_model(inc);
            return 1;
        }
#if MAKHOS_SPEEDPACK_V4_NNUE
        int32_t leaf_v4 = evaluate_leaf_delta_fast_v4(
            inc, acc_r, acc_b, rem_r, rc_base, rc, add_r, ac_base, ac, rem_b, rc_base, rc, add_b,
            ac_base, ac, bucket, psqt_r[bucket], psqt_b[bucket]);
        if (leaf_v4 != ref_child) {
            fprintf(stderr, "LEAF DELTA V4 MISMATCH (%s) case=%d: scalar=%d leaf_v4=%d\n",
                    backend_name, tc, ref_child, leaf_v4);
            free_synthetic_model(inc);
            return 1;
        }
#endif
        int32_t leaf_child =
            evaluate_leaf_delta_fast_avx2(inc, acc_r, acc_b, rem_r, rc, add_r, ac, rem_b, rc, add_b,
                                          ac, bucket, psqt_r[bucket], psqt_b[bucket]);
        if (leaf_child != ref_child) {
            fprintf(stderr, "LEAF DELTA MISMATCH (%s) case=%d: scalar=%d leaf=%d\n", backend_name,
                    tc, ref_child, leaf_child);
            free_synthetic_model(inc);
            return 1;
        }
    }

    printf("NNUE SIMD parity PASS: backend=%s cases=200 drift=0 (FT=%d H=%d B=%d SP4=%d)\n",
           backend_name, FEATURE_WIDTH, HIDDEN_WIDTH, OUTPUT_BUCKETS,
           (int)MAKHOS_SPEEDPACK_V4_NNUE);
    free_synthetic_model(inc);
    return 0;
}
