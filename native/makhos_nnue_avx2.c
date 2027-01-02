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

/* Keep each tier in one translation unit. Dense kernels supply the vector helpers;
 * leaf kernels reuse the sparse L1/L2 pass. */
#if !MAKHOS_NNUE_EXTENDED_ISA
#include "simd/makhos_nnue_avx2_legacy.inl"
#endif /* !MAKHOS_NNUE_EXTENDED_ISA */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SCALAR
#include "simd/makhos_nnue_scalar_eval.inl"
#endif /* MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SCALAR */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_NEON
#include "simd/makhos_nnue_neon.inl"
#endif /* MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_NEON */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41
#include "simd/makhos_nnue_sse41_dense.inl"
#endif /* MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 (dense) */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 && MAKHOS_NNUE_FAST_AVX2 &&              \
    MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1
#include "simd/makhos_nnue_sse41_sparse.inl"
#endif /* SSE41 sparse L1/L2 */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 && MAKHOS_NNUE_FAST_AVX2 &&              \
    MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1 && MAKHOS_SPEEDPACK_V3B
#include "simd/makhos_nnue_sse41_leaf.inl"
#endif /* SSE41 leaf delta */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 && MAKHOS_NNUE_FAST_AVX2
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
    int32_t output_sum_v5 = 0;
    (void)evaluate_accumulator_sums_avx2(model, first, second, bucket, psqt_first, psqt_second,
                                         &output_sum_v5);
    return output_sum_v5;
}
#endif /* MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_SSE41 && MAKHOS_NNUE_FAST_AVX2 */

#if MAKHOS_NNUE_EXTENDED_ISA &&                                                                    \
    (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI || MAKHOS_NNUE_BACKEND_AVX512VNNI)
#include "simd/makhos_nnue_avx2_dense.inl"
#endif /* AVX2 / AVXVNNI / AVX512VNNI (dense) */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI && MAKHOS_NNUE_FAST_AVX2 &&         \
    MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1
#include "simd/makhos_nnue_avx512vnni.inl"
#endif /* AVX512VNNI sparse */

#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI) &&       \
    MAKHOS_NNUE_FAST_AVX2 && MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1
#include "simd/makhos_nnue_avx2_sparse.inl"
#endif /* AVX2 / AVXVNNI sparse L1/L2 */

#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI) &&       \
    MAKHOS_NNUE_FAST_AVX2 && MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1 && MAKHOS_SPEEDPACK_V3B
#include "simd/makhos_nnue_avx2_leaf.inl"
#endif /* AVX2 / AVXVNNI leaf delta */

#if MAKHOS_NNUE_EXTENDED_ISA &&                                                                    \
    (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI || MAKHOS_NNUE_BACKEND_AVX512VNNI) && \
    MAKHOS_NNUE_FAST_AVX2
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
    int32_t output_sum_v5 = 0;
    (void)evaluate_accumulator_sums_avx2(model, first, second, bucket, psqt_first, psqt_second,
                                         &output_sum_v5);
    return output_sum_v5;
}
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
    const size_t bucket =
        v4_piece_king_bucket(accumulator->piece_count[first], accumulator->king_count[first] != 0U);
#if MAKHOS_SPEEDPACK_V4_NNUE && MAKHOS_NNUE_FAST_AVX2
    *output_sum = evaluate_accumulator_sums_sparse_avx2(
        model, accumulator->sums[first], accumulator->sums[second], bucket,
        accumulator->psqt[first][bucket], accumulator->psqt[second][bucket]);
    return 1;
#else
    return evaluate_accumulator_sums_avx2(
        MAKHOS_INC_SCALAR(model), accumulator->sums[first], accumulator->sums[second], bucket,
        accumulator->psqt[first][bucket], accumulator->psqt[second][bucket], output_sum);
#endif
}
