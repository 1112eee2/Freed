#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#if defined(_WIN32)
#include <windows.h>
#endif

#include "makhos_nnue_incremental.c"
#if MAKHOS_NNUE_ARCH_X86
#include <immintrin.h>
#elif MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_NEON
#include <arm_neon.h>
#endif
#include "makhos_cpuid_inline.h"

#ifndef MAKHOS_NNUE_FORCE_NO_AVX2
#define MAKHOS_NNUE_FORCE_NO_AVX2 0
#endif

#ifndef MAKHOS_NNUE_FAST_AVX2
#define MAKHOS_NNUE_FAST_AVX2 0
#endif

#ifndef MAKHOS_NNUE_SPARSE_L1
#define MAKHOS_NNUE_SPARSE_L1 0
#endif

#if MAKHOS_NNUE_EXTENDED_ISA && (defined(__AVX2__) || MAKHOS_NNUE_BACKEND_SCALAR ||                \
                                 MAKHOS_NNUE_BACKEND_SSE41 || MAKHOS_NNUE_BACKEND_NEON)
#define MAKHOS_AVX2_TARGET
#elif defined(__clang__) || defined(__GNUC__)
#define MAKHOS_AVX2_TARGET __attribute__((target("avx2")))
#else
#define MAKHOS_AVX2_TARGET
#endif

#if defined(_WIN32) && !defined(PF_AVX2_INSTRUCTIONS_AVAILABLE)
#define PF_AVX2_INSTRUCTIONS_AVAILABLE 40
#endif

static atomic_int cached_avx2_support = 0;

static MAKHOS_NO_AVX_TARGET int detect_avx2_support(void) {
#if !MAKHOS_NNUE_ARCH_X86 || MAKHOS_NNUE_FORCE_NO_AVX2
    return 0;
#elif defined(_WIN32)
    return IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != 0;
#elif defined(__clang__) || defined(__GNUC__)
    __builtin_cpu_init();
    return __builtin_cpu_supports("avx2") != 0;
#else
    return 0;
#endif
}

static MAKHOS_CPUID_NOINLINE MAKHOS_NO_AVX_TARGET int avx2_supported_cached(void) {
    int state = atomic_load_explicit(&cached_avx2_support, memory_order_relaxed);
    if (state == 0) {
        int detected = detect_avx2_support() ? 2 : 1;
        int expected = 0;
        if (!atomic_compare_exchange_strong_explicit(&cached_avx2_support, &expected, detected,
                                                     memory_order_relaxed, memory_order_relaxed)) {
            state = expected;
        } else {
            state = detected;
        }
    }
    return state == 2;
}

#if MAKHOS_NNUE_EXTENDED_ISA
#if !MAKHOS_NNUE_ARCH_X86 || (defined(MAKHOS_ISA_TIER) && (MAKHOS_ISA_TIER == 0)) ||               \
    MAKHOS_NNUE_FORCE_NO_AVX2
static MAKHOS_CPUID_NOINLINE MAKHOS_NO_AVX_TARGET int native_nnue_isa_host_supported(void) {
    return 1;
}
#elif defined(MAKHOS_ISA_TIER) && (MAKHOS_ISA_TIER >= 1)
static MAKHOS_NO_AVX_TARGET int detect_compiled_isa_support(void) {
    return makhos_cpuid_tier_id_supported(makhos_cpuid_detect_features(), MAKHOS_ISA_TIER);
}

static atomic_int cached_isa_support = 0;

static MAKHOS_CPUID_NOINLINE MAKHOS_NO_AVX_TARGET int native_nnue_isa_host_supported(void) {
    int state = atomic_load_explicit(&cached_isa_support, memory_order_relaxed);
    if (state == 0) {
        int detected = detect_compiled_isa_support() ? 2 : 1;
        int expected = 0;
        if (!atomic_compare_exchange_strong_explicit(&cached_isa_support, &expected, detected,
                                                     memory_order_relaxed, memory_order_relaxed)) {
            state = expected;
        } else {
            state = detected;
        }
    }
    return state == 2;
}
#else
static MAKHOS_CPUID_NOINLINE MAKHOS_NO_AVX_TARGET int native_nnue_isa_host_supported(void) {
    return avx2_supported_cached();
}
#endif
#endif /* MAKHOS_NNUE_EXTENDED_ISA */

#if !MAKHOS_NNUE_EXTENDED_ISA

#if MAKHOS_NNUE_U2
static MAKHOS_AVX2_TARGET inline __m256i nnue_pairwise_avx2_legacy(__m256i a, __m256i b) {
    return _mm256_mulhrs_epi16(_mm256_slli_epi16(a, 4), b);
}
#endif

static MAKHOS_AVX2_TARGET void activate_accumulator_avx2(const int16_t input[FEATURE_WIDTH],
                                                         int8_t output[FEATURE_WIDTH]) {
    const __m256i zero = _mm256_setzero_si256();
    const __m256i maximum = _mm256_set1_epi32(FEATURE_SCALE);
    const __m256i multiplier = _mm256_set1_epi32(ACTIVATION_SCALE);
    const __m256i rounding = _mm256_set1_epi32(FEATURE_SCALE / 2);
    const __m128i zero128 = _mm_setzero_si128();
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 8U) {
        __m128i encoded = _mm_loadu_si128((const __m128i *)(const void *)(input + column));
        __m256i values = _mm256_cvtepi16_epi32(encoded);
        values = _mm256_max_epi32(values, zero);
        values = _mm256_min_epi32(values, maximum);
        values = _mm256_mullo_epi32(values, multiplier);
        values = _mm256_add_epi32(values, rounding);
        values = _mm256_srli_epi32(values, 11);
        __m128i low = _mm256_castsi256_si128(values);
        __m128i high = _mm256_extracti128_si256(values, 1);
        __m128i packed16 = _mm_packs_epi32(low, high);
        __m128i packed8 = _mm_packus_epi16(packed16, zero128);
        _mm_storel_epi64((__m128i *)(void *)(output + column), packed8);
    }
}

static MAKHOS_AVX2_TARGET int32_t dot_u8_s8_avx2(const int8_t *activations, const int8_t *weights,
                                                 size_t count) {
    const __m256i ones = _mm256_set1_epi16(1);
    __m256i sums = _mm256_setzero_si256();
    for (size_t column = 0U; column < count; column += 32U) {
        __m256i input = _mm256_loadu_si256((const __m256i *)(const void *)(activations + column));
        __m256i weight = _mm256_loadu_si256((const __m256i *)(const void *)(weights + column));
        __m256i pair_sums = _mm256_maddubs_epi16(input, weight);
        __m256i group_sums = _mm256_madd_epi16(pair_sums, ones);
        sums = _mm256_add_epi32(sums, group_sums);
    }
    __m128i total = _mm_add_epi32(_mm256_castsi256_si128(sums), _mm256_extracti128_si256(sums, 1));
    total = _mm_hadd_epi32(total, total);
    total = _mm_hadd_epi32(total, total);
    return _mm_cvtsi128_si32(total);
}

#if MAKHOS_NNUE_U2
static MAKHOS_AVX2_TARGET void activate_accumulator_u2_avx2(const int16_t input[FEATURE_WIDTH],
                                                            int8_t output[PAIR_WIDTH]) {
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
    const __m256i max_u = _mm256_set1_epi16(127);
    for (size_t column = 0U; column < PAIR_WIDTH; column += 32U) {
        __m256i a0 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column));
        __m256i b0 =
            _mm256_loadu_si256((const __m256i *)(const void *)(input + PAIR_WIDTH + column));
        __m256i a1 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column + 16U));
        __m256i b1 =
            _mm256_loadu_si256((const __m256i *)(const void *)(input + PAIR_WIDTH + column + 16U));
        a0 = _mm256_min_epi16(_mm256_max_epi16(a0, zero), max_v);
        b0 = _mm256_min_epi16(_mm256_max_epi16(b0, zero), max_v);
        a1 = _mm256_min_epi16(_mm256_max_epi16(a1, zero), max_v);
        b1 = _mm256_min_epi16(_mm256_max_epi16(b1, zero), max_v);
        __m256i p0 = _mm256_min_epi16(nnue_pairwise_avx2_legacy(a0, b0), max_u);
        __m256i p1 = _mm256_min_epi16(nnue_pairwise_avx2_legacy(a1, b1), max_u);
        __m256i packed = _mm256_permute4x64_epi64(_mm256_packus_epi16(p0, p1), 0xD8);
        _mm256_storeu_si256((__m256i *)(void *)(output + column), packed);
    }
}

static MAKHOS_AVX2_TARGET int
evaluate_accumulator_sums_avx2(const MakhosNnueScalar *model, const int16_t first[FEATURE_WIDTH],
                               const int16_t second[FEATURE_WIDTH], size_t bucket,
                               int32_t psqt_first, int32_t psqt_second, int32_t *output_sum) {
    int8_t features[HIDDEN_INPUT_WIDTH];
    activate_accumulator_u2_avx2(first, features);
    activate_accumulator_u2_avx2(second, features + PAIR_WIDTH);
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        int32_t sum =
            model->hidden_bias[bucket][row] +
            dot_u8_s8_avx2(features, model->hidden_weights[bucket][row], HIDDEN_INPUT_WIDTH);
        hidden[row] = u2_crelu_l1(sum);
    }
#if MAKHOS_NNUE_V5
    int8_t h1_dual[HIDDEN1_DUAL_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        h1_dual[row] = hidden[row];
        h1_dual[HIDDEN_WIDTH + row] = u4_screlu_from_crelu(hidden[row]);
    }
    int8_t h2[HIDDEN2_WIDTH];
    for (size_t row = 0U; row < HIDDEN2_WIDTH; ++row) {
        int32_t sum = model->l2_bias[bucket][row] +
                      dot_u8_s8_avx2(h1_dual, model->l2_weights[bucket][row], HIDDEN1_DUAL_WIDTH);
        h2[row] = u2_crelu_l1(sum);
    }
    int32_t l2 =
        model->output_bias[bucket] +
        dot_u8_s8_avx2(h1_dual, model->output_weights[bucket] + HIDDEN2_WIDTH, HIDDEN1_DUAL_WIDTH);
    for (size_t row = 0U; row < HIDDEN2_WIDTH; ++row) {
        l2 += (int32_t)model->output_weights[bucket][row] * (int32_t)h2[row];
    }
#else
    int32_t l2 = model->output_bias[bucket] +
                 dot_u8_s8_avx2(hidden, model->output_weights[bucket], HIDDEN_WIDTH);
#if MAKHOS_NNUE_V4
    {
        int8_t screlu_h[HIDDEN_WIDTH];
        for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
            screlu_h[row] = u4_screlu_from_crelu(hidden[row]);
        }
        l2 += dot_u8_s8_avx2(screlu_h, model->output_weights[bucket] + HIDDEN_WIDTH, HIDDEN_WIDTH);
    }
#endif
#endif
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    *output_sum = l2 + psqt_term;
    return 1;
}
#else
static MAKHOS_AVX2_TARGET int evaluate_accumulator_sums_avx2(const MakhosNnueScalar *model,
                                                             const int16_t first[FEATURE_WIDTH],
                                                             const int16_t second[FEATURE_WIDTH],
                                                             int32_t *output_sum) {
    int8_t features[FEATURE_WIDTH * 2U];
    activate_accumulator_avx2(first, features);
    activate_accumulator_avx2(second, features + FEATURE_WIDTH);
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        int32_t sum = model->hidden_bias[row] +
                      dot_u8_s8_avx2(features, model->hidden_weights[row], FEATURE_WIDTH * 2U);
        hidden[row] = clipped_activation(sum, ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE);
    }
    *output_sum = model->output_bias + dot_u8_s8_avx2(hidden, model->output_weights, HIDDEN_WIDTH);
    return 1;
}
#endif

#if MAKHOS_NNUE_FAST_AVX2
#if MAKHOS_NNUE_U2
_Static_assert(FEATURE_WIDTH % 64 == 0,
               "MAKHOS_NNUE_U2 FAST_AVX2 requires FEATURE_WIDTH % 64 == 0");
_Static_assert(HIDDEN_WIDTH == 32 || HIDDEN_WIDTH == 64,
               "MAKHOS_NNUE_U2 FAST_AVX2 requires HIDDEN_WIDTH == 32 or 64");
_Static_assert(FEATURE_SCALE == 512 && ACTIVATION_SCALE == 128 && HIDDEN_WEIGHT_SCALE == 128 &&
                   OUTPUT_WEIGHT_SCALE == 128,
               "MAKHOS_NNUE_U2 FAST_AVX2 exact bit identities require u2 scales");

#if MAKHOS_NNUE_SPARSE_L1
static MAKHOS_AVX2_TARGET uint64_t
activate_accumulator_u2_avx2_sparse(const int16_t input[FEATURE_WIDTH], int8_t output[PAIR_WIDTH]) {
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
    const __m256i max_u = _mm256_set1_epi16(127);
    uint64_t nz_mask = 0U;
    for (size_t column = 0U; column < PAIR_WIDTH; column += 32U) {
        __m256i a0 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column));
        __m256i b0 =
            _mm256_loadu_si256((const __m256i *)(const void *)(input + PAIR_WIDTH + column));
        __m256i a1 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column + 16U));
        __m256i b1 =
            _mm256_loadu_si256((const __m256i *)(const void *)(input + PAIR_WIDTH + column + 16U));
        a0 = _mm256_min_epi16(_mm256_max_epi16(a0, zero), max_v);
        b0 = _mm256_min_epi16(_mm256_max_epi16(b0, zero), max_v);
        a1 = _mm256_min_epi16(_mm256_max_epi16(a1, zero), max_v);
        b1 = _mm256_min_epi16(_mm256_max_epi16(b1, zero), max_v);
        __m256i p0 = _mm256_min_epi16(nnue_pairwise_avx2_legacy(a0, b0), max_u);
        __m256i p1 = _mm256_min_epi16(nnue_pairwise_avx2_legacy(a1, b1), max_u);
        __m256i packed = _mm256_permute4x64_epi64(_mm256_packus_epi16(p0, p1), 0xD8);
        _mm256_storeu_si256((__m256i *)(void *)(output + column), packed);
        uint32_t eq =
            (uint32_t)_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpeq_epi32(packed, zero)));
        nz_mask |= (uint64_t)((~eq) & 0xFFU) << (column >> 2U);
    }
    return nz_mask;
}

static MAKHOS_AVX2_TARGET int32_t evaluate_accumulator_sums_sparse_avx2(
    const MakhosNnueIncrementalModel *inc_model, const int16_t first[FEATURE_WIDTH],
    const int16_t second[FEATURE_WIDTH], size_t bucket, int32_t psqt_first, int32_t psqt_second) {
    _Static_assert(PAIR_CHUNKS <= 64,
                   "sparse L1 expects <= 64 4-byte chunks per perspective (FEATURE_WIDTH <= 512)");
    union {
        int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    uint64_t lo_nz = activate_accumulator_u2_avx2_sparse(first, features.i8);
    uint64_t hi_nz = activate_accumulator_u2_avx2_sparse(second, features.i8 + PAIR_WIDTH);

    const MakhosNnueScalar *model = &inc_model->scalar;
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    const __m256i ones = _mm256_set1_epi16(1);
    const __m256i zero256 = _mm256_setzero_si256();
    const __m256i max_l1 = _mm256_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m256i rnd64 = _mm256_set1_epi32(64);
    __m256i out_sum = _mm256_setzero_si256();

    for (size_t row_base = 0U; row_base < HIDDEN_WIDTH; row_base += 32U) {
        const int32_t *bias = model->hidden_bias[bucket] + row_base;
        __m256i acc0 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 0U));
        __m256i acc1 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 8U));
        __m256i acc2 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 16U));
        __m256i acc3 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 24U));
        uint64_t mask = lo_nz;
        for (size_t half = 0U; half < 2U; ++half) {
            const uint32_t chunk_off = half == 0U ? 0U : (uint32_t)PAIR_CHUNKS;
            while (mask != 0U) {
                uint32_t k = chunk_off + makhos_nnue_ctz64(mask);
                mask &= mask - UINT64_C(1);
                __m256i x = _mm256_set1_epi32(features.i32[k]);
                const int8_t *w = &hw_t[k][row_base][0];
                acc0 = _mm256_add_epi32(
                    acc0, _mm256_madd_epi16(
                              _mm256_maddubs_epi16(
                                  x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 0U))),
                              ones));
                acc1 = _mm256_add_epi32(
                    acc1, _mm256_madd_epi16(
                              _mm256_maddubs_epi16(
                                  x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 32U))),
                              ones));
                acc2 = _mm256_add_epi32(
                    acc2, _mm256_madd_epi16(
                              _mm256_maddubs_epi16(
                                  x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 64U))),
                              ones));
                acc3 = _mm256_add_epi32(
                    acc3, _mm256_madd_epi16(
                              _mm256_maddubs_epi16(
                                  x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 96U))),
                              ones));
            }
            mask = hi_nz;
        }
        acc0 = _mm256_srli_epi32(
            _mm256_add_epi32(_mm256_min_epi32(_mm256_max_epi32(acc0, zero256), max_l1), rnd64), 7);
        acc1 = _mm256_srli_epi32(
            _mm256_add_epi32(_mm256_min_epi32(_mm256_max_epi32(acc1, zero256), max_l1), rnd64), 7);
        acc2 = _mm256_srli_epi32(
            _mm256_add_epi32(_mm256_min_epi32(_mm256_max_epi32(acc2, zero256), max_l1), rnd64), 7);
        acc3 = _mm256_srli_epi32(
            _mm256_add_epi32(_mm256_min_epi32(_mm256_max_epi32(acc3, zero256), max_l1), rnd64), 7);
        __m256i p01 = _mm256_permute4x64_epi64(_mm256_packs_epi32(acc0, acc1), 0xD8);
        __m256i p23 = _mm256_permute4x64_epi64(_mm256_packs_epi32(acc2, acc3), 0xD8);
        __m256i hidden_vec = _mm256_permute4x64_epi64(_mm256_packus_epi16(p01, p23), 0xD8);
#if MAKHOS_NNUE_V5
        const __m256i rnd64_16 = _mm256_set1_epi16(64);
        __m256i s01 =
            _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p01, p01), rnd64_16), 7);
        __m256i s23 =
            _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p23, p23), rnd64_16), 7);
        __m256i screlu_vec = _mm256_permute4x64_epi64(_mm256_packus_epi16(s01, s23), 0xD8);
        const __m128i zero128 = _mm_setzero_si128();
        const __m128i max_l2 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
        const __m128i rnd64_128 = _mm_set1_epi32(64);
        __m128i h2_q[HIDDEN2_WIDTH / 4U];
        for (size_t g = 0U; g < HIDDEN2_WIDTH / 4U; ++g) {
            const size_t r = g * 4U;
            __m256i a0 = _mm256_madd_epi16(
                _mm256_maddubs_epi16(
                    hidden_vec,
                    _mm256_loadu_si256(
                        (const __m256i *)(const void *)(model->l2_weights[bucket][r + 0U] + 0U))),
                ones);
            a0 = _mm256_add_epi32(
                a0, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            screlu_vec,
                            _mm256_loadu_si256(
                                (const __m256i *)(const void *)(model->l2_weights[bucket][r + 0U] +
                                                                32U))),
                        ones));
            __m256i a1 = _mm256_madd_epi16(
                _mm256_maddubs_epi16(
                    hidden_vec,
                    _mm256_loadu_si256(
                        (const __m256i *)(const void *)(model->l2_weights[bucket][r + 1U] + 0U))),
                ones);
            a1 = _mm256_add_epi32(
                a1, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            screlu_vec,
                            _mm256_loadu_si256(
                                (const __m256i *)(const void *)(model->l2_weights[bucket][r + 1U] +
                                                                32U))),
                        ones));
            __m256i a2 = _mm256_madd_epi16(
                _mm256_maddubs_epi16(
                    hidden_vec,
                    _mm256_loadu_si256(
                        (const __m256i *)(const void *)(model->l2_weights[bucket][r + 2U] + 0U))),
                ones);
            a2 = _mm256_add_epi32(
                a2, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            screlu_vec,
                            _mm256_loadu_si256(
                                (const __m256i *)(const void *)(model->l2_weights[bucket][r + 2U] +
                                                                32U))),
                        ones));
            __m256i a3 = _mm256_madd_epi16(
                _mm256_maddubs_epi16(
                    hidden_vec,
                    _mm256_loadu_si256(
                        (const __m256i *)(const void *)(model->l2_weights[bucket][r + 3U] + 0U))),
                ones);
            a3 = _mm256_add_epi32(
                a3, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            screlu_vec,
                            _mm256_loadu_si256(
                                (const __m256i *)(const void *)(model->l2_weights[bucket][r + 3U] +
                                                                32U))),
                        ones));
            __m256i s0123 = _mm256_hadd_epi32(_mm256_hadd_epi32(a0, a1), _mm256_hadd_epi32(a2, a3));
            __m128i sum4 =
                _mm_add_epi32(_mm256_castsi256_si128(s0123), _mm256_extracti128_si256(s0123, 1));
            sum4 = _mm_add_epi32(
                sum4, _mm_loadu_si128((const __m128i *)(const void *)(model->l2_bias[bucket] + r)));
            sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l2);
            h2_q[g] = _mm_srli_epi32(_mm_add_epi32(sum4, rnd64_128), 7);
        }
        __m128i h2_vec =
            _mm_packus_epi16(_mm_packs_epi32(h2_q[0], h2_q[1]), _mm_packs_epi32(h2_q[2], h2_q[3]));
        const int8_t *ow = model->output_weights[bucket];
        out_sum = _mm256_add_epi32(
            out_sum,
            _mm256_madd_epi16(
                _mm256_maddubs_epi16(
                    _mm256_set_m128i(zero128, h2_vec),
                    _mm256_set_m128i(zero128,
                                     _mm_loadu_si128((const __m128i *)(const void *)(ow + 0U)))),
                ones));
        out_sum = _mm256_add_epi32(
            out_sum, _mm256_madd_epi16(
                         _mm256_maddubs_epi16(
                             hidden_vec, _mm256_loadu_si256(
                                             (const __m256i *)(const void *)(ow + HIDDEN2_WIDTH))),
                         ones));
        out_sum = _mm256_add_epi32(
            out_sum, _mm256_madd_epi16(
                         _mm256_maddubs_epi16(
                             screlu_vec,
                             _mm256_loadu_si256((const __m256i *)(const void *)(ow + HIDDEN2_WIDTH +
                                                                                HIDDEN_WIDTH))),
                         ones));
#else
        __m256i out_w = _mm256_loadu_si256(
            (const __m256i *)(const void *)(model->output_weights[bucket] + row_base));
        out_sum = _mm256_add_epi32(
            out_sum, _mm256_madd_epi16(_mm256_maddubs_epi16(hidden_vec, out_w), ones));
#endif
    }

    __m128i total =
        _mm_add_epi32(_mm256_castsi256_si128(out_sum), _mm256_extracti128_si256(out_sum, 1));
    total = _mm_hadd_epi32(total, total);
    total = _mm_hadd_epi32(total, total);
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return model->output_bias[bucket] + _mm_cvtsi128_si32(total) + psqt_term;
}
#endif

static MAKHOS_AVX2_TARGET int32_t evaluate_accumulator_sums_fast_avx2(
    const MakhosNnueScalar *model, const int16_t first[FEATURE_WIDTH],
    const int16_t second[FEATURE_WIDTH], size_t bucket, int32_t psqt_first, int32_t psqt_second) {
#if MAKHOS_NNUE_V5
    int32_t output_sum_v5 = 0;
    (void)evaluate_accumulator_sums_avx2(model, first, second, bucket, psqt_first, psqt_second,
                                         &output_sum_v5);
    return output_sum_v5;
#else
    int8_t features[HIDDEN_INPUT_WIDTH];
    activate_accumulator_u2_avx2(first, features);
    activate_accumulator_u2_avx2(second, features + PAIR_WIDTH);

    const __m256i ones = _mm256_set1_epi16(1);
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l1 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m128i rnd64 = _mm_set1_epi32(64);

    __m128i h_quads[HIDDEN_WIDTH / 4U];
    for (size_t g = 0U; g < HIDDEN_WIDTH / 4U; ++g) {
        const size_t r = g * 4U;
        const int8_t *w0 = model->hidden_weights[bucket][r + 0U];
        const int8_t *w1 = model->hidden_weights[bucket][r + 1U];
        const int8_t *w2 = model->hidden_weights[bucket][r + 2U];
        const int8_t *w3 = model->hidden_weights[bucket][r + 3U];
        __m256i a0 = _mm256_setzero_si256();
        __m256i a1 = _mm256_setzero_si256();
        __m256i a2 = _mm256_setzero_si256();
        __m256i a3 = _mm256_setzero_si256();
        for (size_t col = 0U; col < HIDDEN_INPUT_WIDTH; col += 32U) {
            __m256i x = _mm256_loadu_si256((const __m256i *)(const void *)(features + col));
            a0 = _mm256_add_epi32(
                a0, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            x, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + col))),
                        ones));
            a1 = _mm256_add_epi32(
                a1, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            x, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + col))),
                        ones));
            a2 = _mm256_add_epi32(
                a2, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            x, _mm256_loadu_si256((const __m256i *)(const void *)(w2 + col))),
                        ones));
            a3 = _mm256_add_epi32(
                a3, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            x, _mm256_loadu_si256((const __m256i *)(const void *)(w3 + col))),
                        ones));
        }
        __m256i s01 = _mm256_hadd_epi32(a0, a1);
        __m256i s23 = _mm256_hadd_epi32(a2, a3);
        __m256i s0123 = _mm256_hadd_epi32(s01, s23);
        __m128i sum4 =
            _mm_add_epi32(_mm256_castsi256_si128(s0123), _mm256_extracti128_si256(s0123, 1));
        sum4 = _mm_add_epi32(
            sum4, _mm_loadu_si128((const __m128i *)(const void *)(model->hidden_bias[bucket] + r)));
        sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l1);
        h_quads[g] = _mm_srli_epi32(_mm_add_epi32(sum4, rnd64), 7);
    }

    __m256i out_sum = _mm256_setzero_si256();
    for (size_t b32 = 0U; b32 < HIDDEN_WIDTH / 32U; ++b32) {
        const size_t q = b32 * 8U;
        __m128i lo16 = _mm_packus_epi16(_mm_packs_epi32(h_quads[q + 0U], h_quads[q + 1U]),
                                        _mm_packs_epi32(h_quads[q + 2U], h_quads[q + 3U]));
        __m128i hi16 = _mm_packus_epi16(_mm_packs_epi32(h_quads[q + 4U], h_quads[q + 5U]),
                                        _mm_packs_epi32(h_quads[q + 6U], h_quads[q + 7U]));
        __m256i hidden_vec = _mm256_set_m128i(hi16, lo16);
        __m256i out_w = _mm256_loadu_si256(
            (const __m256i *)(const void *)(model->output_weights[bucket] + b32 * 32U));
        out_sum = _mm256_add_epi32(
            out_sum, _mm256_madd_epi16(_mm256_maddubs_epi16(hidden_vec, out_w), ones));
    }
    __m128i total =
        _mm_add_epi32(_mm256_castsi256_si128(out_sum), _mm256_extracti128_si256(out_sum, 1));
    total = _mm_hadd_epi32(total, total);
    total = _mm_hadd_epi32(total, total);
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return model->output_bias[bucket] + _mm_cvtsi128_si32(total) + psqt_term;
#endif
}
#else
_Static_assert(FEATURE_WIDTH % 32 == 0, "MAKHOS_NNUE_FAST_AVX2 requires FEATURE_WIDTH % 32 == 0");
_Static_assert(HIDDEN_WIDTH == 32, "MAKHOS_NNUE_FAST_AVX2 requires HIDDEN_WIDTH == 32");
_Static_assert(FEATURE_SCALE == 2048 && ACTIVATION_SCALE == 127 && HIDDEN_WEIGHT_SCALE == 256,
               "MAKHOS_NNUE_FAST_AVX2 exact bit identities require v1 scales");

static MAKHOS_AVX2_TARGET void activate_accumulator_fast_avx2(const int16_t input[FEATURE_WIDTH],
                                                              int8_t output[FEATURE_WIDTH]) {
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
    const __m256i mult = _mm256_set1_epi16(ACTIVATION_SCALE);
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 32U) {
        __m256i v0 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column));
        __m256i v1 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column + 16U));
        v0 = _mm256_min_epi16(_mm256_max_epi16(v0, zero), max_v);
        v1 = _mm256_min_epi16(_mm256_max_epi16(v1, zero), max_v);
        v0 = _mm256_mulhrs_epi16(_mm256_slli_epi16(v0, 4), mult);
        v1 = _mm256_mulhrs_epi16(_mm256_slli_epi16(v1, 4), mult);
        __m256i packed = _mm256_permute4x64_epi64(_mm256_packus_epi16(v0, v1), 0xD8);
        _mm256_storeu_si256((__m256i *)(void *)(output + column), packed);
    }
}

static MAKHOS_AVX2_TARGET int32_t evaluate_accumulator_sums_fast_avx2(
    const MakhosNnueScalar *model, const int16_t first[FEATURE_WIDTH],
    const int16_t second[FEATURE_WIDTH]) {
    int8_t features[FEATURE_WIDTH * 2U];
    activate_accumulator_fast_avx2(first, features);
    activate_accumulator_fast_avx2(second, features + FEATURE_WIDTH);

    const __m256i ones = _mm256_set1_epi16(1);
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l1 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE);
    const __m128i round_l1 = _mm_set1_epi32(HIDDEN_WEIGHT_SCALE / 2);

    __m128i h_quads[8];
    for (size_t g = 0U; g < 8U; ++g) {
        const size_t r = g * 4U;
        const int8_t *w0 = model->hidden_weights[r + 0U];
        const int8_t *w1 = model->hidden_weights[r + 1U];
        const int8_t *w2 = model->hidden_weights[r + 2U];
        const int8_t *w3 = model->hidden_weights[r + 3U];
        __m256i a0 = _mm256_setzero_si256();
        __m256i a1 = _mm256_setzero_si256();
        __m256i a2 = _mm256_setzero_si256();
        __m256i a3 = _mm256_setzero_si256();
        for (size_t col = 0U; col < FEATURE_WIDTH * 2U; col += 32U) {
            __m256i x = _mm256_loadu_si256((const __m256i *)(const void *)(features + col));
            a0 = _mm256_add_epi32(
                a0, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            x, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + col))),
                        ones));
            a1 = _mm256_add_epi32(
                a1, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            x, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + col))),
                        ones));
            a2 = _mm256_add_epi32(
                a2, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            x, _mm256_loadu_si256((const __m256i *)(const void *)(w2 + col))),
                        ones));
            a3 = _mm256_add_epi32(
                a3, _mm256_madd_epi16(
                        _mm256_maddubs_epi16(
                            x, _mm256_loadu_si256((const __m256i *)(const void *)(w3 + col))),
                        ones));
        }
        __m256i s01 = _mm256_hadd_epi32(a0, a1);
        __m256i s23 = _mm256_hadd_epi32(a2, a3);
        __m256i s0123 = _mm256_hadd_epi32(s01, s23);
        __m128i sum4 =
            _mm_add_epi32(_mm256_castsi256_si128(s0123), _mm256_extracti128_si256(s0123, 1));
        sum4 = _mm_add_epi32(
            sum4, _mm_loadu_si128((const __m128i *)(const void *)(model->hidden_bias + r)));
        sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l1);
        h_quads[g] = _mm_srli_epi32(_mm_add_epi32(sum4, round_l1), 8);
    }

    __m128i lo16 = _mm_packus_epi16(_mm_packs_epi32(h_quads[0], h_quads[1]),
                                    _mm_packs_epi32(h_quads[2], h_quads[3]));
    __m128i hi16 = _mm_packus_epi16(_mm_packs_epi32(h_quads[4], h_quads[5]),
                                    _mm_packs_epi32(h_quads[6], h_quads[7]));
    __m256i hidden_vec = _mm256_set_m128i(hi16, lo16);
    __m256i out_w = _mm256_loadu_si256((const __m256i *)(const void *)model->output_weights);
    __m256i out_sum = _mm256_madd_epi16(_mm256_maddubs_epi16(hidden_vec, out_w), ones);
    __m128i total =
        _mm_add_epi32(_mm256_castsi256_si128(out_sum), _mm256_extracti128_si256(out_sum, 1));
    total = _mm_hadd_epi32(total, total);
    total = _mm_hadd_epi32(total, total);
    return model->output_bias + _mm_cvtsi128_si32(total);
}
#endif
#endif
#endif /* !MAKHOS_NNUE_EXTENDED_ISA */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SCALAR
static int evaluate_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                          const int16_t first[FEATURE_WIDTH],
                                          const int16_t second[FEATURE_WIDTH],
#if MAKHOS_NNUE_U2
                                          size_t bucket, int32_t psqt_first, int32_t psqt_second,
#endif
                                          int32_t *output_sum) {
    return evaluate_accumulator_sums(model, first, second,
#if MAKHOS_NNUE_U2
                                     bucket, psqt_first, psqt_second,
#endif
                                     output_sum);
}

#if MAKHOS_NNUE_FAST_AVX2
#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_SPARSE_L1
#if MAKHOS_SPEEDPACK_V4_NNUE
static int32_t evaluate_accumulator_sums_sparse_avx2(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT first, const int16_t *MAKHOS_NNUE_RESTRICT second,
    size_t bucket, int32_t psqt_first, int32_t psqt_second) {
    _Static_assert(PAIR_CHUNKS <= 64,
                   "sparse L1 expects <= 64 4-byte chunks per perspective (FEATURE_WIDTH <= 512)");
    union {
        int8_t i8[HIDDEN_INPUT_WIDTH];
        uint32_t u32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    uint64_t lo_nz = 0U;
    uint64_t hi_nz = 0U;
    for (size_t k = 0U; k < PAIR_CHUNKS; ++k) {
        const size_t c = k * 4U;
        features.i8[c + 0U] = u2_pairwise_act(first[c + 0U], first[PAIR_WIDTH + c + 0U]);
        features.i8[c + 1U] = u2_pairwise_act(first[c + 1U], first[PAIR_WIDTH + c + 1U]);
        features.i8[c + 2U] = u2_pairwise_act(first[c + 2U], first[PAIR_WIDTH + c + 2U]);
        features.i8[c + 3U] = u2_pairwise_act(first[c + 3U], first[PAIR_WIDTH + c + 3U]);
        if (features.u32[k] != 0U) lo_nz |= UINT64_C(1) << k;
    }
    for (size_t k = 0U; k < PAIR_CHUNKS; ++k) {
        const size_t c = k * 4U;
        const size_t dst = PAIR_WIDTH + c;
        features.i8[dst + 0U] = u2_pairwise_act(second[c + 0U], second[PAIR_WIDTH + c + 0U]);
        features.i8[dst + 1U] = u2_pairwise_act(second[c + 1U], second[PAIR_WIDTH + c + 1U]);
        features.i8[dst + 2U] = u2_pairwise_act(second[c + 2U], second[PAIR_WIDTH + c + 2U]);
        features.i8[dst + 3U] = u2_pairwise_act(second[c + 3U], second[PAIR_WIDTH + c + 3U]);
        if (features.u32[PAIR_CHUNKS + k] != 0U) hi_nz |= UINT64_C(1) << k;
    }
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    int32_t acc[HIDDEN_WIDTH];
    memcpy(acc, inc_model->hidden_bias[bucket], sizeof(acc));
    uint64_t mask = lo_nz;
    for (size_t half = 0U; half < 2U; ++half) {
        const uint32_t chunk_off = half == 0U ? 0U : (uint32_t)PAIR_CHUNKS;
        while (mask != 0U) {
            uint32_t k = chunk_off + makhos_nnue_ctz64(mask);
            mask &= mask - UINT64_C(1);
            const int32_t x0 = features.i8[k * 4U + 0U];
            const int32_t x1 = features.i8[k * 4U + 1U];
            const int32_t x2 = features.i8[k * 4U + 2U];
            const int32_t x3 = features.i8[k * 4U + 3U];
            const int8_t (*w)[4U] = hw_t[k];
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
                acc[r] += x0 * (int32_t)w[r][0] + x1 * (int32_t)w[r][1] + x2 * (int32_t)w[r][2] +
                          x3 * (int32_t)w[r][3];
            }
        }
        mask = hi_nz;
    }
    int8_t h1_dual[HIDDEN1_DUAL_WIDTH];
    for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
        int8_t c = u2_crelu_l1(acc[r]);
        h1_dual[r] = c;
        h1_dual[HIDDEN_WIDTH + r] = u4_screlu_from_crelu(c);
    }
    int32_t l2_acc[HIDDEN2_WIDTH];
    memcpy(l2_acc, inc_model->l2_bias[bucket], sizeof(l2_acc));
    const int8_t (*l2_t)[HIDDEN2_WIDTH][4U] = inc_model->l2_weights_t[bucket];
    for (size_t c = 0U; c < HIDDEN_WIDTH / 4U; ++c) {
        const int32_t x0 = h1_dual[c * 4U + 0U];
        const int32_t x1 = h1_dual[c * 4U + 1U];
        const int32_t x2 = h1_dual[c * 4U + 2U];
        const int32_t x3 = h1_dual[c * 4U + 3U];
        if ((x0 | x1 | x2 | x3) == 0) continue;
        const int32_t s0 = h1_dual[HIDDEN_WIDTH + c * 4U + 0U];
        const int32_t s1 = h1_dual[HIDDEN_WIDTH + c * 4U + 1U];
        const int32_t s2 = h1_dual[HIDDEN_WIDTH + c * 4U + 2U];
        const int32_t s3 = h1_dual[HIDDEN_WIDTH + c * 4U + 3U];
        const int8_t (*wc)[4U] = l2_t[c];
        const int8_t (*ws)[4U] = l2_t[HIDDEN_WIDTH / 4U + c];
        for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
            l2_acc[r2] += x0 * (int32_t)wc[r2][0] + x1 * (int32_t)wc[r2][1] +
                          x2 * (int32_t)wc[r2][2] + x3 * (int32_t)wc[r2][3] +
                          s0 * (int32_t)ws[r2][0] + s1 * (int32_t)ws[r2][1] +
                          s2 * (int32_t)ws[r2][2] + s3 * (int32_t)ws[r2][3];
        }
    }
    const int8_t *ow = inc_model->output_weights_perm[bucket];
    int32_t out = inc_model->output_bias[bucket];
    for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
        out += (int32_t)ow[r2] * (int32_t)u2_crelu_l1(l2_acc[r2]);
    }
    for (size_t c = 0U; c < HIDDEN1_DUAL_WIDTH; ++c) {
        out += (int32_t)ow[HIDDEN2_WIDTH + c] * (int32_t)h1_dual[c];
    }
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return out + psqt_term;
}

#define MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL 1
static inline void v4_apply_leaf_delta_scalar(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent, const uint16_t *MAKHOS_NNUE_RESTRICT rem,
    uint32_t rc_base, uint32_t rc, const uint16_t *MAKHOS_NNUE_RESTRICT add, uint32_t ac_base,
    uint32_t ac, size_t bucket, int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int16_t buf[FEATURE_WIDTH]) {
    memcpy(buf, parent, sizeof(int16_t) * FEATURE_WIDTH);
    int32_t psqt_val = *psqt_io;
    for (uint32_t i = 0U; i < rc_base; ++i) {
        const uint16_t f = rem[i];
        const int16_t *w = inc_model->base_weights[f];
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            buf[c] = (int16_t)((uint16_t)buf[c] - (uint16_t)w[c]);
        }
        psqt_val -= inc_model->psqt_weights[f][bucket];
    }
    for (uint32_t i = 0U; i < ac_base; ++i) {
        const uint16_t f = add[i];
        const int16_t *w = inc_model->base_weights[f];
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            buf[c] = (int16_t)((uint16_t)buf[c] + (uint16_t)w[c]);
        }
        psqt_val += inc_model->psqt_weights[f][bucket];
    }
    for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
        int32_t pd = 0;
        for (uint32_t i = rc_base; i < rc; ++i) {
            pd -= (int32_t)inc_model->pair_weights[rem[i] - PSQT_DIMS][c];
        }
        for (uint32_t i = ac_base; i < ac; ++i) {
            pd += (int32_t)inc_model->pair_weights[add[i] - PSQT_DIMS][c];
        }
        buf[c] = (int16_t)((uint16_t)buf[c] + (uint16_t)((uint32_t)pd << 2U));
    }
    *psqt_io = psqt_val;
}

static int32_t evaluate_leaf_delta_fast_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_base_first, uint32_t rc_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_base_first, uint32_t ac_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_base_second, uint32_t rc_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_base_second, uint32_t ac_second,
    size_t bucket, int32_t parent_psqt_first, int32_t parent_psqt_second) {
    int16_t buf_first[FEATURE_WIDTH];
    int16_t buf_second[FEATURE_WIDTH];
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    v4_apply_leaf_delta_scalar(inc_model, parent_first, rem_first, rc_base_first, rc_first,
                               add_first, ac_base_first, ac_first, bucket, &psqt_first, buf_first);
    v4_apply_leaf_delta_scalar(inc_model, parent_second, rem_second, rc_base_second, rc_second,
                               add_second, ac_base_second, ac_second, bucket, &psqt_second,
                               buf_second);
    return evaluate_accumulator_sums_sparse_avx2(inc_model, buf_first, buf_second, bucket,
                                                 psqt_first, psqt_second);
}

static int32_t
evaluate_leaf_delta_fast_avx2(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second,
                              size_t bucket, int32_t parent_psqt_first,
                              int32_t parent_psqt_second) {
    return evaluate_leaf_delta_fast_v4(inc_model, parent_first, parent_second, rem_first,
                                       v4_scan_base_end(rem_first, rc_first), rc_first, add_first,
                                       v4_scan_base_end(add_first, ac_first), ac_first, rem_second,
                                       v4_scan_base_end(rem_second, rc_second), rc_second,
                                       add_second, v4_scan_base_end(add_second, ac_second),
                                       ac_second, bucket, parent_psqt_first, parent_psqt_second);
}
#else
static int32_t evaluate_accumulator_sums_sparse_avx2(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT first, const int16_t *MAKHOS_NNUE_RESTRICT second,
    size_t bucket, int32_t psqt_first, int32_t psqt_second) {
    _Static_assert(PAIR_CHUNKS <= 64,
                   "sparse L1 expects <= 64 4-byte chunks per perspective (FEATURE_WIDTH <= 512)");
    union {
        int8_t i8[HIDDEN_INPUT_WIDTH];
        uint32_t u32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    uint64_t lo_nz = 0U;
    uint64_t hi_nz = 0U;
    for (size_t k = 0U; k < PAIR_CHUNKS; ++k) {
        const size_t c = k * 4U;
        features.i8[c + 0U] = u2_pairwise_act(first[c + 0U], first[PAIR_WIDTH + c + 0U]);
        features.i8[c + 1U] = u2_pairwise_act(first[c + 1U], first[PAIR_WIDTH + c + 1U]);
        features.i8[c + 2U] = u2_pairwise_act(first[c + 2U], first[PAIR_WIDTH + c + 2U]);
        features.i8[c + 3U] = u2_pairwise_act(first[c + 3U], first[PAIR_WIDTH + c + 3U]);
        if (features.u32[k] != 0U) lo_nz |= UINT64_C(1) << k;
    }
    for (size_t k = 0U; k < PAIR_CHUNKS; ++k) {
        const size_t c = k * 4U;
        const size_t dst = PAIR_WIDTH + c;
        features.i8[dst + 0U] = u2_pairwise_act(second[c + 0U], second[PAIR_WIDTH + c + 0U]);
        features.i8[dst + 1U] = u2_pairwise_act(second[c + 1U], second[PAIR_WIDTH + c + 1U]);
        features.i8[dst + 2U] = u2_pairwise_act(second[c + 2U], second[PAIR_WIDTH + c + 2U]);
        features.i8[dst + 3U] = u2_pairwise_act(second[c + 3U], second[PAIR_WIDTH + c + 3U]);
        if (features.u32[PAIR_CHUNKS + k] != 0U) hi_nz |= UINT64_C(1) << k;
    }

    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    int32_t acc[HIDDEN_WIDTH];
    for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
        acc[r] = model->hidden_bias[bucket][r];
    }
    uint64_t mask = lo_nz;
    for (size_t half = 0U; half < 2U; ++half) {
        const uint32_t chunk_off = half == 0U ? 0U : (uint32_t)PAIR_CHUNKS;
        while (mask != 0U) {
            uint32_t k = chunk_off + makhos_nnue_ctz64(mask);
            mask &= mask - UINT64_C(1);
            const int32_t x0 = features.i8[k * 4U + 0U];
            const int32_t x1 = features.i8[k * 4U + 1U];
            const int32_t x2 = features.i8[k * 4U + 2U];
            const int32_t x3 = features.i8[k * 4U + 3U];
            const int8_t (*w)[4U] = hw_t[k];
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
                acc[r] += x0 * (int32_t)w[r][0] + x1 * (int32_t)w[r][1] + x2 * (int32_t)w[r][2] +
                          x3 * (int32_t)w[r][3];
            }
        }
        mask = hi_nz;
    }
    int32_t out = model->output_bias[bucket];
#if MAKHOS_NNUE_V5
    int8_t h1_dual[HIDDEN1_DUAL_WIDTH];
    for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
        int8_t c = u2_crelu_l1(acc[r]);
        h1_dual[r] = c;
        h1_dual[HIDDEN_WIDTH + r] = u4_screlu_from_crelu(c);
    }
    for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
        int32_t l2_sum = model->l2_bias[bucket][r2];
        const int8_t *w2 = model->l2_weights[bucket][r2];
        for (size_t c = 0U; c < HIDDEN1_DUAL_WIDTH; ++c) {
            l2_sum += (int32_t)w2[c] * (int32_t)h1_dual[c];
        }
        out += (int32_t)model->output_weights[bucket][r2] * (int32_t)u2_crelu_l1(l2_sum);
    }
    for (size_t c = 0U; c < HIDDEN1_DUAL_WIDTH; ++c) {
        out += (int32_t)model->output_weights[bucket][HIDDEN2_WIDTH + c] * (int32_t)h1_dual[c];
    }
#else
    for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
        int8_t c = u2_crelu_l1(acc[r]);
        out += (int32_t)model->output_weights[bucket][r] * (int32_t)c;
#if MAKHOS_NNUE_V4
        out += (int32_t)model->output_weights[bucket][HIDDEN_WIDTH + r] *
               (int32_t)u4_screlu_from_crelu(c);
#endif
    }
#endif
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return out + psqt_term;
}

#if MAKHOS_SPEEDPACK_V3B
#define MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL 1
static int32_t
evaluate_leaf_delta_fast_avx2(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second,
                              size_t bucket, int32_t parent_psqt_first,
                              int32_t parent_psqt_second) {
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    int16_t buf_first[FEATURE_WIDTH];
    int16_t buf_second[FEATURE_WIDTH];
    memcpy(buf_first, parent_first, sizeof(buf_first));
    memcpy(buf_second, parent_second, sizeof(buf_second));
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    for (uint32_t i = 0U; i < rc_first; ++i) {
        const uint16_t idx = rem_first[i];
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c)
            buf_first[c] =
                (int16_t)((uint16_t)buf_first[c] - (uint16_t)nnue_ft_weight_i16(model, idx, c));
        if (idx < PSQT_DIMS) psqt_first -= model->psqt_weights[idx][bucket];
    }
    for (uint32_t i = 0U; i < ac_first; ++i) {
        const uint16_t idx = add_first[i];
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c)
            buf_first[c] =
                (int16_t)((uint16_t)buf_first[c] + (uint16_t)nnue_ft_weight_i16(model, idx, c));
        if (idx < PSQT_DIMS) psqt_first += model->psqt_weights[idx][bucket];
    }
    for (uint32_t i = 0U; i < rc_second; ++i) {
        const uint16_t idx = rem_second[i];
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c)
            buf_second[c] =
                (int16_t)((uint16_t)buf_second[c] - (uint16_t)nnue_ft_weight_i16(model, idx, c));
        if (idx < PSQT_DIMS) psqt_second -= model->psqt_weights[idx][bucket];
    }
    for (uint32_t i = 0U; i < ac_second; ++i) {
        const uint16_t idx = add_second[i];
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c)
            buf_second[c] =
                (int16_t)((uint16_t)buf_second[c] + (uint16_t)nnue_ft_weight_i16(model, idx, c));
        if (idx < PSQT_DIMS) psqt_second += model->psqt_weights[idx][bucket];
    }
    return evaluate_accumulator_sums_sparse_avx2(inc_model, buf_first, buf_second, bucket,
                                                 psqt_first, psqt_second);
}
#endif
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
#endif

static int32_t
evaluate_accumulator_sums_fast_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                    const int16_t *MAKHOS_NNUE_RESTRICT first,
                                    const int16_t *MAKHOS_NNUE_RESTRICT second, size_t bucket,
                                    int32_t psqt_first, int32_t psqt_second) {
    int32_t output_sum = 0;
    (void)evaluate_accumulator_sums(model, first, second, bucket, psqt_first, psqt_second,
                                    &output_sum);
    return output_sum;
}
#else
static int32_t
evaluate_accumulator_sums_fast_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                    const int16_t *MAKHOS_NNUE_RESTRICT first,
                                    const int16_t *MAKHOS_NNUE_RESTRICT second) {
    int32_t output_sum = 0;
    (void)evaluate_accumulator_sums(model, first, second, &output_sum);
    return output_sum;
}
#endif
#endif
#endif /* MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SCALAR */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_NEON
#include "simd/makhos_nnue_neon.inl"
#endif /* MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_NEON */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41
static inline __m128i nnue_load_ft8_sse41(const int16_t *p) {
    return _mm_loadu_si128((const __m128i *)(const void *)p);
}

#if MAKHOS_NNUE_V9
static inline __m128i nnue_load_pair8_sse41(const int8_t *p) {
    return _mm_slli_epi16(_mm_cvtepi8_epi16(_mm_loadl_epi64((const __m128i *)(const void *)p)), 2);
}
#endif

static inline __m128i nnue_pairwise_sse41(__m128i a, __m128i b) {
    return _mm_mulhrs_epi16(_mm_slli_epi16(a, 4), b);
}

static inline int32_t hsum_epi32_sse41(__m128i v) {
    __m128i hi = _mm_shuffle_epi32(v, 0x4E);
    v = _mm_add_epi32(v, hi);
    hi = _mm_shuffle_epi32(v, 0xB1);
    v = _mm_add_epi32(v, hi);
    return _mm_cvtsi128_si32(v);
}

static int32_t dot_u8_s8_sse41(const int8_t *MAKHOS_NNUE_RESTRICT activations,
                               const int8_t *MAKHOS_NNUE_RESTRICT weights, size_t count) {
    const __m128i ones = _mm_set1_epi16(1);
    __m128i sums = _mm_setzero_si128();
    for (size_t column = 0U; column < count; column += 16U) {
        __m128i input = _mm_loadu_si128((const __m128i *)(const void *)(activations + column));
        __m128i weight = _mm_loadu_si128((const __m128i *)(const void *)(weights + column));
        __m128i pair_sums = _mm_maddubs_epi16(input, weight);
        sums = _mm_add_epi32(sums, _mm_madd_epi16(pair_sums, ones));
    }
    return hsum_epi32_sse41(sums);
}

#if MAKHOS_NNUE_U2
static void activate_accumulator_u2_sse41(const int16_t *MAKHOS_NNUE_RESTRICT input,
                                          int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m128i zero = _mm_setzero_si128();
    const __m128i max_v = _mm_set1_epi16(FEATURE_SCALE - 1);
    for (size_t column = 0U; column < PAIR_WIDTH; column += 16U) {
        __m128i a0 = _mm_loadu_si128((const __m128i *)(const void *)(input + column));
        __m128i b0 = _mm_loadu_si128((const __m128i *)(const void *)(input + PAIR_WIDTH + column));
        __m128i a1 = _mm_loadu_si128((const __m128i *)(const void *)(input + column + 8U));
        __m128i b1 =
            _mm_loadu_si128((const __m128i *)(const void *)(input + PAIR_WIDTH + column + 8U));
        a0 = _mm_min_epi16(_mm_max_epi16(a0, zero), max_v);
        b0 = _mm_min_epi16(_mm_max_epi16(b0, zero), max_v);
        a1 = _mm_min_epi16(_mm_max_epi16(a1, zero), max_v);
        b1 = _mm_min_epi16(_mm_max_epi16(b1, zero), max_v);
        __m128i p0 = nnue_pairwise_sse41(a0, b0);
        __m128i p1 = nnue_pairwise_sse41(a1, b1);
        _mm_storeu_si128((__m128i *)(void *)(output + column), _mm_packs_epi16(p0, p1));
    }
}

static int evaluate_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                          const int16_t *MAKHOS_NNUE_RESTRICT first,
                                          const int16_t *MAKHOS_NNUE_RESTRICT second, size_t bucket,
                                          int32_t psqt_first, int32_t psqt_second,
                                          int32_t *output_sum) {
    int8_t features[HIDDEN_INPUT_WIDTH];
    activate_accumulator_u2_sse41(first, features);
    activate_accumulator_u2_sse41(second, features + PAIR_WIDTH);
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        int32_t sum =
            model->hidden_bias[bucket][row] +
            dot_u8_s8_sse41(features, model->hidden_weights[bucket][row], HIDDEN_INPUT_WIDTH);
        hidden[row] = u2_crelu_l1(sum);
    }
#if MAKHOS_NNUE_V5
    int8_t h1_dual[HIDDEN1_DUAL_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        h1_dual[row] = hidden[row];
        h1_dual[HIDDEN_WIDTH + row] = u4_screlu_from_crelu(hidden[row]);
    }
    int8_t h2[HIDDEN2_WIDTH];
    for (size_t row = 0U; row < HIDDEN2_WIDTH; ++row) {
        int32_t sum = model->l2_bias[bucket][row] +
                      dot_u8_s8_sse41(h1_dual, model->l2_weights[bucket][row], HIDDEN1_DUAL_WIDTH);
        h2[row] = u2_crelu_l1(sum);
    }
    int32_t l2 =
        model->output_bias[bucket] +
        dot_u8_s8_sse41(h2, model->output_weights[bucket], HIDDEN2_WIDTH) +
        dot_u8_s8_sse41(h1_dual, model->output_weights[bucket] + HIDDEN2_WIDTH, HIDDEN1_DUAL_WIDTH);
#else
    int32_t l2 = model->output_bias[bucket] +
                 dot_u8_s8_sse41(hidden, model->output_weights[bucket], HIDDEN_WIDTH);
#if MAKHOS_NNUE_V4
    {
        int8_t screlu_h[HIDDEN_WIDTH];
        for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
            screlu_h[row] = u4_screlu_from_crelu(hidden[row]);
        }
        l2 += dot_u8_s8_sse41(screlu_h, model->output_weights[bucket] + HIDDEN_WIDTH, HIDDEN_WIDTH);
    }
#endif
#endif
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    *output_sum = l2 + psqt_term;
    return 1;
}
#else
static void activate_accumulator_sse41(const int16_t *MAKHOS_NNUE_RESTRICT input,
                                       int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m128i zero = _mm_setzero_si128();
    const __m128i maximum = _mm_set1_epi32(FEATURE_SCALE);
    const __m128i multiplier = _mm_set1_epi32(ACTIVATION_SCALE);
    const __m128i rounding = _mm_set1_epi32(FEATURE_SCALE / 2);
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 8U) {
        __m128i encoded = _mm_loadu_si128((const __m128i *)(const void *)(input + column));
        __m128i lo = _mm_cvtepi16_epi32(encoded);
        __m128i hi = _mm_cvtepi16_epi32(_mm_srli_si128(encoded, 8));
        lo = _mm_srli_epi32(
            _mm_add_epi32(
                _mm_mullo_epi32(_mm_min_epi32(_mm_max_epi32(lo, zero), maximum), multiplier),
                rounding),
            11);
        hi = _mm_srli_epi32(
            _mm_add_epi32(
                _mm_mullo_epi32(_mm_min_epi32(_mm_max_epi32(hi, zero), maximum), multiplier),
                rounding),
            11);
        __m128i packed8 = _mm_packus_epi16(_mm_packs_epi32(lo, hi), zero);
        _mm_storel_epi64((__m128i *)(void *)(output + column), packed8);
    }
}

static int evaluate_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                          const int16_t *MAKHOS_NNUE_RESTRICT first,
                                          const int16_t *MAKHOS_NNUE_RESTRICT second,
                                          int32_t *output_sum) {
    int8_t features[FEATURE_WIDTH * 2U];
    activate_accumulator_sse41(first, features);
    activate_accumulator_sse41(second, features + FEATURE_WIDTH);
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        int32_t sum = model->hidden_bias[row] +
                      dot_u8_s8_sse41(features, model->hidden_weights[row], FEATURE_WIDTH * 2U);
        hidden[row] = clipped_activation(sum, ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE);
    }
    *output_sum = model->output_bias + dot_u8_s8_sse41(hidden, model->output_weights, HIDDEN_WIDTH);
    return 1;
}
#endif
#endif /* MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 (dense) */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 && MAKHOS_NNUE_FAST_AVX2 &&              \
    MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1
static uint64_t activate_accumulator_u2_sse41_sparse(const int16_t *MAKHOS_NNUE_RESTRICT input,
                                                     int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m128i zero = _mm_setzero_si128();
    const __m128i max_v = _mm_set1_epi16(FEATURE_SCALE - 1);
    uint64_t nz_mask = 0U;
    for (size_t column = 0U; column < PAIR_WIDTH; column += 16U) {
        __m128i a0 = _mm_loadu_si128((const __m128i *)(const void *)(input + column));
        __m128i b0 = _mm_loadu_si128((const __m128i *)(const void *)(input + PAIR_WIDTH + column));
        __m128i a1 = _mm_loadu_si128((const __m128i *)(const void *)(input + column + 8U));
        __m128i b1 =
            _mm_loadu_si128((const __m128i *)(const void *)(input + PAIR_WIDTH + column + 8U));
        a0 = _mm_min_epi16(_mm_max_epi16(a0, zero), max_v);
        b0 = _mm_min_epi16(_mm_max_epi16(b0, zero), max_v);
        a1 = _mm_min_epi16(_mm_max_epi16(a1, zero), max_v);
        b1 = _mm_min_epi16(_mm_max_epi16(b1, zero), max_v);
        __m128i p0 = nnue_pairwise_sse41(a0, b0);
        __m128i p1 = nnue_pairwise_sse41(a1, b1);
        __m128i packed = _mm_packs_epi16(p0, p1);
        _mm_storeu_si128((__m128i *)(void *)(output + column), packed);
        uint32_t nz = (uint32_t)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(packed, zero)));
        nz_mask |= (uint64_t)nz << (column >> 2U);
    }
    return nz_mask;
}

static inline int32_t
evaluate_sparse_l1_l2_sse41(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                            const int32_t *MAKHOS_NNUE_RESTRICT features_i32, uint64_t lo_nz,
                            uint64_t hi_nz, size_t bucket, int32_t psqt_first,
                            int32_t psqt_second) {
#if MAKHOS_SPEEDPACK_V4_NNUE
    _Static_assert(HIDDEN_WIDTH == 32 && HIDDEN2_WIDTH == 16,
                   "SpeedPackV4 SSE4.1 expects H1=32, H2=16");
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    const int32_t *bias = inc_model->hidden_bias[bucket];
    const __m128i ones = _mm_set1_epi16(1);
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l1 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m128i rnd64 = _mm_set1_epi32(64);
    __m128i acc0 = _mm_load_si128((const __m128i *)(const void *)(bias + 0U));
    __m128i acc1 = _mm_load_si128((const __m128i *)(const void *)(bias + 4U));
    __m128i acc2 = _mm_load_si128((const __m128i *)(const void *)(bias + 8U));
    __m128i acc3 = _mm_load_si128((const __m128i *)(const void *)(bias + 12U));
    __m128i acc4 = _mm_load_si128((const __m128i *)(const void *)(bias + 16U));
    __m128i acc5 = _mm_load_si128((const __m128i *)(const void *)(bias + 20U));
    __m128i acc6 = _mm_load_si128((const __m128i *)(const void *)(bias + 24U));
    __m128i acc7 = _mm_load_si128((const __m128i *)(const void *)(bias + 28U));

    uint64_t mask = lo_nz;
    for (size_t half = 0U; half < 2U; ++half) {
        const uint32_t chunk_off = half == 0U ? 0U : (uint32_t)PAIR_CHUNKS;
        while (mask != 0U) {
            const uint32_t k = chunk_off + makhos_nnue_ctz64(mask);
            mask &= mask - UINT64_C(1);
            __m128i x = _mm_set1_epi32(features_i32[k]);
            const int8_t *w = &hw_t[k][0][0];
            acc0 = _mm_add_epi32(
                acc0,
                _mm_madd_epi16(
                    _mm_maddubs_epi16(x, _mm_load_si128((const __m128i *)(const void *)(w + 0U))),
                    ones));
            acc1 = _mm_add_epi32(
                acc1,
                _mm_madd_epi16(
                    _mm_maddubs_epi16(x, _mm_load_si128((const __m128i *)(const void *)(w + 16U))),
                    ones));
            acc2 = _mm_add_epi32(
                acc2,
                _mm_madd_epi16(
                    _mm_maddubs_epi16(x, _mm_load_si128((const __m128i *)(const void *)(w + 32U))),
                    ones));
            acc3 = _mm_add_epi32(
                acc3,
                _mm_madd_epi16(
                    _mm_maddubs_epi16(x, _mm_load_si128((const __m128i *)(const void *)(w + 48U))),
                    ones));
            acc4 = _mm_add_epi32(
                acc4,
                _mm_madd_epi16(
                    _mm_maddubs_epi16(x, _mm_load_si128((const __m128i *)(const void *)(w + 64U))),
                    ones));
            acc5 = _mm_add_epi32(
                acc5,
                _mm_madd_epi16(
                    _mm_maddubs_epi16(x, _mm_load_si128((const __m128i *)(const void *)(w + 80U))),
                    ones));
            acc6 = _mm_add_epi32(
                acc6,
                _mm_madd_epi16(
                    _mm_maddubs_epi16(x, _mm_load_si128((const __m128i *)(const void *)(w + 96U))),
                    ones));
            acc7 = _mm_add_epi32(
                acc7,
                _mm_madd_epi16(
                    _mm_maddubs_epi16(x, _mm_load_si128((const __m128i *)(const void *)(w + 112U))),
                    ones));
        }
        mask = hi_nz;
    }

    acc0 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc0, max_l1), rnd64), 7);
    acc1 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc1, max_l1), rnd64), 7);
    acc2 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc2, max_l1), rnd64), 7);
    acc3 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc3, max_l1), rnd64), 7);
    acc4 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc4, max_l1), rnd64), 7);
    acc5 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc5, max_l1), rnd64), 7);
    acc6 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc6, max_l1), rnd64), 7);
    acc7 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc7, max_l1), rnd64), 7);

    __m128i p01 = _mm_max_epi16(_mm_packs_epi32(acc0, acc1), zero128);
    __m128i p23 = _mm_max_epi16(_mm_packs_epi32(acc2, acc3), zero128);
    __m128i p45 = _mm_max_epi16(_mm_packs_epi32(acc4, acc5), zero128);
    __m128i p67 = _mm_max_epi16(_mm_packs_epi32(acc6, acc7), zero128);
    __m128i h_lo = _mm_packs_epi16(p01, p23);
    __m128i h_hi = _mm_packs_epi16(p45, p67);
    const __m128i rnd64_16 = _mm_set1_epi16(64);
    __m128i s01 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p01, p01), rnd64_16), 7);
    __m128i s23 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p23, p23), rnd64_16), 7);
    __m128i s45 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p45, p45), rnd64_16), 7);
    __m128i s67 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p67, p67), rnd64_16), 7);
    __m128i s_lo = _mm_packs_epi16(s01, s23);
    __m128i s_hi = _mm_packs_epi16(s45, s67);

    const int32_t *l2_b = inc_model->l2_bias[bucket];
    __m128i l2_0 = _mm_load_si128((const __m128i *)(const void *)(l2_b + 0U));
    __m128i l2_1 = _mm_load_si128((const __m128i *)(const void *)(l2_b + 4U));
    __m128i l2_2 = _mm_load_si128((const __m128i *)(const void *)(l2_b + 8U));
    __m128i l2_3 = _mm_load_si128((const __m128i *)(const void *)(l2_b + 12U));
    const int8_t (*l2_t)[HIDDEN2_WIDTH][4U] = inc_model->l2_weights_t[bucket];
    /* Branchless in-register transposed L2: 0 store-to-load stalls, 0 _mm_hadd_epi32! */
#define V4_SSE41_L2_STEP(HC, HS, LANE, CIDX)                                                       \
    do {                                                                                           \
        __m128i xc_ = _mm_shuffle_epi32((HC), _MM_SHUFFLE((LANE), (LANE), (LANE), (LANE)));        \
        __m128i xs_ = _mm_shuffle_epi32((HS), _MM_SHUFFLE((LANE), (LANE), (LANE), (LANE)));        \
        const int8_t *wc_ = &l2_t[(CIDX)][0][0];                                                   \
        const int8_t *ws_ = &l2_t[8U + (CIDX)][0][0];                                              \
        l2_0 = _mm_add_epi32(                                                                      \
            l2_0,                                                                                  \
            _mm_madd_epi16(                                                                        \
                _mm_maddubs_epi16(xc_, _mm_load_si128((const __m128i *)(const void *)(wc_ + 0U))), \
                ones));                                                                            \
        l2_1 = _mm_add_epi32(                                                                      \
            l2_1,                                                                                  \
            _mm_madd_epi16(_mm_maddubs_epi16(                                                      \
                               xc_, _mm_load_si128((const __m128i *)(const void *)(wc_ + 16U))),   \
                           ones));                                                                 \
        l2_2 = _mm_add_epi32(                                                                      \
            l2_2,                                                                                  \
            _mm_madd_epi16(_mm_maddubs_epi16(                                                      \
                               xc_, _mm_load_si128((const __m128i *)(const void *)(wc_ + 32U))),   \
                           ones));                                                                 \
        l2_3 = _mm_add_epi32(                                                                      \
            l2_3,                                                                                  \
            _mm_madd_epi16(_mm_maddubs_epi16(                                                      \
                               xc_, _mm_load_si128((const __m128i *)(const void *)(wc_ + 48U))),   \
                           ones));                                                                 \
        l2_0 = _mm_add_epi32(                                                                      \
            l2_0,                                                                                  \
            _mm_madd_epi16(                                                                        \
                _mm_maddubs_epi16(xs_, _mm_load_si128((const __m128i *)(const void *)(ws_ + 0U))), \
                ones));                                                                            \
        l2_1 = _mm_add_epi32(                                                                      \
            l2_1,                                                                                  \
            _mm_madd_epi16(_mm_maddubs_epi16(                                                      \
                               xs_, _mm_load_si128((const __m128i *)(const void *)(ws_ + 16U))),   \
                           ones));                                                                 \
        l2_2 = _mm_add_epi32(                                                                      \
            l2_2,                                                                                  \
            _mm_madd_epi16(_mm_maddubs_epi16(                                                      \
                               xs_, _mm_load_si128((const __m128i *)(const void *)(ws_ + 32U))),   \
                           ones));                                                                 \
        l2_3 = _mm_add_epi32(                                                                      \
            l2_3,                                                                                  \
            _mm_madd_epi16(_mm_maddubs_epi16(                                                      \
                               xs_, _mm_load_si128((const __m128i *)(const void *)(ws_ + 48U))),   \
                           ones));                                                                 \
    } while (0)
    V4_SSE41_L2_STEP(h_lo, s_lo, 0, 0U);
    V4_SSE41_L2_STEP(h_lo, s_lo, 1, 1U);
    V4_SSE41_L2_STEP(h_lo, s_lo, 2, 2U);
    V4_SSE41_L2_STEP(h_lo, s_lo, 3, 3U);
    V4_SSE41_L2_STEP(h_hi, s_hi, 0, 4U);
    V4_SSE41_L2_STEP(h_hi, s_hi, 1, 5U);
    V4_SSE41_L2_STEP(h_hi, s_hi, 2, 6U);
    V4_SSE41_L2_STEP(h_hi, s_hi, 3, 7U);
#undef V4_SSE41_L2_STEP
    l2_0 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(l2_0, max_l1), rnd64), 7);
    l2_1 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(l2_1, max_l1), rnd64), 7);
    l2_2 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(l2_2, max_l1), rnd64), 7);
    l2_3 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(l2_3, max_l1), rnd64), 7);
    __m128i h2_vec = _mm_packs_epi16(_mm_max_epi16(_mm_packs_epi32(l2_0, l2_1), zero128),
                                     _mm_max_epi16(_mm_packs_epi32(l2_2, l2_3), zero128));
    const int8_t *ow = inc_model->output_weights_perm[bucket];
    __m128i out_sum = _mm_madd_epi16(
        _mm_maddubs_epi16(h2_vec, _mm_load_si128((const __m128i *)(const void *)(ow + 0U))), ones);
    out_sum = _mm_add_epi32(
        out_sum,
        _mm_madd_epi16(
            _mm_maddubs_epi16(h_lo, _mm_load_si128((const __m128i *)(const void *)(ow + 16U))),
            ones));
    out_sum = _mm_add_epi32(
        out_sum,
        _mm_madd_epi16(
            _mm_maddubs_epi16(h_hi, _mm_load_si128((const __m128i *)(const void *)(ow + 32U))),
            ones));
    out_sum = _mm_add_epi32(
        out_sum,
        _mm_madd_epi16(
            _mm_maddubs_epi16(s_lo, _mm_load_si128((const __m128i *)(const void *)(ow + 48U))),
            ones));
    out_sum = _mm_add_epi32(
        out_sum,
        _mm_madd_epi16(
            _mm_maddubs_epi16(s_hi, _mm_load_si128((const __m128i *)(const void *)(ow + 64U))),
            ones));
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return inc_model->output_bias[bucket] + hsum_epi32_sse41(out_sum) + psqt_term;
#else
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    const __m128i ones = _mm_set1_epi16(1);
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l1 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m128i rnd64 = _mm_set1_epi32(64);
    __m128i out_sum = _mm_setzero_si128();

    for (size_t row_base = 0U; row_base < HIDDEN_WIDTH; row_base += 32U) {
        const int32_t *bias = model->hidden_bias[bucket] + row_base;
        __m128i acc0 = _mm_loadu_si128((const __m128i *)(const void *)(bias + 0U));
        __m128i acc1 = _mm_loadu_si128((const __m128i *)(const void *)(bias + 4U));
        __m128i acc2 = _mm_loadu_si128((const __m128i *)(const void *)(bias + 8U));
        __m128i acc3 = _mm_loadu_si128((const __m128i *)(const void *)(bias + 12U));
        __m128i acc4 = _mm_loadu_si128((const __m128i *)(const void *)(bias + 16U));
        __m128i acc5 = _mm_loadu_si128((const __m128i *)(const void *)(bias + 20U));
        __m128i acc6 = _mm_loadu_si128((const __m128i *)(const void *)(bias + 24U));
        __m128i acc7 = _mm_loadu_si128((const __m128i *)(const void *)(bias + 28U));

        uint64_t mask = lo_nz;
        for (size_t half = 0U; half < 2U; ++half) {
            const uint32_t chunk_off = half == 0U ? 0U : (uint32_t)PAIR_CHUNKS;
            while (mask != 0U) {
                uint32_t k = chunk_off + makhos_nnue_ctz64(mask);
                mask &= mask - UINT64_C(1);
                __m128i x = _mm_set1_epi32(features_i32[k]);
                const int8_t *w = &hw_t[k][row_base][0];
                acc0 = _mm_add_epi32(
                    acc0,
                    _mm_madd_epi16(_mm_maddubs_epi16(
                                       x, _mm_loadu_si128((const __m128i *)(const void *)(w + 0U))),
                                   ones));
                acc1 = _mm_add_epi32(
                    acc1, _mm_madd_epi16(
                              _mm_maddubs_epi16(
                                  x, _mm_loadu_si128((const __m128i *)(const void *)(w + 16U))),
                              ones));
                acc2 = _mm_add_epi32(
                    acc2, _mm_madd_epi16(
                              _mm_maddubs_epi16(
                                  x, _mm_loadu_si128((const __m128i *)(const void *)(w + 32U))),
                              ones));
                acc3 = _mm_add_epi32(
                    acc3, _mm_madd_epi16(
                              _mm_maddubs_epi16(
                                  x, _mm_loadu_si128((const __m128i *)(const void *)(w + 48U))),
                              ones));
                acc4 = _mm_add_epi32(
                    acc4, _mm_madd_epi16(
                              _mm_maddubs_epi16(
                                  x, _mm_loadu_si128((const __m128i *)(const void *)(w + 64U))),
                              ones));
                acc5 = _mm_add_epi32(
                    acc5, _mm_madd_epi16(
                              _mm_maddubs_epi16(
                                  x, _mm_loadu_si128((const __m128i *)(const void *)(w + 80U))),
                              ones));
                acc6 = _mm_add_epi32(
                    acc6, _mm_madd_epi16(
                              _mm_maddubs_epi16(
                                  x, _mm_loadu_si128((const __m128i *)(const void *)(w + 96U))),
                              ones));
                acc7 = _mm_add_epi32(
                    acc7, _mm_madd_epi16(
                              _mm_maddubs_epi16(
                                  x, _mm_loadu_si128((const __m128i *)(const void *)(w + 112U))),
                              ones));
            }
            mask = hi_nz;
        }

        acc0 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc0, max_l1), rnd64), 7);
        acc1 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc1, max_l1), rnd64), 7);
        acc2 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc2, max_l1), rnd64), 7);
        acc3 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc3, max_l1), rnd64), 7);
        acc4 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc4, max_l1), rnd64), 7);
        acc5 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc5, max_l1), rnd64), 7);
        acc6 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc6, max_l1), rnd64), 7);
        acc7 = _mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(acc7, max_l1), rnd64), 7);

        __m128i p01 = _mm_max_epi16(_mm_packs_epi32(acc0, acc1), zero128);
        __m128i p23 = _mm_max_epi16(_mm_packs_epi32(acc2, acc3), zero128);
        __m128i p45 = _mm_max_epi16(_mm_packs_epi32(acc4, acc5), zero128);
        __m128i p67 = _mm_max_epi16(_mm_packs_epi32(acc6, acc7), zero128);
        __m128i h_lo = _mm_packs_epi16(p01, p23);
        __m128i h_hi = _mm_packs_epi16(p45, p67);
#if MAKHOS_NNUE_V5
        {
            const __m128i rnd64_16 = _mm_set1_epi16(64);
            __m128i s01 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p01, p01), rnd64_16), 7);
            __m128i s23 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p23, p23), rnd64_16), 7);
            __m128i s45 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p45, p45), rnd64_16), 7);
            __m128i s67 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p67, p67), rnd64_16), 7);
            __m128i s_lo = _mm_packs_epi16(s01, s23);
            __m128i s_hi = _mm_packs_epi16(s45, s67);
            __m128i h2_q[HIDDEN2_WIDTH / 4U];
            for (size_t g = 0U; g < HIDDEN2_WIDTH / 4U; ++g) {
                const size_t r = g * 4U;
                const int8_t *w0 = model->l2_weights[bucket][r + 0U];
                const int8_t *w1 = model->l2_weights[bucket][r + 1U];
                const int8_t *w2 = model->l2_weights[bucket][r + 2U];
                const int8_t *w3 = model->l2_weights[bucket][r + 3U];
                __m128i a0 = _mm_add_epi32(
                    _mm_add_epi32(
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                h_lo, _mm_loadu_si128((const __m128i *)(const void *)(w0 + 0U))),
                            ones),
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                h_hi, _mm_loadu_si128((const __m128i *)(const void *)(w0 + 16U))),
                            ones)),
                    _mm_add_epi32(
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                s_lo, _mm_loadu_si128((const __m128i *)(const void *)(w0 + 32U))),
                            ones),
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                s_hi, _mm_loadu_si128((const __m128i *)(const void *)(w0 + 48U))),
                            ones)));
                __m128i a1 = _mm_add_epi32(
                    _mm_add_epi32(
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                h_lo, _mm_loadu_si128((const __m128i *)(const void *)(w1 + 0U))),
                            ones),
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                h_hi, _mm_loadu_si128((const __m128i *)(const void *)(w1 + 16U))),
                            ones)),
                    _mm_add_epi32(
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                s_lo, _mm_loadu_si128((const __m128i *)(const void *)(w1 + 32U))),
                            ones),
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                s_hi, _mm_loadu_si128((const __m128i *)(const void *)(w1 + 48U))),
                            ones)));
                __m128i a2 = _mm_add_epi32(
                    _mm_add_epi32(
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                h_lo, _mm_loadu_si128((const __m128i *)(const void *)(w2 + 0U))),
                            ones),
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                h_hi, _mm_loadu_si128((const __m128i *)(const void *)(w2 + 16U))),
                            ones)),
                    _mm_add_epi32(
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                s_lo, _mm_loadu_si128((const __m128i *)(const void *)(w2 + 32U))),
                            ones),
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                s_hi, _mm_loadu_si128((const __m128i *)(const void *)(w2 + 48U))),
                            ones)));
                __m128i a3 = _mm_add_epi32(
                    _mm_add_epi32(
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                h_lo, _mm_loadu_si128((const __m128i *)(const void *)(w3 + 0U))),
                            ones),
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                h_hi, _mm_loadu_si128((const __m128i *)(const void *)(w3 + 16U))),
                            ones)),
                    _mm_add_epi32(
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                s_lo, _mm_loadu_si128((const __m128i *)(const void *)(w3 + 32U))),
                            ones),
                        _mm_madd_epi16(
                            _mm_maddubs_epi16(
                                s_hi, _mm_loadu_si128((const __m128i *)(const void *)(w3 + 48U))),
                            ones)));
                __m128i sum4 = _mm_hadd_epi32(_mm_hadd_epi32(a0, a1), _mm_hadd_epi32(a2, a3));
                sum4 = _mm_add_epi32(
                    sum4,
                    _mm_loadu_si128((const __m128i *)(const void *)(model->l2_bias[bucket] + r)));
                sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l1);
                h2_q[g] = _mm_srli_epi32(_mm_add_epi32(sum4, rnd64), 7);
            }
            __m128i h2_vec = _mm_packus_epi16(_mm_packs_epi32(h2_q[0], h2_q[1]),
                                              _mm_packs_epi32(h2_q[2], h2_q[3]));
            const int8_t *ow = model->output_weights[bucket];
            out_sum = _mm_add_epi32(
                out_sum, _mm_madd_epi16(
                             _mm_maddubs_epi16(
                                 h2_vec, _mm_loadu_si128((const __m128i *)(const void *)(ow + 0U))),
                             ones));
            out_sum = _mm_add_epi32(
                out_sum,
                _mm_add_epi32(
                    _mm_madd_epi16(
                        _mm_maddubs_epi16(
                            h_lo, _mm_loadu_si128((const __m128i *)(const void *)(ow + 16U))),
                        ones),
                    _mm_madd_epi16(
                        _mm_maddubs_epi16(
                            h_hi, _mm_loadu_si128((const __m128i *)(const void *)(ow + 32U))),
                        ones)));
            out_sum = _mm_add_epi32(
                out_sum,
                _mm_add_epi32(
                    _mm_madd_epi16(
                        _mm_maddubs_epi16(
                            s_lo, _mm_loadu_si128((const __m128i *)(const void *)(ow + 48U))),
                        ones),
                    _mm_madd_epi16(
                        _mm_maddubs_epi16(
                            s_hi, _mm_loadu_si128((const __m128i *)(const void *)(ow + 64U))),
                        ones)));
        }
#else
        const int8_t *out_w = model->output_weights[bucket] + row_base;
        out_sum = _mm_add_epi32(
            out_sum,
            _mm_add_epi32(
                _mm_madd_epi16(
                    _mm_maddubs_epi16(h_lo,
                                      _mm_loadu_si128((const __m128i *)(const void *)(out_w + 0U))),
                    ones),
                _mm_madd_epi16(
                    _mm_maddubs_epi16(
                        h_hi, _mm_loadu_si128((const __m128i *)(const void *)(out_w + 16U))),
                    ones)));
#if MAKHOS_NNUE_V4
        {
            const __m128i rnd64_16 = _mm_set1_epi16(64);
            __m128i s01 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p01, p01), rnd64_16), 7);
            __m128i s23 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p23, p23), rnd64_16), 7);
            __m128i s45 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p45, p45), rnd64_16), 7);
            __m128i s67 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p67, p67), rnd64_16), 7);
            __m128i s_lo = _mm_packs_epi16(s01, s23);
            __m128i s_hi = _mm_packs_epi16(s45, s67);
            const int8_t *sout_w = out_w + HIDDEN_WIDTH;
            out_sum = _mm_add_epi32(
                out_sum,
                _mm_add_epi32(
                    _mm_madd_epi16(
                        _mm_maddubs_epi16(
                            s_lo, _mm_loadu_si128((const __m128i *)(const void *)(sout_w + 0U))),
                        ones),
                    _mm_madd_epi16(
                        _mm_maddubs_epi16(
                            s_hi, _mm_loadu_si128((const __m128i *)(const void *)(sout_w + 16U))),
                        ones)));
        }
#endif
#endif
    }
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return model->output_bias[bucket] + hsum_epi32_sse41(out_sum) + psqt_term;
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
}

static int32_t evaluate_accumulator_sums_sparse_avx2(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT first, const int16_t *MAKHOS_NNUE_RESTRICT second,
    size_t bucket, int32_t psqt_first, int32_t psqt_second) {
    _Static_assert(PAIR_CHUNKS <= 64,
                   "sparse L1 expects <= 64 4-byte chunks per perspective (FEATURE_WIDTH <= 512)");
    union {
        _Alignas(16) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    uint64_t lo_nz = activate_accumulator_u2_sse41_sparse(first, features.i8);
    uint64_t hi_nz = activate_accumulator_u2_sse41_sparse(second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_sse41(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                       psqt_second);
}
#endif /* SSE41 sparse L1/L2 */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 && MAKHOS_NNUE_FAST_AVX2 &&              \
    MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1 && MAKHOS_SPEEDPACK_V3B
#define MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL 1
#if MAKHOS_SPEEDPACK_V4_NNUE
static uint64_t activate_leaf_delta_u2_sse41_sparse_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent, const uint16_t *MAKHOS_NNUE_RESTRICT removed,
    uint32_t rem_base_end, uint32_t removed_count, const uint16_t *MAKHOS_NNUE_RESTRICT added,
    uint32_t add_base_end, uint32_t added_count, size_t bucket,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m128i zero = _mm_setzero_si128();
    const __m128i max_v = _mm_set1_epi16(FEATURE_SCALE - 1);
    int32_t psqt_val = *psqt_io;
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < rem_base_end; ++i) {
        psqt_val -= inc_model->psqt_weights[removed[i]][bucket];
    }
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < add_base_end; ++i) {
        psqt_val += inc_model->psqt_weights[added[i]][bucket];
    }
    uint64_t nz_mask = 0U;
    for (size_t base = 0U; base < PAIR_WIDTH; base += 32U) {
        __m128i a0 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 0U));
        __m128i a1 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 8U));
        __m128i a2 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 16U));
        __m128i a3 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 24U));
        __m128i b0 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 0U));
        __m128i b1 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 8U));
        __m128i b2 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 16U));
        __m128i b3 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 24U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]];
            a0 = _mm_sub_epi16(a0, _mm_load_si128((const __m128i *)(const void *)(w + base + 0U)));
            a1 = _mm_sub_epi16(a1, _mm_load_si128((const __m128i *)(const void *)(w + base + 8U)));
            a2 = _mm_sub_epi16(a2, _mm_load_si128((const __m128i *)(const void *)(w + base + 16U)));
            a3 = _mm_sub_epi16(a3, _mm_load_si128((const __m128i *)(const void *)(w + base + 24U)));
            b0 = _mm_sub_epi16(
                b0, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm_sub_epi16(
                b1, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 8U)));
            b2 = _mm_sub_epi16(
                b2, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b3 = _mm_sub_epi16(
                b3, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 24U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]];
            a0 = _mm_add_epi16(a0, _mm_load_si128((const __m128i *)(const void *)(w + base + 0U)));
            a1 = _mm_add_epi16(a1, _mm_load_si128((const __m128i *)(const void *)(w + base + 8U)));
            a2 = _mm_add_epi16(a2, _mm_load_si128((const __m128i *)(const void *)(w + base + 16U)));
            a3 = _mm_add_epi16(a3, _mm_load_si128((const __m128i *)(const void *)(w + base + 24U)));
            b0 = _mm_add_epi16(
                b0, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm_add_epi16(
                b1, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 8U)));
            b2 = _mm_add_epi16(
                b2, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b3 = _mm_add_epi16(
                b3, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 24U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS];
            a0 = _mm_sub_epi16(a0, nnue_load_pair8_sse41(w + base + 0U));
            a1 = _mm_sub_epi16(a1, nnue_load_pair8_sse41(w + base + 8U));
            a2 = _mm_sub_epi16(a2, nnue_load_pair8_sse41(w + base + 16U));
            a3 = _mm_sub_epi16(a3, nnue_load_pair8_sse41(w + base + 24U));
            b0 = _mm_sub_epi16(b0, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 0U));
            b1 = _mm_sub_epi16(b1, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 8U));
            b2 = _mm_sub_epi16(b2, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 16U));
            b3 = _mm_sub_epi16(b3, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 24U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS];
            a0 = _mm_add_epi16(a0, nnue_load_pair8_sse41(w + base + 0U));
            a1 = _mm_add_epi16(a1, nnue_load_pair8_sse41(w + base + 8U));
            a2 = _mm_add_epi16(a2, nnue_load_pair8_sse41(w + base + 16U));
            a3 = _mm_add_epi16(a3, nnue_load_pair8_sse41(w + base + 24U));
            b0 = _mm_add_epi16(b0, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 0U));
            b1 = _mm_add_epi16(b1, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 8U));
            b2 = _mm_add_epi16(b2, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 16U));
            b3 = _mm_add_epi16(b3, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 24U));
        }
        a0 = _mm_min_epi16(_mm_max_epi16(a0, zero), max_v);
        b0 = _mm_min_epi16(_mm_max_epi16(b0, zero), max_v);
        a1 = _mm_min_epi16(_mm_max_epi16(a1, zero), max_v);
        b1 = _mm_min_epi16(_mm_max_epi16(b1, zero), max_v);
        __m128i pk0 = _mm_packs_epi16(nnue_pairwise_sse41(a0, b0), nnue_pairwise_sse41(a1, b1));
        _mm_store_si128((__m128i *)(void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(pk0, zero)))
                   << (base >> 2U);

        a2 = _mm_min_epi16(_mm_max_epi16(a2, zero), max_v);
        b2 = _mm_min_epi16(_mm_max_epi16(b2, zero), max_v);
        a3 = _mm_min_epi16(_mm_max_epi16(a3, zero), max_v);
        b3 = _mm_min_epi16(_mm_max_epi16(b3, zero), max_v);
        __m128i pk1 = _mm_packs_epi16(nnue_pairwise_sse41(a2, b2), nnue_pairwise_sse41(a3, b3));
        _mm_store_si128((__m128i *)(void *)(output + base + 16U), pk1);
        nz_mask |= (uint64_t)(uint32_t)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(pk1, zero)))
                   << ((base + 16U) >> 2U);
    }
    *psqt_io = psqt_val;
    return nz_mask;
}

static int32_t evaluate_leaf_delta_fast_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_base_first, uint32_t rc_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_base_first, uint32_t ac_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_base_second, uint32_t rc_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_base_second, uint32_t ac_second,
    size_t bucket, int32_t parent_psqt_first, int32_t parent_psqt_second) {
    union {
        _Alignas(16) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    uint64_t lo_nz = activate_leaf_delta_u2_sse41_sparse_v4(
        inc_model, parent_first, rem_first, rc_base_first, rc_first, add_first, ac_base_first,
        ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_sse41_sparse_v4(
        inc_model, parent_second, rem_second, rc_base_second, rc_second, add_second, ac_base_second,
        ac_second, bucket, &psqt_second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_sse41(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                       psqt_second);
}

static int32_t
evaluate_leaf_delta_fast_avx2(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second,
                              size_t bucket, int32_t parent_psqt_first,
                              int32_t parent_psqt_second) {
    return evaluate_leaf_delta_fast_v4(inc_model, parent_first, parent_second, rem_first,
                                       v4_scan_base_end(rem_first, rc_first), rc_first, add_first,
                                       v4_scan_base_end(add_first, ac_first), ac_first, rem_second,
                                       v4_scan_base_end(rem_second, rc_second), rc_second,
                                       add_second, v4_scan_base_end(add_second, ac_second),
                                       ac_second, bucket, parent_psqt_first, parent_psqt_second);
}
#else
static uint64_t activate_leaf_delta_u2_sse41_sparse(
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT parent,
    const uint16_t *MAKHOS_NNUE_RESTRICT removed, uint32_t removed_count,
    const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t added_count,
    int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m128i zero = _mm_setzero_si128();
    const __m128i max_v = _mm_set1_epi16(FEATURE_SCALE - 1);
    uint64_t nz_mask = 0U;
    for (size_t base = 0U; base < PAIR_WIDTH; base += 32U) {
        __m128i a0 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 0U));
        __m128i a1 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 8U));
        __m128i a2 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 16U));
        __m128i a3 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 24U));
        __m128i b0 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 0U));
        __m128i b1 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 8U));
        __m128i b2 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 16U));
        __m128i b3 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 24U));
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t i = 0U; i < removed_count; ++i) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[i];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = _mm_sub_epi16(a0,
                                   _mm_loadu_si128((const __m128i *)(const void *)(w + base + 0U)));
                a1 = _mm_sub_epi16(a1,
                                   _mm_loadu_si128((const __m128i *)(const void *)(w + base + 8U)));
                a2 = _mm_sub_epi16(
                    a2, _mm_loadu_si128((const __m128i *)(const void *)(w + base + 16U)));
                a3 = _mm_sub_epi16(
                    a3, _mm_loadu_si128((const __m128i *)(const void *)(w + base + 24U)));
                b0 = _mm_sub_epi16(
                    b0,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
                b1 = _mm_sub_epi16(
                    b1,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 8U)));
                b2 = _mm_sub_epi16(
                    b2,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
                b3 = _mm_sub_epi16(
                    b3,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 24U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = _mm_sub_epi16(a0, nnue_load_pair8_sse41(w + base + 0U));
                a1 = _mm_sub_epi16(a1, nnue_load_pair8_sse41(w + base + 8U));
                a2 = _mm_sub_epi16(a2, nnue_load_pair8_sse41(w + base + 16U));
                a3 = _mm_sub_epi16(a3, nnue_load_pair8_sse41(w + base + 24U));
                b0 = _mm_sub_epi16(b0, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 0U));
                b1 = _mm_sub_epi16(b1, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 8U));
                b2 = _mm_sub_epi16(b2, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 16U));
                b3 = _mm_sub_epi16(b3, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 24U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[i]];
            a0 = _mm_sub_epi16(a0, nnue_load_ft8_sse41(w + base + 0U));
            a1 = _mm_sub_epi16(a1, nnue_load_ft8_sse41(w + base + 8U));
            a2 = _mm_sub_epi16(a2, nnue_load_ft8_sse41(w + base + 16U));
            a3 = _mm_sub_epi16(a3, nnue_load_ft8_sse41(w + base + 24U));
            b0 = _mm_sub_epi16(b0, nnue_load_ft8_sse41(w + PAIR_WIDTH + base + 0U));
            b1 = _mm_sub_epi16(b1, nnue_load_ft8_sse41(w + PAIR_WIDTH + base + 8U));
            b2 = _mm_sub_epi16(b2, nnue_load_ft8_sse41(w + PAIR_WIDTH + base + 16U));
            b3 = _mm_sub_epi16(b3, nnue_load_ft8_sse41(w + PAIR_WIDTH + base + 24U));
#endif
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t i = 0U; i < added_count; ++i) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[i];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = _mm_add_epi16(a0,
                                   _mm_loadu_si128((const __m128i *)(const void *)(w + base + 0U)));
                a1 = _mm_add_epi16(a1,
                                   _mm_loadu_si128((const __m128i *)(const void *)(w + base + 8U)));
                a2 = _mm_add_epi16(
                    a2, _mm_loadu_si128((const __m128i *)(const void *)(w + base + 16U)));
                a3 = _mm_add_epi16(
                    a3, _mm_loadu_si128((const __m128i *)(const void *)(w + base + 24U)));
                b0 = _mm_add_epi16(
                    b0,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
                b1 = _mm_add_epi16(
                    b1,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 8U)));
                b2 = _mm_add_epi16(
                    b2,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
                b3 = _mm_add_epi16(
                    b3,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 24U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = _mm_add_epi16(a0, nnue_load_pair8_sse41(w + base + 0U));
                a1 = _mm_add_epi16(a1, nnue_load_pair8_sse41(w + base + 8U));
                a2 = _mm_add_epi16(a2, nnue_load_pair8_sse41(w + base + 16U));
                a3 = _mm_add_epi16(a3, nnue_load_pair8_sse41(w + base + 24U));
                b0 = _mm_add_epi16(b0, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 0U));
                b1 = _mm_add_epi16(b1, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 8U));
                b2 = _mm_add_epi16(b2, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 16U));
                b3 = _mm_add_epi16(b3, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 24U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[i]];
            a0 = _mm_add_epi16(a0, nnue_load_ft8_sse41(w + base + 0U));
            a1 = _mm_add_epi16(a1, nnue_load_ft8_sse41(w + base + 8U));
            a2 = _mm_add_epi16(a2, nnue_load_ft8_sse41(w + base + 16U));
            a3 = _mm_add_epi16(a3, nnue_load_ft8_sse41(w + base + 24U));
            b0 = _mm_add_epi16(b0, nnue_load_ft8_sse41(w + PAIR_WIDTH + base + 0U));
            b1 = _mm_add_epi16(b1, nnue_load_ft8_sse41(w + PAIR_WIDTH + base + 8U));
            b2 = _mm_add_epi16(b2, nnue_load_ft8_sse41(w + PAIR_WIDTH + base + 16U));
            b3 = _mm_add_epi16(b3, nnue_load_ft8_sse41(w + PAIR_WIDTH + base + 24U));
#endif
        }
        a0 = _mm_min_epi16(_mm_max_epi16(a0, zero), max_v);
        b0 = _mm_min_epi16(_mm_max_epi16(b0, zero), max_v);
        a1 = _mm_min_epi16(_mm_max_epi16(a1, zero), max_v);
        b1 = _mm_min_epi16(_mm_max_epi16(b1, zero), max_v);
        __m128i pk0 = _mm_packs_epi16(nnue_pairwise_sse41(a0, b0), nnue_pairwise_sse41(a1, b1));
        _mm_store_si128((__m128i *)(void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(pk0, zero)))
                   << (base >> 2U);

        a2 = _mm_min_epi16(_mm_max_epi16(a2, zero), max_v);
        b2 = _mm_min_epi16(_mm_max_epi16(b2, zero), max_v);
        a3 = _mm_min_epi16(_mm_max_epi16(a3, zero), max_v);
        b3 = _mm_min_epi16(_mm_max_epi16(b3, zero), max_v);
        __m128i pk1 = _mm_packs_epi16(nnue_pairwise_sse41(a2, b2), nnue_pairwise_sse41(a3, b3));
        _mm_store_si128((__m128i *)(void *)(output + base + 16U), pk1);
        nz_mask |= (uint64_t)(uint32_t)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(pk1, zero)))
                   << ((base + 16U) >> 2U);
    }
    return nz_mask;
}

static int32_t
evaluate_leaf_delta_fast_avx2(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second,
                              size_t bucket, int32_t parent_psqt_first,
                              int32_t parent_psqt_second) {
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    union {
        _Alignas(16) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    uint64_t lo_nz = activate_leaf_delta_u2_sse41_sparse(model, parent_first, rem_first, rc_first,
                                                         add_first, ac_first, features.i8);
    uint64_t hi_nz =
        activate_leaf_delta_u2_sse41_sparse(model, parent_second, rem_second, rc_second, add_second,
                                            ac_second, features.i8 + PAIR_WIDTH);
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < rc_first; ++i)
        if (rem_first[i] < PSQT_DIMS) psqt_first -= model->psqt_weights[rem_first[i]][bucket];
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < ac_first; ++i)
        if (add_first[i] < PSQT_DIMS) psqt_first += model->psqt_weights[add_first[i]][bucket];
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < rc_second; ++i)
        if (rem_second[i] < PSQT_DIMS) psqt_second -= model->psqt_weights[rem_second[i]][bucket];
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < ac_second; ++i)
        if (add_second[i] < PSQT_DIMS) psqt_second += model->psqt_weights[add_second[i]][bucket];
    return evaluate_sparse_l1_l2_sse41(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                       psqt_second);
}
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
#endif /* SSE41 leaf delta */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 && MAKHOS_NNUE_FAST_AVX2
#if MAKHOS_NNUE_U2
_Static_assert(FEATURE_WIDTH % 64 == 0, "MAKHOS_NNUE_U2 FAST requires FEATURE_WIDTH % 64 == 0");
_Static_assert(HIDDEN_WIDTH == 32 || HIDDEN_WIDTH == 64,
               "MAKHOS_NNUE_U2 FAST requires HIDDEN_WIDTH == 32 or 64");
_Static_assert(FEATURE_SCALE == 512 && ACTIVATION_SCALE == 128 && HIDDEN_WEIGHT_SCALE == 128 &&
                   OUTPUT_WEIGHT_SCALE == 128,
               "MAKHOS_NNUE_U2 FAST exact bit identities require u2 scales");

static int32_t
evaluate_accumulator_sums_fast_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                    const int16_t *MAKHOS_NNUE_RESTRICT first,
                                    const int16_t *MAKHOS_NNUE_RESTRICT second, size_t bucket,
                                    int32_t psqt_first, int32_t psqt_second) {
#if MAKHOS_NNUE_V5
    int32_t output_sum_v5 = 0;
    (void)evaluate_accumulator_sums_avx2(model, first, second, bucket, psqt_first, psqt_second,
                                         &output_sum_v5);
    return output_sum_v5;
#else
    int8_t features[HIDDEN_INPUT_WIDTH];
    activate_accumulator_u2_sse41(first, features);
    activate_accumulator_u2_sse41(second, features + PAIR_WIDTH);

    const __m128i ones = _mm_set1_epi16(1);
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l1 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m128i rnd64 = _mm_set1_epi32(64);
    __m128i h_quads[HIDDEN_WIDTH / 4U];
    for (size_t g = 0U; g < HIDDEN_WIDTH / 4U; ++g) {
        const size_t r = g * 4U;
        const int8_t *w0 = model->hidden_weights[bucket][r + 0U];
        const int8_t *w1 = model->hidden_weights[bucket][r + 1U];
        const int8_t *w2 = model->hidden_weights[bucket][r + 2U];
        const int8_t *w3 = model->hidden_weights[bucket][r + 3U];
        __m128i a0 = _mm_setzero_si128();
        __m128i a1 = _mm_setzero_si128();
        __m128i a2 = _mm_setzero_si128();
        __m128i a3 = _mm_setzero_si128();
        for (size_t col = 0U; col < HIDDEN_INPUT_WIDTH; col += 16U) {
            __m128i x = _mm_loadu_si128((const __m128i *)(const void *)(features + col));
            a0 = _mm_add_epi32(
                a0,
                _mm_madd_epi16(_mm_maddubs_epi16(
                                   x, _mm_loadu_si128((const __m128i *)(const void *)(w0 + col))),
                               ones));
            a1 = _mm_add_epi32(
                a1,
                _mm_madd_epi16(_mm_maddubs_epi16(
                                   x, _mm_loadu_si128((const __m128i *)(const void *)(w1 + col))),
                               ones));
            a2 = _mm_add_epi32(
                a2,
                _mm_madd_epi16(_mm_maddubs_epi16(
                                   x, _mm_loadu_si128((const __m128i *)(const void *)(w2 + col))),
                               ones));
            a3 = _mm_add_epi32(
                a3,
                _mm_madd_epi16(_mm_maddubs_epi16(
                                   x, _mm_loadu_si128((const __m128i *)(const void *)(w3 + col))),
                               ones));
        }
        __m128i sum4 = _mm_hadd_epi32(_mm_hadd_epi32(a0, a1), _mm_hadd_epi32(a2, a3));
        sum4 = _mm_add_epi32(
            sum4, _mm_loadu_si128((const __m128i *)(const void *)(model->hidden_bias[bucket] + r)));
        sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l1);
        h_quads[g] = _mm_srli_epi32(_mm_add_epi32(sum4, rnd64), 7);
    }
    __m128i out_sum = _mm_setzero_si128();
    for (size_t b32 = 0U; b32 < HIDDEN_WIDTH / 32U; ++b32) {
        const size_t q = b32 * 8U;
        __m128i p01 = _mm_packs_epi32(h_quads[q + 0U], h_quads[q + 1U]);
        __m128i p23 = _mm_packs_epi32(h_quads[q + 2U], h_quads[q + 3U]);
        __m128i p45 = _mm_packs_epi32(h_quads[q + 4U], h_quads[q + 5U]);
        __m128i p67 = _mm_packs_epi32(h_quads[q + 6U], h_quads[q + 7U]);
        __m128i h_lo = _mm_packus_epi16(p01, p23);
        __m128i h_hi = _mm_packus_epi16(p45, p67);
        const int8_t *out_w = model->output_weights[bucket] + b32 * 32U;
        out_sum = _mm_add_epi32(
            out_sum,
            _mm_add_epi32(
                _mm_madd_epi16(
                    _mm_maddubs_epi16(h_lo,
                                      _mm_loadu_si128((const __m128i *)(const void *)(out_w + 0U))),
                    ones),
                _mm_madd_epi16(
                    _mm_maddubs_epi16(
                        h_hi, _mm_loadu_si128((const __m128i *)(const void *)(out_w + 16U))),
                    ones)));
#if MAKHOS_NNUE_V4
        {
            const __m128i rnd64_16 = _mm_set1_epi16(64);
            __m128i s01 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p01, p01), rnd64_16), 7);
            __m128i s23 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p23, p23), rnd64_16), 7);
            __m128i s45 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p45, p45), rnd64_16), 7);
            __m128i s67 = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(p67, p67), rnd64_16), 7);
            __m128i s_lo = _mm_packus_epi16(s01, s23);
            __m128i s_hi = _mm_packus_epi16(s45, s67);
            const int8_t *sout_w = out_w + HIDDEN_WIDTH;
            out_sum = _mm_add_epi32(
                out_sum,
                _mm_add_epi32(
                    _mm_madd_epi16(
                        _mm_maddubs_epi16(
                            s_lo, _mm_loadu_si128((const __m128i *)(const void *)(sout_w + 0U))),
                        ones),
                    _mm_madd_epi16(
                        _mm_maddubs_epi16(
                            s_hi, _mm_loadu_si128((const __m128i *)(const void *)(sout_w + 16U))),
                        ones)));
        }
#endif
    }
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return model->output_bias[bucket] + hsum_epi32_sse41(out_sum) + psqt_term;
#endif
}
#else
_Static_assert(FEATURE_WIDTH % 32 == 0, "MAKHOS_NNUE_FAST requires FEATURE_WIDTH % 32 == 0");
_Static_assert(HIDDEN_WIDTH == 32, "MAKHOS_NNUE_FAST requires HIDDEN_WIDTH == 32");
_Static_assert(FEATURE_SCALE == 2048 && ACTIVATION_SCALE == 127 && HIDDEN_WEIGHT_SCALE == 256,
               "MAKHOS_NNUE_FAST exact bit identities require v1 scales");

static void activate_accumulator_fast_sse41(const int16_t *MAKHOS_NNUE_RESTRICT input,
                                            int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m128i zero = _mm_setzero_si128();
    const __m128i max_v = _mm_set1_epi16(FEATURE_SCALE - 1);
    const __m128i mult = _mm_set1_epi16(ACTIVATION_SCALE);
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 16U) {
        __m128i v0 = _mm_min_epi16(
            _mm_max_epi16(_mm_loadu_si128((const __m128i *)(const void *)(input + column)), zero),
            max_v);
        __m128i v1 = _mm_min_epi16(
            _mm_max_epi16(_mm_loadu_si128((const __m128i *)(const void *)(input + column + 8U)),
                          zero),
            max_v);
        v0 = _mm_mulhrs_epi16(_mm_slli_epi16(v0, 4), mult);
        v1 = _mm_mulhrs_epi16(_mm_slli_epi16(v1, 4), mult);
        _mm_storeu_si128((__m128i *)(void *)(output + column), _mm_packus_epi16(v0, v1));
    }
}

static int32_t
evaluate_accumulator_sums_fast_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                    const int16_t *MAKHOS_NNUE_RESTRICT first,
                                    const int16_t *MAKHOS_NNUE_RESTRICT second) {
    int8_t features[FEATURE_WIDTH * 2U];
    activate_accumulator_fast_sse41(first, features);
    activate_accumulator_fast_sse41(second, features + FEATURE_WIDTH);
    const __m128i ones = _mm_set1_epi16(1);
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l1 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE);
    const __m128i round_l1 = _mm_set1_epi32(HIDDEN_WEIGHT_SCALE / 2);
    __m128i h_quads[8];
    for (size_t g = 0U; g < 8U; ++g) {
        const size_t r = g * 4U;
        const int8_t *w0 = model->hidden_weights[r + 0U];
        const int8_t *w1 = model->hidden_weights[r + 1U];
        const int8_t *w2 = model->hidden_weights[r + 2U];
        const int8_t *w3 = model->hidden_weights[r + 3U];
        __m128i a0 = _mm_setzero_si128();
        __m128i a1 = _mm_setzero_si128();
        __m128i a2 = _mm_setzero_si128();
        __m128i a3 = _mm_setzero_si128();
        for (size_t col = 0U; col < FEATURE_WIDTH * 2U; col += 16U) {
            __m128i x = _mm_loadu_si128((const __m128i *)(const void *)(features + col));
            a0 = _mm_add_epi32(
                a0,
                _mm_madd_epi16(_mm_maddubs_epi16(
                                   x, _mm_loadu_si128((const __m128i *)(const void *)(w0 + col))),
                               ones));
            a1 = _mm_add_epi32(
                a1,
                _mm_madd_epi16(_mm_maddubs_epi16(
                                   x, _mm_loadu_si128((const __m128i *)(const void *)(w1 + col))),
                               ones));
            a2 = _mm_add_epi32(
                a2,
                _mm_madd_epi16(_mm_maddubs_epi16(
                                   x, _mm_loadu_si128((const __m128i *)(const void *)(w2 + col))),
                               ones));
            a3 = _mm_add_epi32(
                a3,
                _mm_madd_epi16(_mm_maddubs_epi16(
                                   x, _mm_loadu_si128((const __m128i *)(const void *)(w3 + col))),
                               ones));
        }
        __m128i sum4 = _mm_hadd_epi32(_mm_hadd_epi32(a0, a1), _mm_hadd_epi32(a2, a3));
        sum4 = _mm_add_epi32(
            sum4, _mm_loadu_si128((const __m128i *)(const void *)(model->hidden_bias + r)));
        sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l1);
        h_quads[g] = _mm_srli_epi32(_mm_add_epi32(sum4, round_l1), 8);
    }
    __m128i h_lo = _mm_packus_epi16(_mm_packs_epi32(h_quads[0], h_quads[1]),
                                    _mm_packs_epi32(h_quads[2], h_quads[3]));
    __m128i h_hi = _mm_packus_epi16(_mm_packs_epi32(h_quads[4], h_quads[5]),
                                    _mm_packs_epi32(h_quads[6], h_quads[7]));
    const int8_t *out_w = model->output_weights;
    __m128i out_sum = _mm_add_epi32(
        _mm_madd_epi16(
            _mm_maddubs_epi16(h_lo, _mm_loadu_si128((const __m128i *)(const void *)(out_w + 0U))),
            ones),
        _mm_madd_epi16(
            _mm_maddubs_epi16(h_hi, _mm_loadu_si128((const __m128i *)(const void *)(out_w + 16U))),
            ones));
    return model->output_bias + hsum_epi32_sse41(out_sum);
}
#endif
#endif /* MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 && MAKHOS_NNUE_FAST_AVX2 */

#if MAKHOS_NNUE_EXTENDED_ISA &&                                                                    \
    (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI || MAKHOS_NNUE_BACKEND_AVX512VNNI)
static MAKHOS_AVX2_TARGET inline __m256i nnue_load_ft16_avx2(const int16_t *p) {
    return _mm256_loadu_si256((const __m256i *)(const void *)p);
}

#if MAKHOS_NNUE_V9
static MAKHOS_AVX2_TARGET inline __m256i nnue_load_pair16_avx2(const int8_t *p) {
    return _mm256_slli_epi16(
        _mm256_cvtepi8_epi16(_mm_loadu_si128((const __m128i *)(const void *)p)), 2);
}
#endif

static MAKHOS_AVX2_TARGET inline __m256i nnue_pairwise_avx2(__m256i a, __m256i b) {
    return _mm256_mulhrs_epi16(_mm256_slli_epi16(a, 4), b);
}

#if MAKHOS_NNUE_BACKEND_AVX512VNNI
static inline __m512i nnue_load_ft32_avx512(const int16_t *p) {
    return _mm512_loadu_si512((const void *)p);
}

#if MAKHOS_NNUE_V9
static inline __m512i nnue_load_pair32_avx512(const int8_t *p) {
    return _mm512_slli_epi16(
        _mm512_cvtepi8_epi16(_mm256_loadu_si256((const __m256i *)(const void *)p)), 2);
}
#endif

static inline __m512i nnue_pairwise_avx512(__m512i a, __m512i b) {
    return _mm512_mulhrs_epi16(_mm512_slli_epi16(a, 4), b);
}
#endif

static MAKHOS_AVX2_TARGET inline int32_t hsum_epi32_avx2(__m256i sums) {
    __m128i total = _mm_add_epi32(_mm256_castsi256_si128(sums), _mm256_extracti128_si256(sums, 1));
    total = _mm_add_epi32(total, _mm_shuffle_epi32(total, 0x4E));
    total = _mm_add_epi32(total, _mm_shuffle_epi32(total, 0xB1));
    return _mm_cvtsi128_si32(total);
}

static MAKHOS_AVX2_TARGET inline __m256i dpbusd_avx2_tier(__m256i acc, __m256i u8_vec,
                                                          __m256i i8_vec, __m256i ones) {
#if MAKHOS_NNUE_BACKEND_AVXVNNI || MAKHOS_NNUE_BACKEND_AVX512VNNI
    (void)ones;
    return _mm256_dpbusd_epi32(acc, u8_vec, i8_vec);
#else
    return _mm256_add_epi32(acc, _mm256_madd_epi16(_mm256_maddubs_epi16(u8_vec, i8_vec), ones));
#endif
}

static MAKHOS_AVX2_TARGET void activate_accumulator_avx2(const int16_t *MAKHOS_NNUE_RESTRICT input,
                                                         int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m256i zero = _mm256_setzero_si256();
    const __m256i maximum = _mm256_set1_epi32(FEATURE_SCALE);
    const __m256i multiplier = _mm256_set1_epi32(ACTIVATION_SCALE);
    const __m256i rounding = _mm256_set1_epi32(FEATURE_SCALE / 2);
    const __m128i zero128 = _mm_setzero_si128();
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 8U) {
        __m128i encoded = _mm_loadu_si128((const __m128i *)(const void *)(input + column));
        __m256i values = _mm256_cvtepi16_epi32(encoded);
        values = _mm256_max_epi32(values, zero);
        values = _mm256_min_epi32(values, maximum);
        values = _mm256_mullo_epi32(values, multiplier);
        values = _mm256_add_epi32(values, rounding);
        values = _mm256_srli_epi32(values, 11);
        __m128i low = _mm256_castsi256_si128(values);
        __m128i high = _mm256_extracti128_si256(values, 1);
        __m128i packed16 = _mm_packs_epi32(low, high);
        __m128i packed8 = _mm_packus_epi16(packed16, zero128);
        _mm_storel_epi64((__m128i *)(void *)(output + column), packed8);
    }
}

static MAKHOS_AVX2_TARGET int32_t dot_u8_s8_avx2(const int8_t *MAKHOS_NNUE_RESTRICT activations,
                                                 const int8_t *MAKHOS_NNUE_RESTRICT weights,
                                                 size_t count) {
    const __m256i ones = _mm256_set1_epi16(1);
    __m256i sums = _mm256_setzero_si256();
    for (size_t column = 0U; column < count; column += 32U) {
        __m256i input = _mm256_loadu_si256((const __m256i *)(const void *)(activations + column));
        __m256i weight = _mm256_loadu_si256((const __m256i *)(const void *)(weights + column));
        sums = dpbusd_avx2_tier(sums, input, weight, ones);
    }
    return hsum_epi32_avx2(sums);
}

#if MAKHOS_NNUE_U2
static MAKHOS_AVX2_TARGET void
activate_accumulator_u2_avx2(const int16_t *MAKHOS_NNUE_RESTRICT input,
                             int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
    for (size_t column = 0U; column < PAIR_WIDTH; column += 32U) {
        __m256i a0 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column));
        __m256i b0 =
            _mm256_loadu_si256((const __m256i *)(const void *)(input + PAIR_WIDTH + column));
        __m256i a1 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column + 16U));
        __m256i b1 =
            _mm256_loadu_si256((const __m256i *)(const void *)(input + PAIR_WIDTH + column + 16U));
        a0 = _mm256_min_epi16(_mm256_max_epi16(a0, zero), max_v);
        b0 = _mm256_min_epi16(_mm256_max_epi16(b0, zero), max_v);
        a1 = _mm256_min_epi16(_mm256_max_epi16(a1, zero), max_v);
        b1 = _mm256_min_epi16(_mm256_max_epi16(b1, zero), max_v);
        __m256i p0 = nnue_pairwise_avx2(a0, b0);
        __m256i p1 = nnue_pairwise_avx2(a1, b1);
        __m256i packed = _mm256_permute4x64_epi64(_mm256_packs_epi16(p0, p1), 0xD8);
        _mm256_storeu_si256((__m256i *)(void *)(output + column), packed);
    }
}

static MAKHOS_AVX2_TARGET int
evaluate_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                               const int16_t *MAKHOS_NNUE_RESTRICT first,
                               const int16_t *MAKHOS_NNUE_RESTRICT second, size_t bucket,
                               int32_t psqt_first, int32_t psqt_second, int32_t *output_sum) {
    int8_t features[HIDDEN_INPUT_WIDTH];
    activate_accumulator_u2_avx2(first, features);
    activate_accumulator_u2_avx2(second, features + PAIR_WIDTH);
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        int32_t sum =
            model->hidden_bias[bucket][row] +
            dot_u8_s8_avx2(features, model->hidden_weights[bucket][row], HIDDEN_INPUT_WIDTH);
        hidden[row] = u2_crelu_l1(sum);
    }
#if MAKHOS_NNUE_V5
    int8_t h1_dual[HIDDEN1_DUAL_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        h1_dual[row] = hidden[row];
        h1_dual[HIDDEN_WIDTH + row] = u4_screlu_from_crelu(hidden[row]);
    }
    int8_t h2[HIDDEN2_WIDTH];
    for (size_t row = 0U; row < HIDDEN2_WIDTH; ++row) {
        int32_t sum = model->l2_bias[bucket][row] +
                      dot_u8_s8_avx2(h1_dual, model->l2_weights[bucket][row], HIDDEN1_DUAL_WIDTH);
        h2[row] = u2_crelu_l1(sum);
    }
    int32_t l2 =
        model->output_bias[bucket] +
        dot_u8_s8_avx2(h1_dual, model->output_weights[bucket] + HIDDEN2_WIDTH, HIDDEN1_DUAL_WIDTH);
    for (size_t row = 0U; row < HIDDEN2_WIDTH; ++row) {
        l2 += (int32_t)model->output_weights[bucket][row] * (int32_t)h2[row];
    }
#else
    int32_t l2 = model->output_bias[bucket] +
                 dot_u8_s8_avx2(hidden, model->output_weights[bucket], HIDDEN_WIDTH);
#if MAKHOS_NNUE_V4
    {
        int8_t screlu_h[HIDDEN_WIDTH];
        for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
            screlu_h[row] = u4_screlu_from_crelu(hidden[row]);
        }
        l2 += dot_u8_s8_avx2(screlu_h, model->output_weights[bucket] + HIDDEN_WIDTH, HIDDEN_WIDTH);
    }
#endif
#endif
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    *output_sum = l2 + psqt_term;
    return 1;
}
#else
static MAKHOS_AVX2_TARGET int
evaluate_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                               const int16_t *MAKHOS_NNUE_RESTRICT first,
                               const int16_t *MAKHOS_NNUE_RESTRICT second, int32_t *output_sum) {
    int8_t features[FEATURE_WIDTH * 2U];
    activate_accumulator_avx2(first, features);
    activate_accumulator_avx2(second, features + FEATURE_WIDTH);
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        int32_t sum = model->hidden_bias[row] +
                      dot_u8_s8_avx2(features, model->hidden_weights[row], FEATURE_WIDTH * 2U);
        hidden[row] = clipped_activation(sum, ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE);
    }
    *output_sum = model->output_bias + dot_u8_s8_avx2(hidden, model->output_weights, HIDDEN_WIDTH);
    return 1;
}
#endif
#endif /* AVX2 / AVXVNNI / AVX512VNNI (dense) */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI && MAKHOS_NNUE_FAST_AVX2 &&         \
    MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1
static uint64_t activate_accumulator_u2_avx512_sparse(const int16_t *MAKHOS_NNUE_RESTRICT input,
                                                      int8_t *MAKHOS_NNUE_RESTRICT output) {
    _Static_assert(PAIR_WIDTH % 64 == 0, "AVX512 sparse activation requires PAIR_WIDTH % 64 == 0");
    const __m512i zero = _mm512_setzero_si512();
    const __m512i max_v = _mm512_set1_epi16(FEATURE_SCALE - 1);
#if !MAKHOS_SPEEDPACK_V3B
    const __m512i perm_idx = _mm512_setr_epi64(0, 2, 4, 6, 1, 3, 5, 7);
#endif
    uint64_t nz_mask = 0U;
    for (size_t column = 0U; column < PAIR_WIDTH; column += 64U) {
        __m512i a0 = _mm512_loadu_si512((const void *)(input + column));
        __m512i b0 = _mm512_loadu_si512((const void *)(input + PAIR_WIDTH + column));
        __m512i a1 = _mm512_loadu_si512((const void *)(input + column + 32U));
        __m512i b1 = _mm512_loadu_si512((const void *)(input + PAIR_WIDTH + column + 32U));
        a0 = _mm512_min_epi16(_mm512_max_epi16(a0, zero), max_v);
        b0 = _mm512_min_epi16(_mm512_max_epi16(b0, zero), max_v);
        a1 = _mm512_min_epi16(_mm512_max_epi16(a1, zero), max_v);
        b1 = _mm512_min_epi16(_mm512_max_epi16(b1, zero), max_v);
        __m512i p0 = nnue_pairwise_avx512(a0, b0);
        __m512i p1 = nnue_pairwise_avx512(a1, b1);
#if MAKHOS_SPEEDPACK_V3B
        __m512i packed = _mm512_packs_epi16(p0, p1);
#else
        __m512i packed = _mm512_permutexvar_epi64(perm_idx, _mm512_packs_epi16(p0, p1));
#endif
        _mm512_storeu_si512((void *)(output + column), packed);
        uint32_t nz = (uint32_t)_mm512_cmpneq_epi32_mask(packed, zero);
        nz_mask |= (uint64_t)nz << (column >> 2U);
    }
    return nz_mask;
}

static inline int32_t
evaluate_sparse_l1_l2_avx512(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                             const int32_t *MAKHOS_NNUE_RESTRICT features_i32, uint64_t lo_nz,
                             uint64_t hi_nz, size_t bucket, int32_t psqt_first,
                             int32_t psqt_second) {
#if MAKHOS_SPEEDPACK_V4_NNUE
    _Static_assert(HIDDEN_WIDTH == 32 && HIDDEN2_WIDTH == 16,
                   "SpeedPackV4 AVX-512VNNI expects H1=32, H2=16");
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    const int32_t *bias = inc_model->hidden_bias[bucket];
    __m512i acc0 = _mm512_load_si512((const void *)(bias + 0U));
    __m512i acc1 = _mm512_load_si512((const void *)(bias + 16U));
    while (lo_nz != 0U && hi_nz != 0U) {
        uint32_t k0 = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        uint32_t k1 = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        __m512i x0 = _mm512_set1_epi32(features_i32[k0]);
        __m512i x1 = _mm512_set1_epi32(features_i32[k1]);
        const int8_t *w0 = &hw_t[k0][0][0];
        const int8_t *w1 = &hw_t[k1][0][0];
        acc0 = _mm512_dpbusd_epi32(acc0, x0, _mm512_load_si512((const void *)(w0 + 0U)));
        acc1 = _mm512_dpbusd_epi32(acc1, x0, _mm512_load_si512((const void *)(w0 + 64U)));
        acc0 = _mm512_dpbusd_epi32(acc0, x1, _mm512_load_si512((const void *)(w1 + 0U)));
        acc1 = _mm512_dpbusd_epi32(acc1, x1, _mm512_load_si512((const void *)(w1 + 64U)));
    }
    while (lo_nz != 0U) {
        uint32_t k = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        __m512i x = _mm512_set1_epi32(features_i32[k]);
        const int8_t *w = &hw_t[k][0][0];
        acc0 = _mm512_dpbusd_epi32(acc0, x, _mm512_load_si512((const void *)(w + 0U)));
        acc1 = _mm512_dpbusd_epi32(acc1, x, _mm512_load_si512((const void *)(w + 64U)));
    }
    while (hi_nz != 0U) {
        uint32_t k = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        __m512i x = _mm512_set1_epi32(features_i32[k]);
        const int8_t *w = &hw_t[k][0][0];
        acc0 = _mm512_dpbusd_epi32(acc0, x, _mm512_load_si512((const void *)(w + 0U)));
        acc1 = _mm512_dpbusd_epi32(acc1, x, _mm512_load_si512((const void *)(w + 64U)));
    }

    const __m512i zero512 = _mm512_setzero_si512();
    const __m512i max_l1 = _mm512_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m512i rnd64 = _mm512_set1_epi32(64);
    acc0 = _mm512_srli_epi32(
        _mm512_add_epi32(_mm512_min_epi32(_mm512_max_epi32(acc0, zero512), max_l1), rnd64), 7);
    acc1 = _mm512_srli_epi32(
        _mm512_add_epi32(_mm512_min_epi32(_mm512_max_epi32(acc1, zero512), max_l1), rnd64), 7);
    __m128i hc_lo = _mm512_cvtepi32_epi8(acc0);
    __m128i hc_hi = _mm512_cvtepi32_epi8(acc1);
    __m256i hidden_vec0 = _mm256_set_m128i(hc_hi, hc_lo);
    __m512i s0 = _mm512_srli_epi32(_mm512_add_epi32(_mm512_mullo_epi32(acc0, acc0), rnd64), 7);
    __m512i s1 = _mm512_srli_epi32(_mm512_add_epi32(_mm512_mullo_epi32(acc1, acc1), rnd64), 7);
    __m128i hs_lo = _mm512_cvtepi32_epi8(s0);
    __m128i hs_hi = _mm512_cvtepi32_epi8(s1);
    __m256i svec0 = _mm256_set_m128i(hs_hi, hs_lo);

    /* Branchless in-register single-ZMM transposed L2 (16 VNNI ops, 0 store-to-load stalls!). */
    __m512i l2_acc = _mm512_load_si512((const void *)inc_model->l2_bias[bucket]);
    const int8_t (*l2_t)[HIDDEN2_WIDTH][4U] = inc_model->l2_weights_t[bucket];
#define V4_AVX512_L2_STEP(HC, HS, LANE, CIDX)                                                      \
    do {                                                                                           \
        __m512i xc_ = _mm512_broadcastd_epi32(                                                     \
            _mm_shuffle_epi32((HC), _MM_SHUFFLE((LANE), (LANE), (LANE), (LANE))));                 \
        __m512i xs_ = _mm512_broadcastd_epi32(                                                     \
            _mm_shuffle_epi32((HS), _MM_SHUFFLE((LANE), (LANE), (LANE), (LANE))));                 \
        l2_acc = _mm512_dpbusd_epi32(l2_acc, xc_,                                                  \
                                     _mm512_load_si512((const void *)&l2_t[(CIDX)][0][0]));        \
        l2_acc = _mm512_dpbusd_epi32(l2_acc, xs_,                                                  \
                                     _mm512_load_si512((const void *)&l2_t[8U + (CIDX)][0][0]));   \
    } while (0)
    V4_AVX512_L2_STEP(hc_lo, hs_lo, 0, 0U);
    V4_AVX512_L2_STEP(hc_lo, hs_lo, 1, 1U);
    V4_AVX512_L2_STEP(hc_lo, hs_lo, 2, 2U);
    V4_AVX512_L2_STEP(hc_lo, hs_lo, 3, 3U);
    V4_AVX512_L2_STEP(hc_hi, hs_hi, 0, 4U);
    V4_AVX512_L2_STEP(hc_hi, hs_hi, 1, 5U);
    V4_AVX512_L2_STEP(hc_hi, hs_hi, 2, 6U);
    V4_AVX512_L2_STEP(hc_hi, hs_hi, 3, 7U);
#undef V4_AVX512_L2_STEP
    l2_acc = _mm512_srli_epi32(
        _mm512_add_epi32(_mm512_min_epi32(_mm512_max_epi32(l2_acc, zero512), max_l1), rnd64), 7);
    __m128i h2_vec = _mm512_cvtepi32_epi8(l2_acc);
    const int8_t *ow = inc_model->output_weights_perm[bucket];
    __m128i h2_sum = _mm_dpbusd_epi32(_mm_setzero_si128(), h2_vec,
                                      _mm_load_si128((const __m128i *)(const void *)(ow + 0U)));
    __m256i out_sum = _mm256_dpbusd_epi32(
        _mm256_zextsi128_si256(h2_sum), hidden_vec0,
        _mm256_loadu_si256((const __m256i *)(const void *)(ow + HIDDEN2_WIDTH)));
    out_sum = _mm256_dpbusd_epi32(
        out_sum, svec0,
        _mm256_loadu_si256((const __m256i *)(const void *)(ow + HIDDEN2_WIDTH + HIDDEN_WIDTH)));
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return inc_model->output_bias[bucket] + hsum_epi32_avx2(out_sum) + psqt_term;
#else
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    const int32_t *bias = model->hidden_bias[bucket];
    __m512i acc0 = _mm512_loadu_si512((const void *)(bias + 0U));
    __m512i acc1 = _mm512_loadu_si512((const void *)(bias + 16U));
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
    __m512i acc2 = _mm512_loadu_si512((const void *)(bias + 32U));
    __m512i acc3 = _mm512_loadu_si512((const void *)(bias + 48U));
#endif

    while (lo_nz != 0U && hi_nz != 0U) {
        uint32_t k0 = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        uint32_t k1 = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        __m512i x0 = _mm512_set1_epi32(features_i32[k0]);
        __m512i x1 = _mm512_set1_epi32(features_i32[k1]);
        const int8_t *w0 = &hw_t[k0][0][0];
        const int8_t *w1 = &hw_t[k1][0][0];
        acc0 = _mm512_dpbusd_epi32(acc0, x0, _mm512_loadu_si512((const void *)(w0 + 0U)));
        acc1 = _mm512_dpbusd_epi32(acc1, x0, _mm512_loadu_si512((const void *)(w0 + 64U)));
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
        acc2 = _mm512_dpbusd_epi32(acc2, x0, _mm512_loadu_si512((const void *)(w0 + 128U)));
        acc3 = _mm512_dpbusd_epi32(acc3, x0, _mm512_loadu_si512((const void *)(w0 + 192U)));
#endif
        acc0 = _mm512_dpbusd_epi32(acc0, x1, _mm512_loadu_si512((const void *)(w1 + 0U)));
        acc1 = _mm512_dpbusd_epi32(acc1, x1, _mm512_loadu_si512((const void *)(w1 + 64U)));
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
        acc2 = _mm512_dpbusd_epi32(acc2, x1, _mm512_loadu_si512((const void *)(w1 + 128U)));
        acc3 = _mm512_dpbusd_epi32(acc3, x1, _mm512_loadu_si512((const void *)(w1 + 192U)));
#endif
    }
    while (lo_nz != 0U) {
        uint32_t k = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        __m512i x = _mm512_set1_epi32(features_i32[k]);
        const int8_t *w = &hw_t[k][0][0];
        acc0 = _mm512_dpbusd_epi32(acc0, x, _mm512_loadu_si512((const void *)(w + 0U)));
        acc1 = _mm512_dpbusd_epi32(acc1, x, _mm512_loadu_si512((const void *)(w + 64U)));
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
        acc2 = _mm512_dpbusd_epi32(acc2, x, _mm512_loadu_si512((const void *)(w + 128U)));
        acc3 = _mm512_dpbusd_epi32(acc3, x, _mm512_loadu_si512((const void *)(w + 192U)));
#endif
    }
    while (hi_nz != 0U) {
        uint32_t k = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        __m512i x = _mm512_set1_epi32(features_i32[k]);
        const int8_t *w = &hw_t[k][0][0];
        acc0 = _mm512_dpbusd_epi32(acc0, x, _mm512_loadu_si512((const void *)(w + 0U)));
        acc1 = _mm512_dpbusd_epi32(acc1, x, _mm512_loadu_si512((const void *)(w + 64U)));
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
        acc2 = _mm512_dpbusd_epi32(acc2, x, _mm512_loadu_si512((const void *)(w + 128U)));
        acc3 = _mm512_dpbusd_epi32(acc3, x, _mm512_loadu_si512((const void *)(w + 192U)));
#endif
    }

    const __m512i zero512 = _mm512_setzero_si512();
    const __m512i max_l1 = _mm512_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m512i rnd64 = _mm512_set1_epi32(64);
    acc0 = _mm512_srli_epi32(
        _mm512_add_epi32(_mm512_min_epi32(_mm512_max_epi32(acc0, zero512), max_l1), rnd64), 7);
    acc1 = _mm512_srli_epi32(
        _mm512_add_epi32(_mm512_min_epi32(_mm512_max_epi32(acc1, zero512), max_l1), rnd64), 7);
    __m128i lo16 = _mm512_cvtepi32_epi8(acc0);
    __m128i hi16 = _mm512_cvtepi32_epi8(acc1);
    __m256i hidden_vec0 = _mm256_set_m128i(hi16, lo16);
#if MAKHOS_NNUE_V5
    __m512i s0 = _mm512_srli_epi32(_mm512_add_epi32(_mm512_mullo_epi32(acc0, acc0), rnd64), 7);
    __m512i s1 = _mm512_srli_epi32(_mm512_add_epi32(_mm512_mullo_epi32(acc1, acc1), rnd64), 7);
    __m256i svec0 = _mm256_set_m128i(_mm512_cvtepi32_epi8(s1), _mm512_cvtepi32_epi8(s0));
    __m512i h1_dual512 = _mm512_inserti64x4(_mm512_castsi256_si512(hidden_vec0), svec0, 1);
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l2 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m128i rnd64_128 = _mm_set1_epi32(64);
    __m128i h2_q[HIDDEN2_WIDTH / 4U];
    for (size_t g = 0U; g < HIDDEN2_WIDTH / 4U; ++g) {
        const size_t r = g * 4U;
        __m512i d0 = _mm512_dpbusd_epi32(
            zero512, h1_dual512,
            _mm512_loadu_si512((const void *)model->l2_weights[bucket][r + 0U]));
        __m512i d1 = _mm512_dpbusd_epi32(
            zero512, h1_dual512,
            _mm512_loadu_si512((const void *)model->l2_weights[bucket][r + 1U]));
        __m512i d2 = _mm512_dpbusd_epi32(
            zero512, h1_dual512,
            _mm512_loadu_si512((const void *)model->l2_weights[bucket][r + 2U]));
        __m512i d3 = _mm512_dpbusd_epi32(
            zero512, h1_dual512,
            _mm512_loadu_si512((const void *)model->l2_weights[bucket][r + 3U]));
        __m256i a0 = _mm256_add_epi32(_mm512_castsi512_si256(d0), _mm512_extracti64x4_epi64(d0, 1));
        __m256i a1 = _mm256_add_epi32(_mm512_castsi512_si256(d1), _mm512_extracti64x4_epi64(d1, 1));
        __m256i a2 = _mm256_add_epi32(_mm512_castsi512_si256(d2), _mm512_extracti64x4_epi64(d2, 1));
        __m256i a3 = _mm256_add_epi32(_mm512_castsi512_si256(d3), _mm512_extracti64x4_epi64(d3, 1));
        __m256i s0123 = _mm256_hadd_epi32(_mm256_hadd_epi32(a0, a1), _mm256_hadd_epi32(a2, a3));
        __m128i sum4 =
            _mm_add_epi32(_mm256_castsi256_si128(s0123), _mm256_extracti128_si256(s0123, 1));
        sum4 = _mm_add_epi32(
            sum4, _mm_loadu_si128((const __m128i *)(const void *)(model->l2_bias[bucket] + r)));
        sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l2);
        h2_q[g] = _mm_srli_epi32(_mm_add_epi32(sum4, rnd64_128), 7);
    }
    __m128i h2_vec =
        _mm_packus_epi16(_mm_packs_epi32(h2_q[0], h2_q[1]), _mm_packs_epi32(h2_q[2], h2_q[3]));
    const int8_t *ow = model->output_weights[bucket];
    __m256i out_sum = _mm256_dpbusd_epi32(
        _mm256_setzero_si256(), _mm256_set_m128i(zero128, h2_vec),
        _mm256_set_m128i(zero128, _mm_loadu_si128((const __m128i *)(const void *)(ow + 0U))));
    out_sum = _mm256_dpbusd_epi32(
        out_sum, hidden_vec0,
        _mm256_loadu_si256((const __m256i *)(const void *)(ow + HIDDEN2_WIDTH)));
    out_sum = _mm256_dpbusd_epi32(
        out_sum, svec0,
        _mm256_loadu_si256((const __m256i *)(const void *)(ow + HIDDEN2_WIDTH + HIDDEN_WIDTH)));
#else
    __m256i out_w0 =
        _mm256_loadu_si256((const __m256i *)(const void *)(model->output_weights[bucket] + 0U));
    __m256i out_sum = _mm256_dpbusd_epi32(_mm256_setzero_si256(), hidden_vec0, out_w0);
#if MAKHOS_NNUE_V4
    {
        __m512i s0 = _mm512_srli_epi32(_mm512_add_epi32(_mm512_mullo_epi32(acc0, acc0), rnd64), 7);
        __m512i s1 = _mm512_srli_epi32(_mm512_add_epi32(_mm512_mullo_epi32(acc1, acc1), rnd64), 7);
        __m256i svec0 = _mm256_set_m128i(_mm512_cvtepi32_epi8(s1), _mm512_cvtepi32_epi8(s0));
        __m256i sw0 = _mm256_loadu_si256(
            (const __m256i *)(const void *)(model->output_weights[bucket] + HIDDEN_WIDTH + 0U));
        out_sum = _mm256_dpbusd_epi32(out_sum, svec0, sw0);
    }
#endif
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
    acc2 = _mm512_srli_epi32(
        _mm512_add_epi32(_mm512_min_epi32(_mm512_max_epi32(acc2, zero512), max_l1), rnd64), 7);
    acc3 = _mm512_srli_epi32(
        _mm512_add_epi32(_mm512_min_epi32(_mm512_max_epi32(acc3, zero512), max_l1), rnd64), 7);
    __m128i lo16_b = _mm512_cvtepi32_epi8(acc2);
    __m128i hi16_b = _mm512_cvtepi32_epi8(acc3);
    __m256i hidden_vec1 = _mm256_set_m128i(hi16_b, lo16_b);
    __m256i out_w1 =
        _mm256_loadu_si256((const __m256i *)(const void *)(model->output_weights[bucket] + 32U));
    out_sum = _mm256_dpbusd_epi32(out_sum, hidden_vec1, out_w1);
#if MAKHOS_NNUE_V4
    {
        __m512i s2 = _mm512_srli_epi32(_mm512_add_epi32(_mm512_mullo_epi32(acc2, acc2), rnd64), 7);
        __m512i s3 = _mm512_srli_epi32(_mm512_add_epi32(_mm512_mullo_epi32(acc3, acc3), rnd64), 7);
        __m256i svec1 = _mm256_set_m128i(_mm512_cvtepi32_epi8(s3), _mm512_cvtepi32_epi8(s2));
        __m256i sw1 = _mm256_loadu_si256(
            (const __m256i *)(const void *)(model->output_weights[bucket] + HIDDEN_WIDTH + 32U));
        out_sum = _mm256_dpbusd_epi32(out_sum, svec1, sw1);
    }
#endif
#endif
#endif
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return model->output_bias[bucket] + hsum_epi32_avx2(out_sum) + psqt_term;
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
}

static int32_t evaluate_accumulator_sums_sparse_avx2(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT first, const int16_t *MAKHOS_NNUE_RESTRICT second,
    size_t bucket, int32_t psqt_first, int32_t psqt_second) {
    _Static_assert(PAIR_CHUNKS <= 64,
                   "sparse L1 expects <= 64 4-byte chunks per perspective (FEATURE_WIDTH <= 512)");
    union {
        _Alignas(64) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    uint64_t lo_nz = activate_accumulator_u2_avx512_sparse(first, features.i8);
    uint64_t hi_nz = activate_accumulator_u2_avx512_sparse(second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_avx512(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                        psqt_second);
}

#if MAKHOS_SPEEDPACK_V3B
#define MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL 1
#if MAKHOS_SPEEDPACK_V4_NNUE
#if defined(__clang__) || defined(__GNUC__)
static __attribute__((always_inline)) inline uint64_t activate_leaf_delta_u2_avx512_sparse_v4(
#else
static inline uint64_t activate_leaf_delta_u2_avx512_sparse_v4(
#endif
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent, const uint16_t *MAKHOS_NNUE_RESTRICT removed,
    uint32_t rem_base_end, uint32_t removed_count, const uint16_t *MAKHOS_NNUE_RESTRICT added,
    uint32_t add_base_end, uint32_t added_count, size_t bucket,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m512i zero = _mm512_setzero_si512();
    const __m512i max_v = _mm512_set1_epi16(FEATURE_SCALE - 1);
    int32_t psqt_val = *psqt_io;
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < rem_base_end; ++i) {
        psqt_val -= inc_model->psqt_weights[removed[i]][bucket];
    }
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < add_base_end; ++i) {
        psqt_val += inc_model->psqt_weights[added[i]][bucket];
    }
    uint64_t nz_mask = 0U;
    for (size_t base = 0U; base < PAIR_WIDTH; base += 64U) {
        __m512i a0 = _mm512_loadu_si512((const void *)(parent + base + 0U));
        __m512i a1 = _mm512_loadu_si512((const void *)(parent + base + 32U));
        __m512i b0 = _mm512_loadu_si512((const void *)(parent + PAIR_WIDTH + base + 0U));
        __m512i b1 = _mm512_loadu_si512((const void *)(parent + PAIR_WIDTH + base + 32U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]];
            a0 = _mm512_sub_epi16(a0, _mm512_load_si512((const void *)(w + base + 0U)));
            a1 = _mm512_sub_epi16(a1, _mm512_load_si512((const void *)(w + base + 32U)));
            b0 =
                _mm512_sub_epi16(b0, _mm512_load_si512((const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm512_sub_epi16(b1,
                                  _mm512_load_si512((const void *)(w + PAIR_WIDTH + base + 32U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]];
            a0 = _mm512_add_epi16(a0, _mm512_load_si512((const void *)(w + base + 0U)));
            a1 = _mm512_add_epi16(a1, _mm512_load_si512((const void *)(w + base + 32U)));
            b0 =
                _mm512_add_epi16(b0, _mm512_load_si512((const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm512_add_epi16(b1,
                                  _mm512_load_si512((const void *)(w + PAIR_WIDTH + base + 32U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS];
            a0 = _mm512_sub_epi16(a0, nnue_load_pair32_avx512(w + base + 0U));
            a1 = _mm512_sub_epi16(a1, nnue_load_pair32_avx512(w + base + 32U));
            b0 = _mm512_sub_epi16(b0, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 0U));
            b1 = _mm512_sub_epi16(b1, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 32U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS];
            a0 = _mm512_add_epi16(a0, nnue_load_pair32_avx512(w + base + 0U));
            a1 = _mm512_add_epi16(a1, nnue_load_pair32_avx512(w + base + 32U));
            b0 = _mm512_add_epi16(b0, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 0U));
            b1 = _mm512_add_epi16(b1, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 32U));
        }
        a0 = _mm512_min_epi16(_mm512_max_epi16(a0, zero), max_v);
        b0 = _mm512_min_epi16(_mm512_max_epi16(b0, zero), max_v);
        a1 = _mm512_min_epi16(_mm512_max_epi16(a1, zero), max_v);
        b1 = _mm512_min_epi16(_mm512_max_epi16(b1, zero), max_v);
        __m512i pk0 =
            _mm512_packs_epi16(nnue_pairwise_avx512(a0, b0), nnue_pairwise_avx512(a1, b1));
        _mm512_store_si512((void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm512_cmpneq_epi32_mask(pk0, zero) << (base >> 2U);
    }
    *psqt_io = psqt_val;
    return nz_mask;
}

static int32_t evaluate_leaf_delta_fast_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_base_first, uint32_t rc_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_base_first, uint32_t ac_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_base_second, uint32_t rc_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_base_second, uint32_t ac_second,
    size_t bucket, int32_t parent_psqt_first, int32_t parent_psqt_second) {
    union {
        _Alignas(64) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    uint64_t lo_nz = activate_leaf_delta_u2_avx512_sparse_v4(
        inc_model, parent_first, rem_first, rc_base_first, rc_first, add_first, ac_base_first,
        ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_avx512_sparse_v4(
        inc_model, parent_second, rem_second, rc_base_second, rc_second, add_second, ac_base_second,
        ac_second, bucket, &psqt_second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_avx512(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                        psqt_second);
}

static int32_t
evaluate_leaf_delta_fast_avx2(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second,
                              size_t bucket, int32_t parent_psqt_first,
                              int32_t parent_psqt_second) {
    return evaluate_leaf_delta_fast_v4(inc_model, parent_first, parent_second, rem_first,
                                       v4_scan_base_end(rem_first, rc_first), rc_first, add_first,
                                       v4_scan_base_end(add_first, ac_first), ac_first, rem_second,
                                       v4_scan_base_end(rem_second, rc_second), rc_second,
                                       add_second, v4_scan_base_end(add_second, ac_second),
                                       ac_second, bucket, parent_psqt_first, parent_psqt_second);
}
#else
#if defined(__clang__) || defined(__GNUC__)
static __attribute__((always_inline)) inline uint64_t activate_leaf_delta_u2_avx512_sparse(
#else
static inline uint64_t activate_leaf_delta_u2_avx512_sparse(
#endif
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT parent,
    const uint16_t *MAKHOS_NNUE_RESTRICT removed, uint32_t removed_count,
    const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t added_count, size_t bucket,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m512i zero = _mm512_setzero_si512();
    const __m512i max_v = _mm512_set1_epi16(FEATURE_SCALE - 1);
    int32_t psqt_val = *psqt_io;
    uint64_t nz_mask = 0U;
#if ((MAKHOS_NNUE_FEATURE_WIDTH / 2) % 128) == 0
    for (size_t base = 0U; base < PAIR_WIDTH; base += 128U) {
        __m512i a0 = _mm512_loadu_si512((const void *)(parent + base + 0U));
        __m512i a1 = _mm512_loadu_si512((const void *)(parent + base + 32U));
        __m512i a2 = _mm512_loadu_si512((const void *)(parent + base + 64U));
        __m512i a3 = _mm512_loadu_si512((const void *)(parent + base + 96U));
        __m512i b0 = _mm512_loadu_si512((const void *)(parent + PAIR_WIDTH + base + 0U));
        __m512i b1 = _mm512_loadu_si512((const void *)(parent + PAIR_WIDTH + base + 32U));
        __m512i b2 = _mm512_loadu_si512((const void *)(parent + PAIR_WIDTH + base + 64U));
        __m512i b3 = _mm512_loadu_si512((const void *)(parent + PAIR_WIDTH + base + 96U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < removed_count; ++i) {
            const uint16_t f = removed[i];
            if (base == 0U && f < PSQT_DIMS) psqt_val -= model->psqt_weights[f][bucket];
#if MAKHOS_NNUE_V9
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = _mm512_sub_epi16(a0, _mm512_loadu_si512((const void *)(w + base + 0U)));
                a1 = _mm512_sub_epi16(a1, _mm512_loadu_si512((const void *)(w + base + 32U)));
                a2 = _mm512_sub_epi16(a2, _mm512_loadu_si512((const void *)(w + base + 64U)));
                a3 = _mm512_sub_epi16(a3, _mm512_loadu_si512((const void *)(w + base + 96U)));
                b0 = _mm512_sub_epi16(
                    b0, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 0U)));
                b1 = _mm512_sub_epi16(
                    b1, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 32U)));
                b2 = _mm512_sub_epi16(
                    b2, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 64U)));
                b3 = _mm512_sub_epi16(
                    b3, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 96U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = _mm512_sub_epi16(a0, nnue_load_pair32_avx512(w + base + 0U));
                a1 = _mm512_sub_epi16(a1, nnue_load_pair32_avx512(w + base + 32U));
                a2 = _mm512_sub_epi16(a2, nnue_load_pair32_avx512(w + base + 64U));
                a3 = _mm512_sub_epi16(a3, nnue_load_pair32_avx512(w + base + 96U));
                b0 = _mm512_sub_epi16(b0, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 0U));
                b1 = _mm512_sub_epi16(b1, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 32U));
                b2 = _mm512_sub_epi16(b2, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 64U));
                b3 = _mm512_sub_epi16(b3, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 96U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[f];
            a0 = _mm512_sub_epi16(a0, nnue_load_ft32_avx512(w + base + 0U));
            a1 = _mm512_sub_epi16(a1, nnue_load_ft32_avx512(w + base + 32U));
            a2 = _mm512_sub_epi16(a2, nnue_load_ft32_avx512(w + base + 64U));
            a3 = _mm512_sub_epi16(a3, nnue_load_ft32_avx512(w + base + 96U));
            b0 = _mm512_sub_epi16(b0, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 0U));
            b1 = _mm512_sub_epi16(b1, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 32U));
            b2 = _mm512_sub_epi16(b2, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 64U));
            b3 = _mm512_sub_epi16(b3, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 96U));
#endif
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < added_count; ++i) {
            const uint16_t f = added[i];
            if (base == 0U && f < PSQT_DIMS) psqt_val += model->psqt_weights[f][bucket];
#if MAKHOS_NNUE_V9
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = _mm512_add_epi16(a0, _mm512_loadu_si512((const void *)(w + base + 0U)));
                a1 = _mm512_add_epi16(a1, _mm512_loadu_si512((const void *)(w + base + 32U)));
                a2 = _mm512_add_epi16(a2, _mm512_loadu_si512((const void *)(w + base + 64U)));
                a3 = _mm512_add_epi16(a3, _mm512_loadu_si512((const void *)(w + base + 96U)));
                b0 = _mm512_add_epi16(
                    b0, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 0U)));
                b1 = _mm512_add_epi16(
                    b1, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 32U)));
                b2 = _mm512_add_epi16(
                    b2, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 64U)));
                b3 = _mm512_add_epi16(
                    b3, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 96U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = _mm512_add_epi16(a0, nnue_load_pair32_avx512(w + base + 0U));
                a1 = _mm512_add_epi16(a1, nnue_load_pair32_avx512(w + base + 32U));
                a2 = _mm512_add_epi16(a2, nnue_load_pair32_avx512(w + base + 64U));
                a3 = _mm512_add_epi16(a3, nnue_load_pair32_avx512(w + base + 96U));
                b0 = _mm512_add_epi16(b0, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 0U));
                b1 = _mm512_add_epi16(b1, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 32U));
                b2 = _mm512_add_epi16(b2, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 64U));
                b3 = _mm512_add_epi16(b3, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 96U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[f];
            a0 = _mm512_add_epi16(a0, nnue_load_ft32_avx512(w + base + 0U));
            a1 = _mm512_add_epi16(a1, nnue_load_ft32_avx512(w + base + 32U));
            a2 = _mm512_add_epi16(a2, nnue_load_ft32_avx512(w + base + 64U));
            a3 = _mm512_add_epi16(a3, nnue_load_ft32_avx512(w + base + 96U));
            b0 = _mm512_add_epi16(b0, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 0U));
            b1 = _mm512_add_epi16(b1, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 32U));
            b2 = _mm512_add_epi16(b2, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 64U));
            b3 = _mm512_add_epi16(b3, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 96U));
#endif
        }
        a0 = _mm512_min_epi16(_mm512_max_epi16(a0, zero), max_v);
        b0 = _mm512_min_epi16(_mm512_max_epi16(b0, zero), max_v);
        a1 = _mm512_min_epi16(_mm512_max_epi16(a1, zero), max_v);
        b1 = _mm512_min_epi16(_mm512_max_epi16(b1, zero), max_v);
        __m512i pk0 =
            _mm512_packs_epi16(nnue_pairwise_avx512(a0, b0), nnue_pairwise_avx512(a1, b1));
        _mm512_store_si512((void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm512_cmpneq_epi32_mask(pk0, zero) << (base >> 2U);

        a2 = _mm512_min_epi16(_mm512_max_epi16(a2, zero), max_v);
        b2 = _mm512_min_epi16(_mm512_max_epi16(b2, zero), max_v);
        a3 = _mm512_min_epi16(_mm512_max_epi16(a3, zero), max_v);
        b3 = _mm512_min_epi16(_mm512_max_epi16(b3, zero), max_v);
        __m512i pk1 =
            _mm512_packs_epi16(nnue_pairwise_avx512(a2, b2), nnue_pairwise_avx512(a3, b3));
        _mm512_store_si512((void *)(output + base + 64U), pk1);
        nz_mask |= (uint64_t)(uint32_t)_mm512_cmpneq_epi32_mask(pk1, zero) << ((base + 64U) >> 2U);
    }
#else
    for (size_t base = 0U; base < PAIR_WIDTH; base += 64U) {
        __m512i a0 = _mm512_loadu_si512((const void *)(parent + base + 0U));
        __m512i a1 = _mm512_loadu_si512((const void *)(parent + base + 32U));
        __m512i b0 = _mm512_loadu_si512((const void *)(parent + PAIR_WIDTH + base + 0U));
        __m512i b1 = _mm512_loadu_si512((const void *)(parent + PAIR_WIDTH + base + 32U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < removed_count; ++i) {
            const uint16_t f = removed[i];
            if (base == 0U && f < PSQT_DIMS) psqt_val -= model->psqt_weights[f][bucket];
#if MAKHOS_NNUE_V9
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = _mm512_sub_epi16(a0, _mm512_loadu_si512((const void *)(w + base + 0U)));
                a1 = _mm512_sub_epi16(a1, _mm512_loadu_si512((const void *)(w + base + 32U)));
                b0 = _mm512_sub_epi16(
                    b0, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 0U)));
                b1 = _mm512_sub_epi16(
                    b1, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 32U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = _mm512_sub_epi16(a0, nnue_load_pair32_avx512(w + base + 0U));
                a1 = _mm512_sub_epi16(a1, nnue_load_pair32_avx512(w + base + 32U));
                b0 = _mm512_sub_epi16(b0, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 0U));
                b1 = _mm512_sub_epi16(b1, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 32U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[f];
            a0 = _mm512_sub_epi16(a0, nnue_load_ft32_avx512(w + base + 0U));
            a1 = _mm512_sub_epi16(a1, nnue_load_ft32_avx512(w + base + 32U));
            b0 = _mm512_sub_epi16(b0, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 0U));
            b1 = _mm512_sub_epi16(b1, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 32U));
#endif
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < added_count; ++i) {
            const uint16_t f = added[i];
            if (base == 0U && f < PSQT_DIMS) psqt_val += model->psqt_weights[f][bucket];
#if MAKHOS_NNUE_V9
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = _mm512_add_epi16(a0, _mm512_loadu_si512((const void *)(w + base + 0U)));
                a1 = _mm512_add_epi16(a1, _mm512_loadu_si512((const void *)(w + base + 32U)));
                b0 = _mm512_add_epi16(
                    b0, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 0U)));
                b1 = _mm512_add_epi16(
                    b1, _mm512_loadu_si512((const void *)(w + PAIR_WIDTH + base + 32U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = _mm512_add_epi16(a0, nnue_load_pair32_avx512(w + base + 0U));
                a1 = _mm512_add_epi16(a1, nnue_load_pair32_avx512(w + base + 32U));
                b0 = _mm512_add_epi16(b0, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 0U));
                b1 = _mm512_add_epi16(b1, nnue_load_pair32_avx512(w + PAIR_WIDTH + base + 32U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[f];
            a0 = _mm512_add_epi16(a0, nnue_load_ft32_avx512(w + base + 0U));
            a1 = _mm512_add_epi16(a1, nnue_load_ft32_avx512(w + base + 32U));
            b0 = _mm512_add_epi16(b0, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 0U));
            b1 = _mm512_add_epi16(b1, nnue_load_ft32_avx512(w + PAIR_WIDTH + base + 32U));
#endif
        }
        a0 = _mm512_min_epi16(_mm512_max_epi16(a0, zero), max_v);
        b0 = _mm512_min_epi16(_mm512_max_epi16(b0, zero), max_v);
        a1 = _mm512_min_epi16(_mm512_max_epi16(a1, zero), max_v);
        b1 = _mm512_min_epi16(_mm512_max_epi16(b1, zero), max_v);
        __m512i pk0 =
            _mm512_packs_epi16(nnue_pairwise_avx512(a0, b0), nnue_pairwise_avx512(a1, b1));
        _mm512_store_si512((void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm512_cmpneq_epi32_mask(pk0, zero) << (base >> 2U);
    }
#endif
    *psqt_io = psqt_val;
    return nz_mask;
}

static int32_t
evaluate_leaf_delta_fast_avx2(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
                              const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
                              const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
                              const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second,
                              size_t bucket, int32_t parent_psqt_first,
                              int32_t parent_psqt_second) {
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    union {
        _Alignas(64) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    uint64_t lo_nz =
        activate_leaf_delta_u2_avx512_sparse(model, parent_first, rem_first, rc_first, add_first,
                                             ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_avx512_sparse(model, parent_second, rem_second,
                                                          rc_second, add_second, ac_second, bucket,
                                                          &psqt_second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_avx512(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                        psqt_second);
}
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
#endif
#endif /* AVX512VNNI sparse */

#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI) &&       \
    MAKHOS_NNUE_FAST_AVX2 && MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1
static MAKHOS_AVX2_TARGET
    uint64_t activate_accumulator_u2_avx2_sparse(const int16_t *MAKHOS_NNUE_RESTRICT input,
                                                 int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
    uint64_t nz_mask = 0U;
    for (size_t column = 0U; column < PAIR_WIDTH; column += 32U) {
        __m256i a0 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column));
        __m256i b0 =
            _mm256_loadu_si256((const __m256i *)(const void *)(input + PAIR_WIDTH + column));
        __m256i a1 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column + 16U));
        __m256i b1 =
            _mm256_loadu_si256((const __m256i *)(const void *)(input + PAIR_WIDTH + column + 16U));
        a0 = _mm256_min_epi16(_mm256_max_epi16(a0, zero), max_v);
        b0 = _mm256_min_epi16(_mm256_max_epi16(b0, zero), max_v);
        a1 = _mm256_min_epi16(_mm256_max_epi16(a1, zero), max_v);
        b1 = _mm256_min_epi16(_mm256_max_epi16(b1, zero), max_v);
        __m256i p0 = nnue_pairwise_avx2(a0, b0);
        __m256i p1 = nnue_pairwise_avx2(a1, b1);
#if MAKHOS_SPEEDPACK_V3B
        __m256i packed = _mm256_packs_epi16(p0, p1);
#else
        __m256i packed = _mm256_permute4x64_epi64(_mm256_packs_epi16(p0, p1), 0xD8);
#endif
        _mm256_storeu_si256((__m256i *)(void *)(output + column), packed);
        uint32_t nz =
            (uint32_t)_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpgt_epi32(packed, zero)));
        nz_mask |= (uint64_t)nz << (column >> 2U);
    }
    return nz_mask;
}

static MAKHOS_AVX2_TARGET inline int32_t
evaluate_sparse_l1_l2_avx2(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                           const int32_t *MAKHOS_NNUE_RESTRICT features_i32, uint64_t lo_nz,
                           uint64_t hi_nz, size_t bucket, int32_t psqt_first, int32_t psqt_second) {
#if MAKHOS_SPEEDPACK_V4_NNUE
    _Static_assert(HIDDEN_WIDTH == 32 && HIDDEN2_WIDTH == 16,
                   "SpeedPackV4 AVX2 expects H1=32, H2=16");
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    const __m256i ones = _mm256_set1_epi16(1);
    const int32_t *bias = inc_model->hidden_bias[bucket];
    __m256i acc0 = _mm256_load_si256((const __m256i *)(const void *)(bias + 0U));
    __m256i acc1 = _mm256_load_si256((const __m256i *)(const void *)(bias + 8U));
    __m256i acc2 = _mm256_load_si256((const __m256i *)(const void *)(bias + 16U));
    __m256i acc3 = _mm256_load_si256((const __m256i *)(const void *)(bias + 24U));

    while (lo_nz != 0U && hi_nz != 0U) {
        uint32_t k0 = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        uint32_t k1 = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        __m256i x0 = _mm256_set1_epi32(features_i32[k0]);
        __m256i x1 = _mm256_set1_epi32(features_i32[k1]);
        const int8_t *w0 = &hw_t[k0][0][0];
        const int8_t *w1 = &hw_t[k1][0][0];
        acc0 = dpbusd_avx2_tier(acc0, x0,
                                _mm256_load_si256((const __m256i *)(const void *)(w0 + 0U)), ones);
        acc1 = dpbusd_avx2_tier(acc1, x0,
                                _mm256_load_si256((const __m256i *)(const void *)(w0 + 32U)), ones);
        acc2 = dpbusd_avx2_tier(acc2, x0,
                                _mm256_load_si256((const __m256i *)(const void *)(w0 + 64U)), ones);
        acc3 = dpbusd_avx2_tier(acc3, x0,
                                _mm256_load_si256((const __m256i *)(const void *)(w0 + 96U)), ones);
        acc0 = dpbusd_avx2_tier(acc0, x1,
                                _mm256_load_si256((const __m256i *)(const void *)(w1 + 0U)), ones);
        acc1 = dpbusd_avx2_tier(acc1, x1,
                                _mm256_load_si256((const __m256i *)(const void *)(w1 + 32U)), ones);
        acc2 = dpbusd_avx2_tier(acc2, x1,
                                _mm256_load_si256((const __m256i *)(const void *)(w1 + 64U)), ones);
        acc3 = dpbusd_avx2_tier(acc3, x1,
                                _mm256_load_si256((const __m256i *)(const void *)(w1 + 96U)), ones);
    }
    while (lo_nz != 0U) {
        uint32_t k = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        __m256i x = _mm256_set1_epi32(features_i32[k]);
        const int8_t *w = &hw_t[k][0][0];
        acc0 = dpbusd_avx2_tier(acc0, x, _mm256_load_si256((const __m256i *)(const void *)(w + 0U)),
                                ones);
        acc1 = dpbusd_avx2_tier(acc1, x,
                                _mm256_load_si256((const __m256i *)(const void *)(w + 32U)), ones);
        acc2 = dpbusd_avx2_tier(acc2, x,
                                _mm256_load_si256((const __m256i *)(const void *)(w + 64U)), ones);
        acc3 = dpbusd_avx2_tier(acc3, x,
                                _mm256_load_si256((const __m256i *)(const void *)(w + 96U)), ones);
    }
    while (hi_nz != 0U) {
        uint32_t k = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        __m256i x = _mm256_set1_epi32(features_i32[k]);
        const int8_t *w = &hw_t[k][0][0];
        acc0 = dpbusd_avx2_tier(acc0, x, _mm256_load_si256((const __m256i *)(const void *)(w + 0U)),
                                ones);
        acc1 = dpbusd_avx2_tier(acc1, x,
                                _mm256_load_si256((const __m256i *)(const void *)(w + 32U)), ones);
        acc2 = dpbusd_avx2_tier(acc2, x,
                                _mm256_load_si256((const __m256i *)(const void *)(w + 64U)), ones);
        acc3 = dpbusd_avx2_tier(acc3, x,
                                _mm256_load_si256((const __m256i *)(const void *)(w + 96U)), ones);
    }

    __m256i hidden_vec0, svec0;
    {
        const __m256i zero256 = _mm256_setzero_si256();
        const __m256i max_l1 = _mm256_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
        const __m256i rnd64 = _mm256_set1_epi32(64);
        acc0 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc0, max_l1), rnd64), 7);
        acc1 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc1, max_l1), rnd64), 7);
        acc2 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc2, max_l1), rnd64), 7);
        acc3 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc3, max_l1), rnd64), 7);

        __m256i p01 = _mm256_max_epi16(_mm256_packs_epi32(acc0, acc1), zero256);
        __m256i p23 = _mm256_max_epi16(_mm256_packs_epi32(acc2, acc3), zero256);
        hidden_vec0 = _mm256_packs_epi16(p01, p23);
        const __m256i rnd64_16 = _mm256_set1_epi16(64);
        __m256i s01 =
            _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p01, p01), rnd64_16), 7);
        __m256i s23 =
            _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p23, p23), rnd64_16), 7);
        svec0 = _mm256_packs_epi16(s01, s23);
    }

    /* Compute skip-connection output dot right away so hidden_vec0 & svec0 die inside L2!
     * Paired hc/hs lane broadcasts into transposed L2 keep live ranges short and peak YMMs <= 8
     * (0 YMM spills on both AVX2 and BMI2, 0 store-to-load stalls, 0 vphaddd, 0 vpermq). */
    const int8_t *ow = inc_model->output_weights_perm[bucket];
    __m256i out_sum = dpbusd_avx2_tier(
        _mm256_setzero_si256(), hidden_vec0,
        _mm256_loadu_si256((const __m256i *)(const void *)(ow + HIDDEN2_WIDTH)), ones);
    out_sum = dpbusd_avx2_tier(
        out_sum, svec0,
        _mm256_loadu_si256((const __m256i *)(const void *)(ow + HIDDEN2_WIDTH + HIDDEN_WIDTH)),
        ones);

    const int32_t *l2_b = inc_model->l2_bias[bucket];
    __m256i l2_acc0 = _mm256_load_si256((const __m256i *)(const void *)(l2_b + 0U));
    __m256i l2_acc1 = _mm256_load_si256((const __m256i *)(const void *)(l2_b + 8U));
    const int8_t (*l2_t)[HIDDEN2_WIDTH][4U] = inc_model->l2_weights_t[bucket];
#define V4_AVX2_L2_ONE(V128, LANE, CIDX)                                                           \
    do {                                                                                           \
        __m256i xv_ = _mm256_broadcastd_epi32(                                                     \
            (LANE) == 0 ? (V128)                                                                   \
                        : _mm_shuffle_epi32((V128), _MM_SHUFFLE((LANE), (LANE), (LANE), (LANE)))); \
        const int8_t *wv_ = &l2_t[(CIDX)][0][0];                                                   \
        l2_acc0 = dpbusd_avx2_tier(                                                                \
            l2_acc0, xv_, _mm256_load_si256((const __m256i *)(const void *)(wv_ + 0U)), ones);     \
        l2_acc1 = dpbusd_avx2_tier(                                                                \
            l2_acc1, xv_, _mm256_load_si256((const __m256i *)(const void *)(wv_ + 32U)), ones);    \
    } while (0)
    /* Pair the same lane of both inputs to shorten broadcast-index live ranges. */
    {
        __m128i hc_lo = _mm256_castsi256_si128(hidden_vec0);
        __m128i hs_lo = _mm256_castsi256_si128(svec0);
        V4_AVX2_L2_ONE(hc_lo, 0, 0U);
        V4_AVX2_L2_ONE(hs_lo, 0, 8U);
        V4_AVX2_L2_ONE(hc_lo, 1, 1U);
        V4_AVX2_L2_ONE(hs_lo, 1, 9U);
        V4_AVX2_L2_ONE(hc_lo, 2, 2U);
        V4_AVX2_L2_ONE(hs_lo, 2, 10U);
        V4_AVX2_L2_ONE(hc_lo, 3, 3U);
        V4_AVX2_L2_ONE(hs_lo, 3, 11U);
        __m128i hc_hi = _mm256_extracti128_si256(hidden_vec0, 1);
        __m128i hs_hi = _mm256_extracti128_si256(svec0, 1);
        V4_AVX2_L2_ONE(hc_hi, 0, 4U);
        V4_AVX2_L2_ONE(hs_hi, 0, 12U);
        V4_AVX2_L2_ONE(hc_hi, 1, 5U);
        V4_AVX2_L2_ONE(hs_hi, 1, 13U);
        V4_AVX2_L2_ONE(hc_hi, 2, 6U);
        V4_AVX2_L2_ONE(hs_hi, 2, 14U);
        V4_AVX2_L2_ONE(hc_hi, 3, 7U);
        V4_AVX2_L2_ONE(hs_hi, 3, 15U);
    }
#undef V4_AVX2_L2_ONE
    {
        const __m256i max_l2 = _mm256_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
        const __m256i rnd64_2 = _mm256_set1_epi32(64);
        l2_acc0 =
            _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(l2_acc0, max_l2), rnd64_2), 7);
        l2_acc1 =
            _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(l2_acc1, max_l2), rnd64_2), 7);
    }
    __m256i l2_p = _mm256_max_epi16(_mm256_packs_epi32(l2_acc0, l2_acc1), _mm256_setzero_si256());
    __m128i h2_vec =
        _mm_packs_epi16(_mm256_castsi256_si128(l2_p), _mm256_extracti128_si256(l2_p, 1));
    __m128i ow_h2 = _mm_load_si128((const __m128i *)(const void *)(ow + 0U));
#if MAKHOS_NNUE_BACKEND_AVXVNNI
    __m128i h2_sum = _mm_dpbusd_epi32(_mm_setzero_si128(), h2_vec, ow_h2);
#else
    __m128i h2_sum = _mm_madd_epi16(_mm_maddubs_epi16(h2_vec, ow_h2), _mm256_castsi256_si128(ones));
#endif
    out_sum = _mm256_add_epi32(out_sum, _mm256_zextsi128_si256(h2_sum));
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return inc_model->output_bias[bucket] + hsum_epi32_avx2(out_sum) + psqt_term;
#else
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    const __m256i ones = _mm256_set1_epi16(1);
    const int32_t *bias = model->hidden_bias[bucket];
    __m256i acc0 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 0U));
    __m256i acc1 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 8U));
    __m256i acc2 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 16U));
    __m256i acc3 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 24U));
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
    __m256i acc4 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 32U));
    __m256i acc5 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 40U));
    __m256i acc6 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 48U));
    __m256i acc7 = _mm256_loadu_si256((const __m256i *)(const void *)(bias + 56U));
#endif

    while (lo_nz != 0U && hi_nz != 0U) {
        uint32_t k0 = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        uint32_t k1 = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        __m256i x0 = _mm256_set1_epi32(features_i32[k0]);
        __m256i x1 = _mm256_set1_epi32(features_i32[k1]);
        const int8_t *w0 = &hw_t[k0][0][0];
        const int8_t *w1 = &hw_t[k1][0][0];
        acc0 = dpbusd_avx2_tier(acc0, x0,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 0U)), ones);
        acc1 = dpbusd_avx2_tier(
            acc1, x0, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 32U)), ones);
        acc2 = dpbusd_avx2_tier(
            acc2, x0, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 64U)), ones);
        acc3 = dpbusd_avx2_tier(
            acc3, x0, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 96U)), ones);
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
        acc4 = dpbusd_avx2_tier(
            acc4, x0, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 128U)), ones);
        acc5 = dpbusd_avx2_tier(
            acc5, x0, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 160U)), ones);
        acc6 = dpbusd_avx2_tier(
            acc6, x0, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 192U)), ones);
        acc7 = dpbusd_avx2_tier(
            acc7, x0, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 224U)), ones);
#endif
        acc0 = dpbusd_avx2_tier(acc0, x1,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 0U)), ones);
        acc1 = dpbusd_avx2_tier(
            acc1, x1, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 32U)), ones);
        acc2 = dpbusd_avx2_tier(
            acc2, x1, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 64U)), ones);
        acc3 = dpbusd_avx2_tier(
            acc3, x1, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 96U)), ones);
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
        acc4 = dpbusd_avx2_tier(
            acc4, x1, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 128U)), ones);
        acc5 = dpbusd_avx2_tier(
            acc5, x1, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 160U)), ones);
        acc6 = dpbusd_avx2_tier(
            acc6, x1, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 192U)), ones);
        acc7 = dpbusd_avx2_tier(
            acc7, x1, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 224U)), ones);
#endif
    }
    while (lo_nz != 0U) {
        uint32_t k = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        __m256i x = _mm256_set1_epi32(features_i32[k]);
        const int8_t *w = &hw_t[k][0][0];
        acc0 = dpbusd_avx2_tier(acc0, x,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w + 0U)), ones);
        acc1 = dpbusd_avx2_tier(acc1, x,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w + 32U)), ones);
        acc2 = dpbusd_avx2_tier(acc2, x,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w + 64U)), ones);
        acc3 = dpbusd_avx2_tier(acc3, x,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w + 96U)), ones);
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
        acc4 = dpbusd_avx2_tier(
            acc4, x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 128U)), ones);
        acc5 = dpbusd_avx2_tier(
            acc5, x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 160U)), ones);
        acc6 = dpbusd_avx2_tier(
            acc6, x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 192U)), ones);
        acc7 = dpbusd_avx2_tier(
            acc7, x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 224U)), ones);
#endif
    }
    while (hi_nz != 0U) {
        uint32_t k = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        __m256i x = _mm256_set1_epi32(features_i32[k]);
        const int8_t *w = &hw_t[k][0][0];
        acc0 = dpbusd_avx2_tier(acc0, x,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w + 0U)), ones);
        acc1 = dpbusd_avx2_tier(acc1, x,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w + 32U)), ones);
        acc2 = dpbusd_avx2_tier(acc2, x,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w + 64U)), ones);
        acc3 = dpbusd_avx2_tier(acc3, x,
                                _mm256_loadu_si256((const __m256i *)(const void *)(w + 96U)), ones);
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
        acc4 = dpbusd_avx2_tier(
            acc4, x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 128U)), ones);
        acc5 = dpbusd_avx2_tier(
            acc5, x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 160U)), ones);
        acc6 = dpbusd_avx2_tier(
            acc6, x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 192U)), ones);
        acc7 = dpbusd_avx2_tier(
            acc7, x, _mm256_loadu_si256((const __m256i *)(const void *)(w + 224U)), ones);
#endif
    }

    const __m256i zero256 = _mm256_setzero_si256();
    const __m256i max_l1 = _mm256_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m256i rnd64 = _mm256_set1_epi32(64);
    acc0 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc0, max_l1), rnd64), 7);
    acc1 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc1, max_l1), rnd64), 7);
    acc2 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc2, max_l1), rnd64), 7);
    acc3 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc3, max_l1), rnd64), 7);

#if MAKHOS_SPEEDPACK_V3B
    __m256i p01 = _mm256_max_epi16(_mm256_packs_epi32(acc0, acc1), zero256);
    __m256i p23 = _mm256_max_epi16(_mm256_packs_epi32(acc2, acc3), zero256);
    __m256i hidden_vec0 = _mm256_packs_epi16(p01, p23);
#else
    __m256i p01 =
        _mm256_max_epi16(_mm256_permute4x64_epi64(_mm256_packs_epi32(acc0, acc1), 0xD8), zero256);
    __m256i p23 =
        _mm256_max_epi16(_mm256_permute4x64_epi64(_mm256_packs_epi32(acc2, acc3), 0xD8), zero256);
    __m256i hidden_vec0 = _mm256_permute4x64_epi64(_mm256_packs_epi16(p01, p23), 0xD8);
#endif
#if MAKHOS_NNUE_V5
    const __m256i rnd64_16 = _mm256_set1_epi16(64);
    __m256i s01 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p01, p01), rnd64_16), 7);
    __m256i s23 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p23, p23), rnd64_16), 7);
#if MAKHOS_SPEEDPACK_V3B
    __m256i svec0 = _mm256_packs_epi16(s01, s23);
    const int8_t (*l2_w)[HIDDEN1_DUAL_WIDTH] = inc_model->l2_weights_perm[bucket];
    const int8_t *ow = inc_model->output_weights_perm[bucket];
#else
    __m256i svec0 = _mm256_permute4x64_epi64(_mm256_packs_epi16(s01, s23), 0xD8);
    const int8_t (*l2_w)[HIDDEN1_DUAL_WIDTH] = model->l2_weights[bucket];
    const int8_t *ow = model->output_weights[bucket];
#endif
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l2 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m128i rnd64_128 = _mm_set1_epi32(64);
    __m128i h2_q[HIDDEN2_WIDTH / 4U];
    for (size_t g = 0U; g < HIDDEN2_WIDTH / 4U; ++g) {
        const size_t r = g * 4U;
        const int8_t *w0 = l2_w[r + 0U];
        const int8_t *w1 = l2_w[r + 1U];
        const int8_t *w2 = l2_w[r + 2U];
        const int8_t *w3 = l2_w[r + 3U];
        __m256i a0 =
            dpbusd_avx2_tier(zero256, hidden_vec0,
                             _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 0U)), ones);
        a0 = dpbusd_avx2_tier(a0, svec0,
                              _mm256_loadu_si256((const __m256i *)(const void *)(w0 + 32U)), ones);
        __m256i a1 =
            dpbusd_avx2_tier(zero256, hidden_vec0,
                             _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 0U)), ones);
        a1 = dpbusd_avx2_tier(a1, svec0,
                              _mm256_loadu_si256((const __m256i *)(const void *)(w1 + 32U)), ones);
        __m256i a2 =
            dpbusd_avx2_tier(zero256, hidden_vec0,
                             _mm256_loadu_si256((const __m256i *)(const void *)(w2 + 0U)), ones);
        a2 = dpbusd_avx2_tier(a2, svec0,
                              _mm256_loadu_si256((const __m256i *)(const void *)(w2 + 32U)), ones);
        __m256i a3 =
            dpbusd_avx2_tier(zero256, hidden_vec0,
                             _mm256_loadu_si256((const __m256i *)(const void *)(w3 + 0U)), ones);
        a3 = dpbusd_avx2_tier(a3, svec0,
                              _mm256_loadu_si256((const __m256i *)(const void *)(w3 + 32U)), ones);
        __m256i s0123 = _mm256_hadd_epi32(_mm256_hadd_epi32(a0, a1), _mm256_hadd_epi32(a2, a3));
        __m128i sum4 =
            _mm_add_epi32(_mm256_castsi256_si128(s0123), _mm256_extracti128_si256(s0123, 1));
        sum4 = _mm_add_epi32(
            sum4, _mm_loadu_si128((const __m128i *)(const void *)(model->l2_bias[bucket] + r)));
        sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l2);
        h2_q[g] = _mm_srli_epi32(_mm_add_epi32(sum4, rnd64_128), 7);
    }
    __m128i h2_vec =
        _mm_packus_epi16(_mm_packs_epi32(h2_q[0], h2_q[1]), _mm_packs_epi32(h2_q[2], h2_q[3]));
    __m256i out_sum = dpbusd_avx2_tier(
        zero256, _mm256_set_m128i(zero128, h2_vec),
        _mm256_set_m128i(zero128, _mm_loadu_si128((const __m128i *)(const void *)(ow + 0U))), ones);
    out_sum = dpbusd_avx2_tier(
        out_sum, hidden_vec0,
        _mm256_loadu_si256((const __m256i *)(const void *)(ow + HIDDEN2_WIDTH)), ones);
    out_sum = dpbusd_avx2_tier(
        out_sum, svec0,
        _mm256_loadu_si256((const __m256i *)(const void *)(ow + HIDDEN2_WIDTH + HIDDEN_WIDTH)),
        ones);
#else
#if MAKHOS_SPEEDPACK_V3B
    __m256i out_w0 = _mm256_loadu_si256(
        (const __m256i *)(const void *)(inc_model->output_weights_perm[bucket] + 0U));
#else
    __m256i out_w0 =
        _mm256_loadu_si256((const __m256i *)(const void *)(model->output_weights[bucket] + 0U));
#endif
    __m256i out_sum = dpbusd_avx2_tier(zero256, hidden_vec0, out_w0, ones);
#if MAKHOS_NNUE_V4
    {
        const __m256i rnd64_16 = _mm256_set1_epi16(64);
        __m256i s01 =
            _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p01, p01), rnd64_16), 7);
        __m256i s23 =
            _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p23, p23), rnd64_16), 7);
#if MAKHOS_SPEEDPACK_V3B
        __m256i svec0 = _mm256_packs_epi16(s01, s23);
        __m256i sw0 = _mm256_loadu_si256(
            (const __m256i *)(const void *)(inc_model->output_weights_perm[bucket] + HIDDEN_WIDTH +
                                            0U));
#else
        __m256i svec0 = _mm256_permute4x64_epi64(_mm256_packs_epi16(s01, s23), 0xD8);
        __m256i sw0 = _mm256_loadu_si256(
            (const __m256i *)(const void *)(model->output_weights[bucket] + HIDDEN_WIDTH + 0U));
#endif
        out_sum = dpbusd_avx2_tier(out_sum, svec0, sw0, ones);
    }
#endif
#if MAKHOS_NNUE_HIDDEN_WIDTH == 64
    acc4 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc4, max_l1), rnd64), 7);
    acc5 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc5, max_l1), rnd64), 7);
    acc6 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc6, max_l1), rnd64), 7);
    acc7 = _mm256_srai_epi32(_mm256_add_epi32(_mm256_min_epi32(acc7, max_l1), rnd64), 7);
#if MAKHOS_SPEEDPACK_V3B
    __m256i p45 = _mm256_max_epi16(_mm256_packs_epi32(acc4, acc5), zero256);
    __m256i p67 = _mm256_max_epi16(_mm256_packs_epi32(acc6, acc7), zero256);
    __m256i hidden_vec1 = _mm256_packs_epi16(p45, p67);
    __m256i out_w1 = _mm256_loadu_si256(
        (const __m256i *)(const void *)(inc_model->output_weights_perm[bucket] + 32U));
#else
    __m256i p45 =
        _mm256_max_epi16(_mm256_permute4x64_epi64(_mm256_packs_epi32(acc4, acc5), 0xD8), zero256);
    __m256i p67 =
        _mm256_max_epi16(_mm256_permute4x64_epi64(_mm256_packs_epi32(acc6, acc7), 0xD8), zero256);
    __m256i hidden_vec1 = _mm256_permute4x64_epi64(_mm256_packs_epi16(p45, p67), 0xD8);
    __m256i out_w1 =
        _mm256_loadu_si256((const __m256i *)(const void *)(model->output_weights[bucket] + 32U));
#endif
    out_sum = dpbusd_avx2_tier(out_sum, hidden_vec1, out_w1, ones);
#if MAKHOS_NNUE_V4
    {
        const __m256i rnd64_16 = _mm256_set1_epi16(64);
        __m256i s45 =
            _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p45, p45), rnd64_16), 7);
        __m256i s67 =
            _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p67, p67), rnd64_16), 7);
#if MAKHOS_SPEEDPACK_V3B
        __m256i svec1 = _mm256_packs_epi16(s45, s67);
        __m256i sw1 = _mm256_loadu_si256(
            (const __m256i *)(const void *)(inc_model->output_weights_perm[bucket] + HIDDEN_WIDTH +
                                            32U));
#else
        __m256i svec1 = _mm256_permute4x64_epi64(_mm256_packs_epi16(s45, s67), 0xD8);
        __m256i sw1 = _mm256_loadu_si256(
            (const __m256i *)(const void *)(model->output_weights[bucket] + HIDDEN_WIDTH + 32U));
#endif
        out_sum = dpbusd_avx2_tier(out_sum, svec1, sw1, ones);
    }
#endif
#endif
#endif
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return model->output_bias[bucket] + hsum_epi32_avx2(out_sum) + psqt_term;
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
}

static MAKHOS_AVX2_TARGET int32_t evaluate_accumulator_sums_sparse_avx2(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT first, const int16_t *MAKHOS_NNUE_RESTRICT second,
    size_t bucket, int32_t psqt_first, int32_t psqt_second) {
    _Static_assert(PAIR_CHUNKS <= 64,
                   "sparse L1 expects <= 64 4-byte chunks per perspective (FEATURE_WIDTH <= 512)");
    union {
        _Alignas(32) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    uint64_t lo_nz = activate_accumulator_u2_avx2_sparse(first, features.i8);
    uint64_t hi_nz = activate_accumulator_u2_avx2_sparse(second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_avx2(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                      psqt_second);
}
#endif /* AVX2 / AVXVNNI sparse L1/L2 */

#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI) &&       \
    MAKHOS_NNUE_FAST_AVX2 && MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1 && MAKHOS_SPEEDPACK_V3B
#define MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL 1
#if MAKHOS_SPEEDPACK_V4_NNUE
#if defined(__clang__) || defined(__GNUC__)
static MAKHOS_AVX2_TARGET
    __attribute__((always_inline)) inline uint64_t activate_leaf_delta_u2_avx2_sparse_v4(
#else
static MAKHOS_AVX2_TARGET inline uint64_t activate_leaf_delta_u2_avx2_sparse_v4(
#endif
        const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
        const int16_t *MAKHOS_NNUE_RESTRICT parent, const uint16_t *MAKHOS_NNUE_RESTRICT removed,
        uint32_t rem_base_end, uint32_t removed_count, const uint16_t *MAKHOS_NNUE_RESTRICT added,
        uint32_t add_base_end, uint32_t added_count, size_t bucket,
        int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    /* Zero-spill, zero-stack-pointer-array 8-YMM paired leaf-delta with hoisted base/pair split
     * and L2/dTLB-packed weights. */
    _Static_assert(PAIR_WIDTH % 64 == 0,
                   "AVX2 leaf-delta sparse activation requires PAIR_WIDTH % 64 == 0");
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
    int32_t psqt_val = *psqt_io;
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < rem_base_end; ++i) {
        psqt_val -= inc_model->psqt_weights[removed[i]][bucket];
    }
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < add_base_end; ++i) {
        psqt_val += inc_model->psqt_weights[added[i]][bucket];
    }
    uint64_t nz_mask = 0U;

    for (size_t base = 0U; base < PAIR_WIDTH; base += 64U) {
        __m256i a0 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 0U));
        __m256i a1 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 16U));
        __m256i a2 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 32U));
        __m256i a3 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 48U));
        __m256i b0 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 0U));
        __m256i b1 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 16U));
        __m256i b2 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 32U));
        __m256i b3 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 48U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]];
            a0 = _mm256_sub_epi16(
                a0, _mm256_load_si256((const __m256i *)(const void *)(w + base + 0U)));
            a1 = _mm256_sub_epi16(
                a1, _mm256_load_si256((const __m256i *)(const void *)(w + base + 16U)));
            a2 = _mm256_sub_epi16(
                a2, _mm256_load_si256((const __m256i *)(const void *)(w + base + 32U)));
            a3 = _mm256_sub_epi16(
                a3, _mm256_load_si256((const __m256i *)(const void *)(w + base + 48U)));
            b0 = _mm256_sub_epi16(
                b0, _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm256_sub_epi16(
                b1,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b2 = _mm256_sub_epi16(
                b2,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 32U)));
            b3 = _mm256_sub_epi16(
                b3,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 48U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]];
            a0 = _mm256_add_epi16(
                a0, _mm256_load_si256((const __m256i *)(const void *)(w + base + 0U)));
            a1 = _mm256_add_epi16(
                a1, _mm256_load_si256((const __m256i *)(const void *)(w + base + 16U)));
            a2 = _mm256_add_epi16(
                a2, _mm256_load_si256((const __m256i *)(const void *)(w + base + 32U)));
            a3 = _mm256_add_epi16(
                a3, _mm256_load_si256((const __m256i *)(const void *)(w + base + 48U)));
            b0 = _mm256_add_epi16(
                b0, _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm256_add_epi16(
                b1,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b2 = _mm256_add_epi16(
                b2,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 32U)));
            b3 = _mm256_add_epi16(
                b3,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 48U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS];
            a0 = _mm256_sub_epi16(a0, nnue_load_pair16_avx2(w + base + 0U));
            a1 = _mm256_sub_epi16(a1, nnue_load_pair16_avx2(w + base + 16U));
            a2 = _mm256_sub_epi16(a2, nnue_load_pair16_avx2(w + base + 32U));
            a3 = _mm256_sub_epi16(a3, nnue_load_pair16_avx2(w + base + 48U));
            b0 = _mm256_sub_epi16(b0, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_sub_epi16(b1, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_sub_epi16(b2, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_sub_epi16(b3, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 48U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS];
            a0 = _mm256_add_epi16(a0, nnue_load_pair16_avx2(w + base + 0U));
            a1 = _mm256_add_epi16(a1, nnue_load_pair16_avx2(w + base + 16U));
            a2 = _mm256_add_epi16(a2, nnue_load_pair16_avx2(w + base + 32U));
            a3 = _mm256_add_epi16(a3, nnue_load_pair16_avx2(w + base + 48U));
            b0 = _mm256_add_epi16(b0, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_add_epi16(b1, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_add_epi16(b2, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_add_epi16(b3, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 48U));
        }

        a0 = _mm256_min_epi16(_mm256_max_epi16(a0, zero), max_v);
        b0 = _mm256_min_epi16(_mm256_max_epi16(b0, zero), max_v);
        a1 = _mm256_min_epi16(_mm256_max_epi16(a1, zero), max_v);
        b1 = _mm256_min_epi16(_mm256_max_epi16(b1, zero), max_v);
        __m256i pk0 = _mm256_packs_epi16(nnue_pairwise_avx2(a0, b0), nnue_pairwise_avx2(a1, b1));
        _mm256_store_si256((__m256i *)(void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm256_movemask_ps(
                       _mm256_castsi256_ps(_mm256_cmpgt_epi32(pk0, zero)))
                   << (base >> 2U);

        a2 = _mm256_min_epi16(_mm256_max_epi16(a2, zero), max_v);
        b2 = _mm256_min_epi16(_mm256_max_epi16(b2, zero), max_v);
        a3 = _mm256_min_epi16(_mm256_max_epi16(a3, zero), max_v);
        b3 = _mm256_min_epi16(_mm256_max_epi16(b3, zero), max_v);
        __m256i pk1 = _mm256_packs_epi16(nnue_pairwise_avx2(a2, b2), nnue_pairwise_avx2(a3, b3));
        _mm256_store_si256((__m256i *)(void *)(output + base + 32U), pk1);
        nz_mask |= (uint64_t)(uint32_t)_mm256_movemask_ps(
                       _mm256_castsi256_ps(_mm256_cmpgt_epi32(pk1, zero)))
                   << ((base + 32U) >> 2U);
    }
    *psqt_io = psqt_val;
    return nz_mask;
}

static MAKHOS_AVX2_TARGET int32_t evaluate_leaf_delta_fast_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_base_first, uint32_t rc_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_base_first, uint32_t ac_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_base_second, uint32_t rc_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_base_second, uint32_t ac_second,
    size_t bucket, int32_t parent_psqt_first, int32_t parent_psqt_second) {
    union {
        _Alignas(32) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    uint64_t lo_nz = activate_leaf_delta_u2_avx2_sparse_v4(
        inc_model, parent_first, rem_first, rc_base_first, rc_first, add_first, ac_base_first,
        ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_avx2_sparse_v4(
        inc_model, parent_second, rem_second, rc_base_second, rc_second, add_second, ac_base_second,
        ac_second, bucket, &psqt_second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_avx2(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                      psqt_second);
}

static MAKHOS_AVX2_TARGET int32_t evaluate_leaf_delta_fast_avx2(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second, size_t bucket,
    int32_t parent_psqt_first, int32_t parent_psqt_second) {
    return evaluate_leaf_delta_fast_v4(inc_model, parent_first, parent_second, rem_first,
                                       v4_scan_base_end(rem_first, rc_first), rc_first, add_first,
                                       v4_scan_base_end(add_first, ac_first), ac_first, rem_second,
                                       v4_scan_base_end(rem_second, rc_second), rc_second,
                                       add_second, v4_scan_base_end(add_second, ac_second),
                                       ac_second, bucket, parent_psqt_first, parent_psqt_second);
}
#else
#if defined(__clang__) || defined(__GNUC__)
static MAKHOS_AVX2_TARGET
    __attribute__((always_inline)) inline uint64_t activate_leaf_delta_u2_avx2_sparse(
#else
static MAKHOS_AVX2_TARGET inline uint64_t activate_leaf_delta_u2_avx2_sparse(
#endif
        const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
        const int16_t *MAKHOS_NNUE_RESTRICT parent, const uint16_t *MAKHOS_NNUE_RESTRICT removed,
        uint32_t removed_count, const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t added_count,
        size_t bucket, int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    /* 8-YMM paired slices of 64 cols (10 YMM live: a0..a3, b0..b3, zero, max_v):
     * 0 YMM spills, minimal Win64 callee-save XMM pressure, fused active-bucket PSQT delta,
     * works uniformly for FT=256 (2 slices), FT=384 (3 slices), and FT=512 (4 slices). */
    _Static_assert(PAIR_WIDTH % 64 == 0,
                   "AVX2 leaf-delta sparse activation requires PAIR_WIDTH % 64 == 0");
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
    int32_t psqt_val = *psqt_io;
#if MAKHOS_NNUE_V9
    uint32_t rem_base_end = 0U;
    for (; rem_base_end < removed_count; ++rem_base_end) {
        const uint16_t f = removed[rem_base_end];
        if (f >= PSQT_DIMS) break;
        psqt_val -= model->psqt_weights[f][bucket];
    }
    uint32_t add_base_end = 0U;
    for (; add_base_end < added_count; ++add_base_end) {
        const uint16_t f = added[add_base_end];
        if (f >= PSQT_DIMS) break;
        psqt_val += model->psqt_weights[f][bucket];
    }
#else
    for (uint32_t i = 0U; i < removed_count; ++i) {
        const uint16_t f = removed[i];
#if MAKHOS_NNUE_V4
        if (f >= PSQT_DIMS) break;
#else
        if (f >= PSQT_DIMS) continue;
#endif
        psqt_val -= model->psqt_weights[f][bucket];
    }
    for (uint32_t i = 0U; i < added_count; ++i) {
        const uint16_t f = added[i];
#if MAKHOS_NNUE_V4
        if (f >= PSQT_DIMS) break;
#else
        if (f >= PSQT_DIMS) continue;
#endif
        psqt_val += model->psqt_weights[f][bucket];
    }
#endif
    uint64_t nz_mask = 0U;

    for (size_t base = 0U; base < PAIR_WIDTH; base += 64U) {
        __m256i a0 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 0U));
        __m256i a1 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 16U));
        __m256i a2 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 32U));
        __m256i a3 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 48U));
        __m256i b0 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 0U));
        __m256i b1 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 16U));
        __m256i b2 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 32U));
        __m256i b3 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 48U));
#if MAKHOS_NNUE_V9
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[removed[i]];
            a0 = _mm256_sub_epi16(
                a0, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 0U)));
            a1 = _mm256_sub_epi16(
                a1, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 16U)));
            a2 = _mm256_sub_epi16(
                a2, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 32U)));
            a3 = _mm256_sub_epi16(
                a3, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 48U)));
            b0 = _mm256_sub_epi16(
                b0,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm256_sub_epi16(
                b1,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b2 = _mm256_sub_epi16(
                b2,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 32U)));
            b3 = _mm256_sub_epi16(
                b3,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 48U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[added[i]];
            a0 = _mm256_add_epi16(
                a0, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 0U)));
            a1 = _mm256_add_epi16(
                a1, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 16U)));
            a2 = _mm256_add_epi16(
                a2, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 32U)));
            a3 = _mm256_add_epi16(
                a3, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 48U)));
            b0 = _mm256_add_epi16(
                b0,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm256_add_epi16(
                b1,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b2 = _mm256_add_epi16(
                b2,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 32U)));
            b3 = _mm256_add_epi16(
                b3,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 48U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[removed[i] - PSQT_DIMS];
            a0 = _mm256_sub_epi16(a0, nnue_load_pair16_avx2(w + base + 0U));
            a1 = _mm256_sub_epi16(a1, nnue_load_pair16_avx2(w + base + 16U));
            a2 = _mm256_sub_epi16(a2, nnue_load_pair16_avx2(w + base + 32U));
            a3 = _mm256_sub_epi16(a3, nnue_load_pair16_avx2(w + base + 48U));
            b0 = _mm256_sub_epi16(b0, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_sub_epi16(b1, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_sub_epi16(b2, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_sub_epi16(b3, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 48U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[added[i] - PSQT_DIMS];
            a0 = _mm256_add_epi16(a0, nnue_load_pair16_avx2(w + base + 0U));
            a1 = _mm256_add_epi16(a1, nnue_load_pair16_avx2(w + base + 16U));
            a2 = _mm256_add_epi16(a2, nnue_load_pair16_avx2(w + base + 32U));
            a3 = _mm256_add_epi16(a3, nnue_load_pair16_avx2(w + base + 48U));
            b0 = _mm256_add_epi16(b0, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_add_epi16(b1, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_add_epi16(b2, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_add_epi16(b3, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 48U));
        }
#else
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < removed_count; ++i) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[i]];
            a0 = _mm256_sub_epi16(a0, nnue_load_ft16_avx2(w + base + 0U));
            a1 = _mm256_sub_epi16(a1, nnue_load_ft16_avx2(w + base + 16U));
            a2 = _mm256_sub_epi16(a2, nnue_load_ft16_avx2(w + base + 32U));
            a3 = _mm256_sub_epi16(a3, nnue_load_ft16_avx2(w + base + 48U));
            b0 = _mm256_sub_epi16(b0, nnue_load_ft16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_sub_epi16(b1, nnue_load_ft16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_sub_epi16(b2, nnue_load_ft16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_sub_epi16(b3, nnue_load_ft16_avx2(w + PAIR_WIDTH + base + 48U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < added_count; ++i) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[i]];
            a0 = _mm256_add_epi16(a0, nnue_load_ft16_avx2(w + base + 0U));
            a1 = _mm256_add_epi16(a1, nnue_load_ft16_avx2(w + base + 16U));
            a2 = _mm256_add_epi16(a2, nnue_load_ft16_avx2(w + base + 32U));
            a3 = _mm256_add_epi16(a3, nnue_load_ft16_avx2(w + base + 48U));
            b0 = _mm256_add_epi16(b0, nnue_load_ft16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_add_epi16(b1, nnue_load_ft16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_add_epi16(b2, nnue_load_ft16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_add_epi16(b3, nnue_load_ft16_avx2(w + PAIR_WIDTH + base + 48U));
        }
#endif

        a0 = _mm256_min_epi16(_mm256_max_epi16(a0, zero), max_v);
        b0 = _mm256_min_epi16(_mm256_max_epi16(b0, zero), max_v);
        a1 = _mm256_min_epi16(_mm256_max_epi16(a1, zero), max_v);
        b1 = _mm256_min_epi16(_mm256_max_epi16(b1, zero), max_v);
        __m256i pk0 = _mm256_packs_epi16(nnue_pairwise_avx2(a0, b0), nnue_pairwise_avx2(a1, b1));
        _mm256_store_si256((__m256i *)(void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm256_movemask_ps(
                       _mm256_castsi256_ps(_mm256_cmpgt_epi32(pk0, zero)))
                   << (base >> 2U);

        a2 = _mm256_min_epi16(_mm256_max_epi16(a2, zero), max_v);
        b2 = _mm256_min_epi16(_mm256_max_epi16(b2, zero), max_v);
        a3 = _mm256_min_epi16(_mm256_max_epi16(a3, zero), max_v);
        b3 = _mm256_min_epi16(_mm256_max_epi16(b3, zero), max_v);
        __m256i pk1 = _mm256_packs_epi16(nnue_pairwise_avx2(a2, b2), nnue_pairwise_avx2(a3, b3));
        _mm256_store_si256((__m256i *)(void *)(output + base + 32U), pk1);
        nz_mask |= (uint64_t)(uint32_t)_mm256_movemask_ps(
                       _mm256_castsi256_ps(_mm256_cmpgt_epi32(pk1, zero)))
                   << ((base + 32U) >> 2U);
    }
    *psqt_io = psqt_val;
    return nz_mask;
}

static MAKHOS_AVX2_TARGET int32_t evaluate_leaf_delta_fast_avx2(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second, size_t bucket,
    int32_t parent_psqt_first, int32_t parent_psqt_second) {
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    union {
        _Alignas(32) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    uint64_t lo_nz =
        activate_leaf_delta_u2_avx2_sparse(model, parent_first, rem_first, rc_first, add_first,
                                           ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_avx2_sparse(model, parent_second, rem_second, rc_second,
                                                        add_second, ac_second, bucket, &psqt_second,
                                                        features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_avx2(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                      psqt_second);
}
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
#endif /* AVX2 / AVXVNNI leaf delta */

#if MAKHOS_NNUE_EXTENDED_ISA &&                                                                    \
    (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI || MAKHOS_NNUE_BACKEND_AVX512VNNI) && \
    MAKHOS_NNUE_FAST_AVX2
#if MAKHOS_NNUE_U2
_Static_assert(FEATURE_WIDTH % 64 == 0,
               "MAKHOS_NNUE_U2 FAST_AVX2 requires FEATURE_WIDTH % 64 == 0");
_Static_assert(HIDDEN_WIDTH == 32 || HIDDEN_WIDTH == 64,
               "MAKHOS_NNUE_U2 FAST_AVX2 requires HIDDEN_WIDTH == 32 or 64");
_Static_assert(FEATURE_SCALE == 512 && ACTIVATION_SCALE == 128 && HIDDEN_WEIGHT_SCALE == 128 &&
                   OUTPUT_WEIGHT_SCALE == 128,
               "MAKHOS_NNUE_U2 FAST_AVX2 exact bit identities require u2 scales");

static MAKHOS_AVX2_TARGET int32_t evaluate_accumulator_sums_fast_avx2(
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT first,
    const int16_t *MAKHOS_NNUE_RESTRICT second, size_t bucket, int32_t psqt_first,
    int32_t psqt_second) {
#if MAKHOS_NNUE_V5
    int32_t output_sum_v5 = 0;
    (void)evaluate_accumulator_sums_avx2(model, first, second, bucket, psqt_first, psqt_second,
                                         &output_sum_v5);
    return output_sum_v5;
#else
    int8_t features[HIDDEN_INPUT_WIDTH];
    activate_accumulator_u2_avx2(first, features);
    activate_accumulator_u2_avx2(second, features + PAIR_WIDTH);

    const __m256i ones = _mm256_set1_epi16(1);
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l1 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const __m128i rnd64 = _mm_set1_epi32(64);

    __m128i h_quads[HIDDEN_WIDTH / 4U];
    for (size_t g = 0U; g < HIDDEN_WIDTH / 4U; ++g) {
        const size_t r = g * 4U;
        const int8_t *w0 = model->hidden_weights[bucket][r + 0U];
        const int8_t *w1 = model->hidden_weights[bucket][r + 1U];
        const int8_t *w2 = model->hidden_weights[bucket][r + 2U];
        const int8_t *w3 = model->hidden_weights[bucket][r + 3U];
        __m256i a0 = _mm256_setzero_si256();
        __m256i a1 = _mm256_setzero_si256();
        __m256i a2 = _mm256_setzero_si256();
        __m256i a3 = _mm256_setzero_si256();
        for (size_t col = 0U; col < HIDDEN_INPUT_WIDTH; col += 32U) {
            __m256i x = _mm256_loadu_si256((const __m256i *)(const void *)(features + col));
            a0 = dpbusd_avx2_tier(
                a0, x, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + col)), ones);
            a1 = dpbusd_avx2_tier(
                a1, x, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + col)), ones);
            a2 = dpbusd_avx2_tier(
                a2, x, _mm256_loadu_si256((const __m256i *)(const void *)(w2 + col)), ones);
            a3 = dpbusd_avx2_tier(
                a3, x, _mm256_loadu_si256((const __m256i *)(const void *)(w3 + col)), ones);
        }
        __m256i s01 = _mm256_hadd_epi32(a0, a1);
        __m256i s23 = _mm256_hadd_epi32(a2, a3);
        __m256i s0123 = _mm256_hadd_epi32(s01, s23);
        __m128i sum4 =
            _mm_add_epi32(_mm256_castsi256_si128(s0123), _mm256_extracti128_si256(s0123, 1));
        sum4 = _mm_add_epi32(
            sum4, _mm_loadu_si128((const __m128i *)(const void *)(model->hidden_bias[bucket] + r)));
        sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l1);
        h_quads[g] = _mm_srli_epi32(_mm_add_epi32(sum4, rnd64), 7);
    }

    __m256i out_sum = _mm256_setzero_si256();
    for (size_t b32 = 0U; b32 < HIDDEN_WIDTH / 32U; ++b32) {
        const size_t q = b32 * 8U;
        __m128i lo16 = _mm_packus_epi16(_mm_packs_epi32(h_quads[q + 0U], h_quads[q + 1U]),
                                        _mm_packs_epi32(h_quads[q + 2U], h_quads[q + 3U]));
        __m128i hi16 = _mm_packus_epi16(_mm_packs_epi32(h_quads[q + 4U], h_quads[q + 5U]),
                                        _mm_packs_epi32(h_quads[q + 6U], h_quads[q + 7U]));
        __m256i hidden_vec = _mm256_set_m128i(hi16, lo16);
        __m256i out_w = _mm256_loadu_si256(
            (const __m256i *)(const void *)(model->output_weights[bucket] + b32 * 32U));
        out_sum = dpbusd_avx2_tier(out_sum, hidden_vec, out_w, ones);
#if MAKHOS_NNUE_V4
        {
            const __m256i rnd64_16 = _mm256_set1_epi16(64);
            __m256i p01 = _mm256_set_m128i(_mm_packs_epi32(h_quads[q + 2U], h_quads[q + 3U]),
                                           _mm_packs_epi32(h_quads[q + 0U], h_quads[q + 1U]));
            __m256i p23 = _mm256_set_m128i(_mm_packs_epi32(h_quads[q + 6U], h_quads[q + 7U]),
                                           _mm_packs_epi32(h_quads[q + 4U], h_quads[q + 5U]));
            __m256i s01 =
                _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p01, p01), rnd64_16), 7);
            __m256i s23 =
                _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(p23, p23), rnd64_16), 7);
            __m128i slo =
                _mm_packus_epi16(_mm256_castsi256_si128(s01), _mm256_extracti128_si256(s01, 1));
            __m128i shi =
                _mm_packus_epi16(_mm256_castsi256_si128(s23), _mm256_extracti128_si256(s23, 1));
            __m256i svec = _mm256_set_m128i(shi, slo);
            __m256i sw =
                _mm256_loadu_si256((const __m256i *)(const void *)(model->output_weights[bucket] +
                                                                   HIDDEN_WIDTH + b32 * 32U));
            out_sum = dpbusd_avx2_tier(out_sum, svec, sw, ones);
        }
#endif
    }
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return model->output_bias[bucket] + hsum_epi32_avx2(out_sum) + psqt_term;
#endif
}
#else
_Static_assert(FEATURE_WIDTH % 32 == 0, "MAKHOS_NNUE_FAST_AVX2 requires FEATURE_WIDTH % 32 == 0");
_Static_assert(HIDDEN_WIDTH == 32, "MAKHOS_NNUE_FAST_AVX2 requires HIDDEN_WIDTH == 32");
_Static_assert(FEATURE_SCALE == 2048 && ACTIVATION_SCALE == 127 && HIDDEN_WEIGHT_SCALE == 256,
               "MAKHOS_NNUE_FAST_AVX2 exact bit identities require v1 scales");

static MAKHOS_AVX2_TARGET void
activate_accumulator_fast_avx2(const int16_t *MAKHOS_NNUE_RESTRICT input,
                               int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
    const __m256i mult = _mm256_set1_epi16(ACTIVATION_SCALE);
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 32U) {
        __m256i v0 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column));
        __m256i v1 = _mm256_loadu_si256((const __m256i *)(const void *)(input + column + 16U));
        v0 = _mm256_min_epi16(_mm256_max_epi16(v0, zero), max_v);
        v1 = _mm256_min_epi16(_mm256_max_epi16(v1, zero), max_v);
        v0 = _mm256_mulhrs_epi16(_mm256_slli_epi16(v0, 4), mult);
        v1 = _mm256_mulhrs_epi16(_mm256_slli_epi16(v1, 4), mult);
        __m256i packed = _mm256_permute4x64_epi64(_mm256_packus_epi16(v0, v1), 0xD8);
        _mm256_storeu_si256((__m256i *)(void *)(output + column), packed);
    }
}

static MAKHOS_AVX2_TARGET int32_t evaluate_accumulator_sums_fast_avx2(
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT first,
    const int16_t *MAKHOS_NNUE_RESTRICT second) {
    int8_t features[FEATURE_WIDTH * 2U];
    activate_accumulator_fast_avx2(first, features);
    activate_accumulator_fast_avx2(second, features + FEATURE_WIDTH);

    const __m256i ones = _mm256_set1_epi16(1);
    const __m128i zero128 = _mm_setzero_si128();
    const __m128i max_l1 = _mm_set1_epi32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE);
    const __m128i round_l1 = _mm_set1_epi32(HIDDEN_WEIGHT_SCALE / 2);

    __m128i h_quads[8];
    for (size_t g = 0U; g < 8U; ++g) {
        const size_t r = g * 4U;
        const int8_t *w0 = model->hidden_weights[r + 0U];
        const int8_t *w1 = model->hidden_weights[r + 1U];
        const int8_t *w2 = model->hidden_weights[r + 2U];
        const int8_t *w3 = model->hidden_weights[r + 3U];
        __m256i a0 = _mm256_setzero_si256();
        __m256i a1 = _mm256_setzero_si256();
        __m256i a2 = _mm256_setzero_si256();
        __m256i a3 = _mm256_setzero_si256();
        for (size_t col = 0U; col < FEATURE_WIDTH * 2U; col += 32U) {
            __m256i x = _mm256_loadu_si256((const __m256i *)(const void *)(features + col));
            a0 = dpbusd_avx2_tier(
                a0, x, _mm256_loadu_si256((const __m256i *)(const void *)(w0 + col)), ones);
            a1 = dpbusd_avx2_tier(
                a1, x, _mm256_loadu_si256((const __m256i *)(const void *)(w1 + col)), ones);
            a2 = dpbusd_avx2_tier(
                a2, x, _mm256_loadu_si256((const __m256i *)(const void *)(w2 + col)), ones);
            a3 = dpbusd_avx2_tier(
                a3, x, _mm256_loadu_si256((const __m256i *)(const void *)(w3 + col)), ones);
        }
        __m256i s01 = _mm256_hadd_epi32(a0, a1);
        __m256i s23 = _mm256_hadd_epi32(a2, a3);
        __m256i s0123 = _mm256_hadd_epi32(s01, s23);
        __m128i sum4 =
            _mm_add_epi32(_mm256_castsi256_si128(s0123), _mm256_extracti128_si256(s0123, 1));
        sum4 = _mm_add_epi32(
            sum4, _mm_loadu_si128((const __m128i *)(const void *)(model->hidden_bias + r)));
        sum4 = _mm_min_epi32(_mm_max_epi32(sum4, zero128), max_l1);
        h_quads[g] = _mm_srli_epi32(_mm_add_epi32(sum4, round_l1), 8);
    }

    __m128i lo16 = _mm_packus_epi16(_mm_packs_epi32(h_quads[0], h_quads[1]),
                                    _mm_packs_epi32(h_quads[2], h_quads[3]));
    __m128i hi16 = _mm_packus_epi16(_mm_packs_epi32(h_quads[4], h_quads[5]),
                                    _mm_packs_epi32(h_quads[6], h_quads[7]));
    __m256i hidden_vec = _mm256_set_m128i(hi16, lo16);
    __m256i out_w = _mm256_loadu_si256((const __m256i *)(const void *)model->output_weights);
    __m256i out_sum = dpbusd_avx2_tier(_mm256_setzero_si256(), hidden_vec, out_w, ones);
    return model->output_bias + hsum_epi32_avx2(out_sum);
}
#endif
#endif /* AVX2 / AVXVNNI / AVX512VNNI FAST_AVX2 */
MAKHOS_API MAKHOS_NO_AVX_TARGET int makhos_nnue_avx2_supported(void) {
    last_error[0] = '\0';
    return avx2_supported_cached();
}

MAKHOS_API int makhos_nnue_avx2_eval(const void *opaque_model, const void *opaque_accumulator,
                                     int side_to_move, int32_t *output_sum) {
    last_error[0] = '\0';
#if MAKHOS_NNUE_EXTENDED_ISA
    if (!native_nnue_isa_host_supported()) {
        set_error("NNUE compiled ISA evaluation is unavailable on this host");
        return 0;
    }
#else
    if (!avx2_supported_cached()) {
        set_error("AVX2 dense evaluation is unavailable on this host");
        return 0;
    }
#endif
    MakhosNnueIncrementalModel *model = checked_model(opaque_model);
    MakhosNnueAccumulator *accumulator = checked_accumulator((void *)(uintptr_t)opaque_accumulator);
    int first = perspective_slot(side_to_move);
    if (model == NULL || accumulator == NULL || first < 0 || output_sum == NULL) {
        if (output_sum == NULL) set_error("AVX2 output is null");
        return 0;
    }
    if (!accumulator->valid || accumulator->model_instance != model->instance) {
        set_error("AVX2 accumulator requires refresh for this model");
        return 0;
    }
    int second = first == 0 ? 1 : 0;
#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_V4
    const size_t bucket =
        v4_piece_king_bucket(accumulator->piece_count[first], accumulator->king_count[first] != 0U);
#else
    const size_t bucket = u2_piece_bucket(accumulator->piece_count[first]);
#endif
#endif
#if MAKHOS_SPEEDPACK_V4_NNUE && MAKHOS_NNUE_FAST_AVX2
    *output_sum = evaluate_accumulator_sums_sparse_avx2(
        model, accumulator->sums[first], accumulator->sums[second], bucket,
        accumulator->psqt[first][bucket], accumulator->psqt[second][bucket]);
    return 1;
#else
    return evaluate_accumulator_sums_avx2(
        MAKHOS_INC_SCALAR(model), accumulator->sums[first], accumulator->sums[second],
#if MAKHOS_NNUE_U2
        bucket, accumulator->psqt[first][bucket], accumulator->psqt[second][bucket],
#endif
        output_sum);
#endif
}
