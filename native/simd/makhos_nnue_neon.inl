/*
 * Freed ARM64 / NEON NNUE evaluation kernels (bit-exact with scalar reference).
 *
 * Included by native/makhos_nnue_avx2.c when MAKHOS_NNUE_BACKEND_NEON is active.
 * Supports V1, V2 (U3B2), and V4 (MKNNUE4 Dual CReLU+SCReLU, B=8, Base PSQT)
 * across FT in {256, 384, 512} and H in {32, 64}. Uses ARMv8.2+ SDOT
 * (`vdotq_s32`) when __ARM_FEATURE_DOTPROD is available, with an exact ARMv8.0
 * widening fallback (`vmull_s8` + `vpadalq_s16`).
 */

#define MAKHOS_NEON_PSQT_DIMS PSQT_DIMS

#if MAKHOS_NNUE_U2
static inline int32x4_t neon_dpbusd_s32(int32x4_t acc, int8x16_t u_clamped, int8x16_t w) {
#if defined(__ARM_FEATURE_DOTPROD)
    return vdotq_s32(acc, u_clamped, w);
#else
    /* u_clamped elements are in [0, 127], so signed and unsigned products are identical. */
    int16x8_t p_lo = vmull_s8(vget_low_s8(u_clamped), vget_low_s8(w));
    int16x8_t p_hi = vmull_s8(vget_high_s8(u_clamped), vget_high_s8(w));
    int32x4_t s_lo = vpaddlq_s16(p_lo);
    int32x4_t s_hi = vpaddlq_s16(p_hi);
    return vaddq_s32(acc, vpaddq_s32(s_lo, s_hi));
#endif
}

static inline int32_t dot_u8_s8_neon(const int8_t *MAKHOS_NNUE_RESTRICT a,
                                     const int8_t *MAKHOS_NNUE_RESTRICT b, size_t count) {
    int32x4_t acc = vdupq_n_s32(0);
    size_t i = 0U;
    for (; i + 16U <= count; i += 16U) {
        acc = neon_dpbusd_s32(acc, vld1q_s8(a + i), vld1q_s8(b + i));
    }
    int32_t sum = vaddvq_s32(acc);
    for (; i < count; ++i) {
        sum += (int32_t)a[i] * (int32_t)b[i];
    }
    return sum;
}

static inline int16x8_t nnue_load_ft8_neon(const int16_t *p) {
    return vld1q_s16(p);
}

#if MAKHOS_NNUE_V9
static inline int16x8_t nnue_load_pair8_neon(const int8_t *p) {
    return vshlq_n_s16(vmovl_s8(vld1_s8(p)), 2);
}
#endif

static inline int16x8_t nnue_pairwise_neon(int16x8_t a, int16x8_t b) {
    return vqrdmulhq_s16(vshlq_n_s16(a, 4), b);
}

static void activate_accumulator_u2_neon(const int16_t *MAKHOS_NNUE_RESTRICT input,
                                         int8_t *MAKHOS_NNUE_RESTRICT output) {
    const int16x8_t zero = vdupq_n_s16(0);
    const int16x8_t max_v = vdupq_n_s16(FEATURE_SCALE - 1);
    for (size_t column = 0U; column < PAIR_WIDTH; column += 16U) {
        int16x8_t a0 = vminq_s16(vmaxq_s16(vld1q_s16(input + column + 0U), zero), max_v);
        int16x8_t b0 =
            vminq_s16(vmaxq_s16(vld1q_s16(input + PAIR_WIDTH + column + 0U), zero), max_v);
        int16x8_t a1 = vminq_s16(vmaxq_s16(vld1q_s16(input + column + 8U), zero), max_v);
        int16x8_t b1 =
            vminq_s16(vmaxq_s16(vld1q_s16(input + PAIR_WIDTH + column + 8U), zero), max_v);
        int16x8_t p0 = nnue_pairwise_neon(a0, b0);
        int16x8_t p1 = nnue_pairwise_neon(a1, b1);
        int8x16_t packed = vcombine_s8(vqmovn_s16(p0), vqmovn_s16(p1));
        vst1q_s8(output + column, packed);
    }
}

static int evaluate_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                          const int16_t first[FEATURE_WIDTH],
                                          const int16_t second[FEATURE_WIDTH], size_t bucket,
                                          int32_t psqt_first, int32_t psqt_second,
                                          int32_t *output_sum) {
    int8_t features[HIDDEN_INPUT_WIDTH];
    activate_accumulator_u2_neon(first, features);
    activate_accumulator_u2_neon(second, features + PAIR_WIDTH);

    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        int32_t sum =
            model->hidden_bias[bucket][row] +
            dot_u8_s8_neon(features, model->hidden_weights[bucket][row], HIDDEN_INPUT_WIDTH);
        hidden[row] = u2_crelu_l1(sum);
    }
#if defined(MAKHOS_NNUE_V5) && MAKHOS_NNUE_V5
    int8_t h1_dual[HIDDEN1_DUAL_WIDTH];
    for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
        h1_dual[row] = hidden[row];
        h1_dual[HIDDEN_WIDTH + row] = u4_screlu_from_crelu(hidden[row]);
    }
    int8_t h2[HIDDEN2_WIDTH];
    for (size_t row = 0U; row < HIDDEN2_WIDTH; ++row) {
        int32_t sum = model->l2_bias[bucket][row] +
                      dot_u8_s8_neon(h1_dual, model->l2_weights[bucket][row], HIDDEN1_DUAL_WIDTH);
        h2[row] = u2_crelu_l1(sum);
    }
    int32_t l2 =
        model->output_bias[bucket] +
        dot_u8_s8_neon(h2, model->output_weights[bucket], HIDDEN2_WIDTH) +
        dot_u8_s8_neon(h1_dual, model->output_weights[bucket] + HIDDEN2_WIDTH, HIDDEN1_DUAL_WIDTH);
#else
    int32_t l2 = model->output_bias[bucket] +
                 dot_u8_s8_neon(hidden, model->output_weights[bucket], HIDDEN_WIDTH);
#if defined(MAKHOS_NNUE_V4) && MAKHOS_NNUE_V4
    {
        int8_t screlu_h[HIDDEN_WIDTH];
        for (size_t row = 0U; row < HIDDEN_WIDTH; ++row) {
            screlu_h[row] = u4_screlu_from_crelu(hidden[row]);
        }
        l2 += dot_u8_s8_neon(screlu_h, model->output_weights[bucket] + HIDDEN_WIDTH, HIDDEN_WIDTH);
    }
#endif
#endif
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    *output_sum = l2 + psqt_term;
    return 1;
}
#else
static int evaluate_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                          const int16_t first[FEATURE_WIDTH],
                                          const int16_t second[FEATURE_WIDTH],
                                          int32_t *output_sum) {
    return evaluate_accumulator_sums(model, first, second, output_sum);
}
#endif

#if MAKHOS_NNUE_FAST_AVX2
#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_SPARSE_L1
static inline uint64_t
activate_accumulator_u2_neon_sparse(const int16_t *MAKHOS_NNUE_RESTRICT input,
                                    int8_t *MAKHOS_NNUE_RESTRICT output) {
    static const uint32_t MASK_BITS[4] = {1U, 2U, 4U, 8U};
    const int16x8_t zero = vdupq_n_s16(0);
    const int16x8_t max_v = vdupq_n_s16(FEATURE_SCALE - 1);
    const uint32x4_t bit_w = vld1q_u32(MASK_BITS);
    uint64_t nz_mask = 0U;
    for (size_t column = 0U; column < PAIR_WIDTH; column += 16U) {
        int16x8_t a0 = vminq_s16(vmaxq_s16(vld1q_s16(input + column + 0U), zero), max_v);
        int16x8_t b0 =
            vminq_s16(vmaxq_s16(vld1q_s16(input + PAIR_WIDTH + column + 0U), zero), max_v);
        int16x8_t a1 = vminq_s16(vmaxq_s16(vld1q_s16(input + column + 8U), zero), max_v);
        int16x8_t b1 =
            vminq_s16(vmaxq_s16(vld1q_s16(input + PAIR_WIDTH + column + 8U), zero), max_v);
        int16x8_t p0 = nnue_pairwise_neon(a0, b0);
        int16x8_t p1 = nnue_pairwise_neon(a1, b1);
        int8x16_t packed = vcombine_s8(vqmovn_s16(p0), vqmovn_s16(p1));
        vst1q_s8(output + column, packed);
        uint32x4_t u32 = vreinterpretq_u32_s8(packed);
        uint32x4_t nz4 = vtstq_u32(u32, u32);
        uint32_t nz = vaddvq_u32(vandq_u32(nz4, bit_w));
        nz_mask |= (uint64_t)nz << (column >> 2U);
    }
    return nz_mask;
}

static inline int32_t
evaluate_sparse_l1_l2_neon(const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
                           const int32_t *MAKHOS_NNUE_RESTRICT features_i32, uint64_t lo_nz,
                           uint64_t hi_nz, size_t bucket, int32_t psqt_first, int32_t psqt_second) {
#if MAKHOS_SPEEDPACK_V4_NNUE
    _Static_assert(HIDDEN_WIDTH == 32 && HIDDEN2_WIDTH == 16,
                   "SpeedPackV4 NEON expects H1=32, H2=16");
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    const int32_t *bias = inc_model->hidden_bias[bucket];
    const int32x4_t zero32 = vdupq_n_s32(0);
    const int32x4_t max_l1 = vdupq_n_s32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const int32x4_t rnd64 = vdupq_n_s32(64);
    int32x4_t acc0 = vld1q_s32(bias + 0U);
    int32x4_t acc1 = vld1q_s32(bias + 4U);
    int32x4_t acc2 = vld1q_s32(bias + 8U);
    int32x4_t acc3 = vld1q_s32(bias + 12U);
    int32x4_t acc4 = vld1q_s32(bias + 16U);
    int32x4_t acc5 = vld1q_s32(bias + 20U);
    int32x4_t acc6 = vld1q_s32(bias + 24U);
    int32x4_t acc7 = vld1q_s32(bias + 28U);

    while (lo_nz != 0U && hi_nz != 0U) {
        uint32_t k0 = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        uint32_t k1 = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        int8x16_t x0 = vreinterpretq_s8_s32(vdupq_n_s32(features_i32[k0]));
        int8x16_t x1 = vreinterpretq_s8_s32(vdupq_n_s32(features_i32[k1]));
        const int8_t *w0 = &hw_t[k0][0][0];
        const int8_t *w1 = &hw_t[k1][0][0];
        acc0 = neon_dpbusd_s32(acc0, x0, vld1q_s8(w0 + 0U));
        acc1 = neon_dpbusd_s32(acc1, x0, vld1q_s8(w0 + 16U));
        acc2 = neon_dpbusd_s32(acc2, x0, vld1q_s8(w0 + 32U));
        acc3 = neon_dpbusd_s32(acc3, x0, vld1q_s8(w0 + 48U));
        acc4 = neon_dpbusd_s32(acc4, x0, vld1q_s8(w0 + 64U));
        acc5 = neon_dpbusd_s32(acc5, x0, vld1q_s8(w0 + 80U));
        acc6 = neon_dpbusd_s32(acc6, x0, vld1q_s8(w0 + 96U));
        acc7 = neon_dpbusd_s32(acc7, x0, vld1q_s8(w0 + 112U));
        acc0 = neon_dpbusd_s32(acc0, x1, vld1q_s8(w1 + 0U));
        acc1 = neon_dpbusd_s32(acc1, x1, vld1q_s8(w1 + 16U));
        acc2 = neon_dpbusd_s32(acc2, x1, vld1q_s8(w1 + 32U));
        acc3 = neon_dpbusd_s32(acc3, x1, vld1q_s8(w1 + 48U));
        acc4 = neon_dpbusd_s32(acc4, x1, vld1q_s8(w1 + 64U));
        acc5 = neon_dpbusd_s32(acc5, x1, vld1q_s8(w1 + 80U));
        acc6 = neon_dpbusd_s32(acc6, x1, vld1q_s8(w1 + 96U));
        acc7 = neon_dpbusd_s32(acc7, x1, vld1q_s8(w1 + 112U));
    }
    while (lo_nz != 0U) {
        uint32_t k = makhos_nnue_ctz64(lo_nz);
        lo_nz &= lo_nz - UINT64_C(1);
        int8x16_t x = vreinterpretq_s8_s32(vdupq_n_s32(features_i32[k]));
        const int8_t *w = &hw_t[k][0][0];
        acc0 = neon_dpbusd_s32(acc0, x, vld1q_s8(w + 0U));
        acc1 = neon_dpbusd_s32(acc1, x, vld1q_s8(w + 16U));
        acc2 = neon_dpbusd_s32(acc2, x, vld1q_s8(w + 32U));
        acc3 = neon_dpbusd_s32(acc3, x, vld1q_s8(w + 48U));
        acc4 = neon_dpbusd_s32(acc4, x, vld1q_s8(w + 64U));
        acc5 = neon_dpbusd_s32(acc5, x, vld1q_s8(w + 80U));
        acc6 = neon_dpbusd_s32(acc6, x, vld1q_s8(w + 96U));
        acc7 = neon_dpbusd_s32(acc7, x, vld1q_s8(w + 112U));
    }
    while (hi_nz != 0U) {
        uint32_t k = (uint32_t)PAIR_CHUNKS + makhos_nnue_ctz64(hi_nz);
        hi_nz &= hi_nz - UINT64_C(1);
        int8x16_t x = vreinterpretq_s8_s32(vdupq_n_s32(features_i32[k]));
        const int8_t *w = &hw_t[k][0][0];
        acc0 = neon_dpbusd_s32(acc0, x, vld1q_s8(w + 0U));
        acc1 = neon_dpbusd_s32(acc1, x, vld1q_s8(w + 16U));
        acc2 = neon_dpbusd_s32(acc2, x, vld1q_s8(w + 32U));
        acc3 = neon_dpbusd_s32(acc3, x, vld1q_s8(w + 48U));
        acc4 = neon_dpbusd_s32(acc4, x, vld1q_s8(w + 64U));
        acc5 = neon_dpbusd_s32(acc5, x, vld1q_s8(w + 80U));
        acc6 = neon_dpbusd_s32(acc6, x, vld1q_s8(w + 96U));
        acc7 = neon_dpbusd_s32(acc7, x, vld1q_s8(w + 112U));
    }

    acc0 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc0, zero32), max_l1), rnd64), 7);
    acc1 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc1, zero32), max_l1), rnd64), 7);
    acc2 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc2, zero32), max_l1), rnd64), 7);
    acc3 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc3, zero32), max_l1), rnd64), 7);
    acc4 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc4, zero32), max_l1), rnd64), 7);
    acc5 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc5, zero32), max_l1), rnd64), 7);
    acc6 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc6, zero32), max_l1), rnd64), 7);
    acc7 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc7, zero32), max_l1), rnd64), 7);

    int16x8_t p01 = vcombine_s16(vqmovn_s32(acc0), vqmovn_s32(acc1));
    int16x8_t p23 = vcombine_s16(vqmovn_s32(acc2), vqmovn_s32(acc3));
    int16x8_t p45 = vcombine_s16(vqmovn_s32(acc4), vqmovn_s32(acc5));
    int16x8_t p67 = vcombine_s16(vqmovn_s32(acc6), vqmovn_s32(acc7));
    int8x16_t h_lo = vcombine_s8(vqmovn_s16(p01), vqmovn_s16(p23));
    int8x16_t h_hi = vcombine_s8(vqmovn_s16(p45), vqmovn_s16(p67));

    const int16x8_t rnd64_16 = vdupq_n_s16(64);
    int16x8_t s01 = vshrq_n_s16(vaddq_s16(vmulq_s16(p01, p01), rnd64_16), 7);
    int16x8_t s23 = vshrq_n_s16(vaddq_s16(vmulq_s16(p23, p23), rnd64_16), 7);
    int16x8_t s45 = vshrq_n_s16(vaddq_s16(vmulq_s16(p45, p45), rnd64_16), 7);
    int16x8_t s67 = vshrq_n_s16(vaddq_s16(vmulq_s16(p67, p67), rnd64_16), 7);
    int8x16_t sh_lo = vcombine_s8(vqmovn_s16(s01), vqmovn_s16(s23));
    int8x16_t sh_hi = vcombine_s8(vqmovn_s16(s45), vqmovn_s16(s67));

    /* Branchless in-register transposed L2: 0 store-to-load stalls, 0 vaddvq_s32 in L2! */
    const int32_t *l2_b = inc_model->l2_bias[bucket];
    int32x4_t l2_0 = vld1q_s32(l2_b + 0U);
    int32x4_t l2_1 = vld1q_s32(l2_b + 4U);
    int32x4_t l2_2 = vld1q_s32(l2_b + 8U);
    int32x4_t l2_3 = vld1q_s32(l2_b + 12U);
    const int8_t (*l2_t)[HIDDEN2_WIDTH][4U] = inc_model->l2_weights_t[bucket];
    int32x4_t hc_lo = vreinterpretq_s32_s8(h_lo);
    int32x4_t hc_hi = vreinterpretq_s32_s8(h_hi);
    int32x4_t hs_lo = vreinterpretq_s32_s8(sh_lo);
    int32x4_t hs_hi = vreinterpretq_s32_s8(sh_hi);
#define V4_NEON_L2_STEP(HC, HS, LANE, CIDX)                                                        \
    do {                                                                                           \
        int8x16_t xc_ = vreinterpretq_s8_s32(vdupq_laneq_s32((HC), (LANE)));                       \
        int8x16_t xs_ = vreinterpretq_s8_s32(vdupq_laneq_s32((HS), (LANE)));                       \
        const int8_t *wc_ = &l2_t[(CIDX)][0][0];                                                   \
        const int8_t *ws_ = &l2_t[8U + (CIDX)][0][0];                                              \
        l2_0 = neon_dpbusd_s32(l2_0, xc_, vld1q_s8(wc_ + 0U));                                     \
        l2_1 = neon_dpbusd_s32(l2_1, xc_, vld1q_s8(wc_ + 16U));                                    \
        l2_2 = neon_dpbusd_s32(l2_2, xc_, vld1q_s8(wc_ + 32U));                                    \
        l2_3 = neon_dpbusd_s32(l2_3, xc_, vld1q_s8(wc_ + 48U));                                    \
        l2_0 = neon_dpbusd_s32(l2_0, xs_, vld1q_s8(ws_ + 0U));                                     \
        l2_1 = neon_dpbusd_s32(l2_1, xs_, vld1q_s8(ws_ + 16U));                                    \
        l2_2 = neon_dpbusd_s32(l2_2, xs_, vld1q_s8(ws_ + 32U));                                    \
        l2_3 = neon_dpbusd_s32(l2_3, xs_, vld1q_s8(ws_ + 48U));                                    \
    } while (0)
    V4_NEON_L2_STEP(hc_lo, hs_lo, 0, 0U);
    V4_NEON_L2_STEP(hc_lo, hs_lo, 1, 1U);
    V4_NEON_L2_STEP(hc_lo, hs_lo, 2, 2U);
    V4_NEON_L2_STEP(hc_lo, hs_lo, 3, 3U);
    V4_NEON_L2_STEP(hc_hi, hs_hi, 0, 4U);
    V4_NEON_L2_STEP(hc_hi, hs_hi, 1, 5U);
    V4_NEON_L2_STEP(hc_hi, hs_hi, 2, 6U);
    V4_NEON_L2_STEP(hc_hi, hs_hi, 3, 7U);
#undef V4_NEON_L2_STEP
    l2_0 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(l2_0, zero32), max_l1), rnd64), 7);
    l2_1 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(l2_1, zero32), max_l1), rnd64), 7);
    l2_2 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(l2_2, zero32), max_l1), rnd64), 7);
    l2_3 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(l2_3, zero32), max_l1), rnd64), 7);
    int8x16_t h2_vec = vcombine_s8(vqmovn_s16(vcombine_s16(vqmovn_s32(l2_0), vqmovn_s32(l2_1))),
                                   vqmovn_s16(vcombine_s16(vqmovn_s32(l2_2), vqmovn_s32(l2_3))));
    const int8_t *ow = inc_model->output_weights_perm[bucket];
    int32x4_t out_sum = neon_dpbusd_s32(zero32, h2_vec, vld1q_s8(ow + 0U));
    out_sum = neon_dpbusd_s32(out_sum, h_lo, vld1q_s8(ow + 16U));
    out_sum = neon_dpbusd_s32(out_sum, h_hi, vld1q_s8(ow + 32U));
    out_sum = neon_dpbusd_s32(out_sum, sh_lo, vld1q_s8(ow + 48U));
    out_sum = neon_dpbusd_s32(out_sum, sh_hi, vld1q_s8(ow + 64U));
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return inc_model->output_bias[bucket] + vaddvq_s32(out_sum) + psqt_term;
#else
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    const int8_t (*hw_t)[HIDDEN_WIDTH][4U] = inc_model->hidden_weights_t[bucket];
    const int32x4_t zero32 = vdupq_n_s32(0);
    const int32x4_t max_l1 = vdupq_n_s32(ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    const int32x4_t rnd64 = vdupq_n_s32(64);
    int32x4_t out_sum = vdupq_n_s32(0);

    for (size_t row_base = 0U; row_base < HIDDEN_WIDTH; row_base += 32U) {
        const int32_t *bias = model->hidden_bias[bucket] + row_base;
        int32x4_t acc0 = vld1q_s32(bias + 0U);
        int32x4_t acc1 = vld1q_s32(bias + 4U);
        int32x4_t acc2 = vld1q_s32(bias + 8U);
        int32x4_t acc3 = vld1q_s32(bias + 12U);
        int32x4_t acc4 = vld1q_s32(bias + 16U);
        int32x4_t acc5 = vld1q_s32(bias + 20U);
        int32x4_t acc6 = vld1q_s32(bias + 24U);
        int32x4_t acc7 = vld1q_s32(bias + 28U);

        uint64_t mask = lo_nz;
        for (size_t half = 0U; half < 2U; ++half) {
            const uint32_t chunk_off = half == 0U ? 0U : (uint32_t)PAIR_CHUNKS;
            while (mask != 0U) {
                uint32_t k = chunk_off + makhos_nnue_ctz64(mask);
                mask &= mask - UINT64_C(1);
                int8x16_t x = vreinterpretq_s8_s32(vdupq_n_s32(features_i32[k]));
                const int8_t *w = &hw_t[k][row_base][0];
                acc0 = neon_dpbusd_s32(acc0, x, vld1q_s8(w + 0U));
                acc1 = neon_dpbusd_s32(acc1, x, vld1q_s8(w + 16U));
                acc2 = neon_dpbusd_s32(acc2, x, vld1q_s8(w + 32U));
                acc3 = neon_dpbusd_s32(acc3, x, vld1q_s8(w + 48U));
                acc4 = neon_dpbusd_s32(acc4, x, vld1q_s8(w + 64U));
                acc5 = neon_dpbusd_s32(acc5, x, vld1q_s8(w + 80U));
                acc6 = neon_dpbusd_s32(acc6, x, vld1q_s8(w + 96U));
                acc7 = neon_dpbusd_s32(acc7, x, vld1q_s8(w + 112U));
            }
            mask = hi_nz;
        }

        acc0 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc0, zero32), max_l1), rnd64), 7);
        acc1 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc1, zero32), max_l1), rnd64), 7);
        acc2 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc2, zero32), max_l1), rnd64), 7);
        acc3 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc3, zero32), max_l1), rnd64), 7);
        acc4 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc4, zero32), max_l1), rnd64), 7);
        acc5 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc5, zero32), max_l1), rnd64), 7);
        acc6 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc6, zero32), max_l1), rnd64), 7);
        acc7 = vshrq_n_s32(vaddq_s32(vminq_s32(vmaxq_s32(acc7, zero32), max_l1), rnd64), 7);

        int16x8_t p01 = vcombine_s16(vqmovn_s32(acc0), vqmovn_s32(acc1));
        int16x8_t p23 = vcombine_s16(vqmovn_s32(acc2), vqmovn_s32(acc3));
        int16x8_t p45 = vcombine_s16(vqmovn_s32(acc4), vqmovn_s32(acc5));
        int16x8_t p67 = vcombine_s16(vqmovn_s32(acc6), vqmovn_s32(acc7));

        int8x16_t h_lo = vcombine_s8(vqmovn_s16(p01), vqmovn_s16(p23));
        int8x16_t h_hi = vcombine_s8(vqmovn_s16(p45), vqmovn_s16(p67));

#if defined(MAKHOS_NNUE_V5) && MAKHOS_NNUE_V5
        {
            const int16x8_t rnd64_16 = vdupq_n_s16(64);
            int16x8_t s01 = vshrq_n_s16(vaddq_s16(vmulq_s16(p01, p01), rnd64_16), 7);
            int16x8_t s23 = vshrq_n_s16(vaddq_s16(vmulq_s16(p23, p23), rnd64_16), 7);
            int16x8_t s45 = vshrq_n_s16(vaddq_s16(vmulq_s16(p45, p45), rnd64_16), 7);
            int16x8_t s67 = vshrq_n_s16(vaddq_s16(vmulq_s16(p67, p67), rnd64_16), 7);
            int8x16_t sh_lo = vcombine_s8(vqmovn_s16(s01), vqmovn_s16(s23));
            int8x16_t sh_hi = vcombine_s8(vqmovn_s16(s45), vqmovn_s16(s67));
            int8_t h2[HIDDEN2_WIDTH];
            for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
                const int8_t *w2 = model->l2_weights[bucket][r2];
                int32x4_t a = vdupq_n_s32(0);
                a = neon_dpbusd_s32(a, h_lo, vld1q_s8(w2 + 0U));
                a = neon_dpbusd_s32(a, h_hi, vld1q_s8(w2 + 16U));
                a = neon_dpbusd_s32(a, sh_lo, vld1q_s8(w2 + 32U));
                a = neon_dpbusd_s32(a, sh_hi, vld1q_s8(w2 + 48U));
                h2[r2] = u2_crelu_l1(model->l2_bias[bucket][r2] + vaddvq_s32(a));
            }
            const int8_t *ow = model->output_weights[bucket];
            out_sum = neon_dpbusd_s32(out_sum, vld1q_s8(h2), vld1q_s8(ow + 0U));
            out_sum = neon_dpbusd_s32(out_sum, h_lo, vld1q_s8(ow + 16U));
            out_sum = neon_dpbusd_s32(out_sum, h_hi, vld1q_s8(ow + 32U));
            out_sum = neon_dpbusd_s32(out_sum, sh_lo, vld1q_s8(ow + 48U));
            out_sum = neon_dpbusd_s32(out_sum, sh_hi, vld1q_s8(ow + 64U));
        }
#else
        const int8_t *ow = model->output_weights[bucket] + row_base;
        out_sum = neon_dpbusd_s32(out_sum, h_lo, vld1q_s8(ow + 0U));
        out_sum = neon_dpbusd_s32(out_sum, h_hi, vld1q_s8(ow + 16U));
#if defined(MAKHOS_NNUE_V4) && MAKHOS_NNUE_V4
        {
            const int16x8_t rnd64_16 = vdupq_n_s16(64);
            int16x8_t s01 = vshrq_n_s16(vaddq_s16(vmulq_s16(p01, p01), rnd64_16), 7);
            int16x8_t s23 = vshrq_n_s16(vaddq_s16(vmulq_s16(p23, p23), rnd64_16), 7);
            int16x8_t s45 = vshrq_n_s16(vaddq_s16(vmulq_s16(p45, p45), rnd64_16), 7);
            int16x8_t s67 = vshrq_n_s16(vaddq_s16(vmulq_s16(p67, p67), rnd64_16), 7);
            int8x16_t sh_lo = vcombine_s8(vqmovn_s16(s01), vqmovn_s16(s23));
            int8x16_t sh_hi = vcombine_s8(vqmovn_s16(s45), vqmovn_s16(s67));
            const int8_t *sw = model->output_weights[bucket] + HIDDEN_WIDTH + row_base;
            out_sum = neon_dpbusd_s32(out_sum, sh_lo, vld1q_s8(sw + 0U));
            out_sum = neon_dpbusd_s32(out_sum, sh_hi, vld1q_s8(sw + 16U));
        }
#endif
#endif
    }

    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    return model->output_bias[bucket] + vaddvq_s32(out_sum) + psqt_term;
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
    uint64_t lo_nz = activate_accumulator_u2_neon_sparse(first, features.i8);
    uint64_t hi_nz = activate_accumulator_u2_neon_sparse(second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_neon(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                      psqt_second);
}

#if MAKHOS_SPEEDPACK_V3B
#define MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL 1
#if MAKHOS_SPEEDPACK_V4_NNUE
static inline uint64_t activate_leaf_delta_u2_neon_sparse_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent, const uint16_t *MAKHOS_NNUE_RESTRICT removed,
    uint32_t rem_base_end, uint32_t removed_count, const uint16_t *MAKHOS_NNUE_RESTRICT added,
    uint32_t add_base_end, uint32_t added_count, size_t bucket,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    _Static_assert(PAIR_WIDTH % 32 == 0,
                   "NEON leaf-delta sparse activation requires PAIR_WIDTH % 32 == 0");
    static const uint32_t MASK_BITS[4] = {1U, 2U, 4U, 8U};
    const int16x8_t zero = vdupq_n_s16(0);
    const int16x8_t max_v = vdupq_n_s16(FEATURE_SCALE - 1);
    const uint32x4_t bit_w = vld1q_u32(MASK_BITS);
    int32_t psqt_val = *psqt_io;
    for (uint32_t i = 0U; i < rem_base_end; ++i) {
        psqt_val -= inc_model->psqt_weights[removed[i]][bucket];
    }
    for (uint32_t i = 0U; i < add_base_end; ++i) {
        psqt_val += inc_model->psqt_weights[added[i]][bucket];
    }
    uint64_t nz_mask = 0U;
    for (size_t base = 0U; base < PAIR_WIDTH; base += 32U) {
        int16x8_t a0 = vld1q_s16(parent + base + 0U);
        int16x8_t a1 = vld1q_s16(parent + base + 8U);
        int16x8_t a2 = vld1q_s16(parent + base + 16U);
        int16x8_t a3 = vld1q_s16(parent + base + 24U);
        int16x8_t b0 = vld1q_s16(parent + PAIR_WIDTH + base + 0U);
        int16x8_t b1 = vld1q_s16(parent + PAIR_WIDTH + base + 8U);
        int16x8_t b2 = vld1q_s16(parent + PAIR_WIDTH + base + 16U);
        int16x8_t b3 = vld1q_s16(parent + PAIR_WIDTH + base + 24U);
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]];
            a0 = vsubq_s16(a0, vld1q_s16(w + base + 0U));
            a1 = vsubq_s16(a1, vld1q_s16(w + base + 8U));
            a2 = vsubq_s16(a2, vld1q_s16(w + base + 16U));
            a3 = vsubq_s16(a3, vld1q_s16(w + base + 24U));
            b0 = vsubq_s16(b0, vld1q_s16(w + PAIR_WIDTH + base + 0U));
            b1 = vsubq_s16(b1, vld1q_s16(w + PAIR_WIDTH + base + 8U));
            b2 = vsubq_s16(b2, vld1q_s16(w + PAIR_WIDTH + base + 16U));
            b3 = vsubq_s16(b3, vld1q_s16(w + PAIR_WIDTH + base + 24U));
        }
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]];
            a0 = vaddq_s16(a0, vld1q_s16(w + base + 0U));
            a1 = vaddq_s16(a1, vld1q_s16(w + base + 8U));
            a2 = vaddq_s16(a2, vld1q_s16(w + base + 16U));
            a3 = vaddq_s16(a3, vld1q_s16(w + base + 24U));
            b0 = vaddq_s16(b0, vld1q_s16(w + PAIR_WIDTH + base + 0U));
            b1 = vaddq_s16(b1, vld1q_s16(w + PAIR_WIDTH + base + 8U));
            b2 = vaddq_s16(b2, vld1q_s16(w + PAIR_WIDTH + base + 16U));
            b3 = vaddq_s16(b3, vld1q_s16(w + PAIR_WIDTH + base + 24U));
        }
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS];
            a0 = vsubq_s16(a0, nnue_load_pair8_neon(w + base + 0U));
            a1 = vsubq_s16(a1, nnue_load_pair8_neon(w + base + 8U));
            a2 = vsubq_s16(a2, nnue_load_pair8_neon(w + base + 16U));
            a3 = vsubq_s16(a3, nnue_load_pair8_neon(w + base + 24U));
            b0 = vsubq_s16(b0, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 0U));
            b1 = vsubq_s16(b1, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 8U));
            b2 = vsubq_s16(b2, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 16U));
            b3 = vsubq_s16(b3, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 24U));
        }
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS];
            a0 = vaddq_s16(a0, nnue_load_pair8_neon(w + base + 0U));
            a1 = vaddq_s16(a1, nnue_load_pair8_neon(w + base + 8U));
            a2 = vaddq_s16(a2, nnue_load_pair8_neon(w + base + 16U));
            a3 = vaddq_s16(a3, nnue_load_pair8_neon(w + base + 24U));
            b0 = vaddq_s16(b0, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 0U));
            b1 = vaddq_s16(b1, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 8U));
            b2 = vaddq_s16(b2, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 16U));
            b3 = vaddq_s16(b3, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 24U));
        }
        a0 = vminq_s16(vmaxq_s16(a0, zero), max_v);
        b0 = vminq_s16(vmaxq_s16(b0, zero), max_v);
        a1 = vminq_s16(vmaxq_s16(a1, zero), max_v);
        b1 = vminq_s16(vmaxq_s16(b1, zero), max_v);
        a2 = vminq_s16(vmaxq_s16(a2, zero), max_v);
        b2 = vminq_s16(vmaxq_s16(b2, zero), max_v);
        a3 = vminq_s16(vmaxq_s16(a3, zero), max_v);
        b3 = vminq_s16(vmaxq_s16(b3, zero), max_v);

        int8x16_t pk0 = vcombine_s8(vqmovn_s16(nnue_pairwise_neon(a0, b0)),
                                    vqmovn_s16(nnue_pairwise_neon(a1, b1)));
        int8x16_t pk1 = vcombine_s8(vqmovn_s16(nnue_pairwise_neon(a2, b2)),
                                    vqmovn_s16(nnue_pairwise_neon(a3, b3)));
        vst1q_s8(output + base + 0U, pk0);
        vst1q_s8(output + base + 16U, pk1);

        uint32x4_t u0 = vreinterpretq_u32_s8(pk0);
        uint32x4_t u1 = vreinterpretq_u32_s8(pk1);
        uint32_t nz0 = vaddvq_u32(vandq_u32(vtstq_u32(u0, u0), bit_w));
        uint32_t nz1 = vaddvq_u32(vandq_u32(vtstq_u32(u1, u1), bit_w));
        nz_mask |= (uint64_t)nz0 << (base >> 2U);
        nz_mask |= (uint64_t)nz1 << ((base + 16U) >> 2U);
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
    uint64_t lo_nz = activate_leaf_delta_u2_neon_sparse_v4(
        inc_model, parent_first, rem_first, rc_base_first, rc_first, add_first, ac_base_first,
        ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_neon_sparse_v4(
        inc_model, parent_second, rem_second, rc_base_second, rc_second, add_second, ac_base_second,
        ac_second, bucket, &psqt_second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_neon(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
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
static inline uint64_t activate_leaf_delta_u2_neon_sparse(
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT parent,
    const uint16_t *MAKHOS_NNUE_RESTRICT removed, uint32_t removed_count,
    const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t added_count, size_t bucket,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    _Static_assert(PAIR_WIDTH % 32 == 0,
                   "NEON leaf-delta sparse activation requires PAIR_WIDTH % 32 == 0");
    static const uint32_t MASK_BITS[4] = {1U, 2U, 4U, 8U};
    const int16x8_t zero = vdupq_n_s16(0);
    const int16x8_t max_v = vdupq_n_s16(FEATURE_SCALE - 1);
    const uint32x4_t bit_w = vld1q_u32(MASK_BITS);
    int32_t psqt_val = *psqt_io;
    for (uint32_t i = 0U; i < removed_count; ++i) {
        const uint16_t f = removed[i];
#if (defined(MAKHOS_NNUE_V4) && MAKHOS_NNUE_V4) || (defined(MAKHOS_NNUE_V5) && MAKHOS_NNUE_V5)
        if (f >= MAKHOS_NEON_PSQT_DIMS) break;
#else
        if (f >= MAKHOS_NEON_PSQT_DIMS) continue;
#endif
        psqt_val -= model->psqt_weights[f][bucket];
    }
    for (uint32_t i = 0U; i < added_count; ++i) {
        const uint16_t f = added[i];
#if (defined(MAKHOS_NNUE_V4) && MAKHOS_NNUE_V4) || (defined(MAKHOS_NNUE_V5) && MAKHOS_NNUE_V5)
        if (f >= MAKHOS_NEON_PSQT_DIMS) break;
#else
        if (f >= MAKHOS_NEON_PSQT_DIMS) continue;
#endif
        psqt_val += model->psqt_weights[f][bucket];
    }
    uint64_t nz_mask = 0U;
    for (size_t base = 0U; base < PAIR_WIDTH; base += 32U) {
        int16x8_t a0 = vld1q_s16(parent + base + 0U);
        int16x8_t a1 = vld1q_s16(parent + base + 8U);
        int16x8_t a2 = vld1q_s16(parent + base + 16U);
        int16x8_t a3 = vld1q_s16(parent + base + 24U);
        int16x8_t b0 = vld1q_s16(parent + PAIR_WIDTH + base + 0U);
        int16x8_t b1 = vld1q_s16(parent + PAIR_WIDTH + base + 8U);
        int16x8_t b2 = vld1q_s16(parent + PAIR_WIDTH + base + 16U);
        int16x8_t b3 = vld1q_s16(parent + PAIR_WIDTH + base + 24U);
        for (uint32_t i = 0U; i < removed_count; ++i) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[i];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = vsubq_s16(a0, vld1q_s16(w + base + 0U));
                a1 = vsubq_s16(a1, vld1q_s16(w + base + 8U));
                a2 = vsubq_s16(a2, vld1q_s16(w + base + 16U));
                a3 = vsubq_s16(a3, vld1q_s16(w + base + 24U));
                b0 = vsubq_s16(b0, vld1q_s16(w + PAIR_WIDTH + base + 0U));
                b1 = vsubq_s16(b1, vld1q_s16(w + PAIR_WIDTH + base + 8U));
                b2 = vsubq_s16(b2, vld1q_s16(w + PAIR_WIDTH + base + 16U));
                b3 = vsubq_s16(b3, vld1q_s16(w + PAIR_WIDTH + base + 24U));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = vsubq_s16(a0, nnue_load_pair8_neon(w + base + 0U));
                a1 = vsubq_s16(a1, nnue_load_pair8_neon(w + base + 8U));
                a2 = vsubq_s16(a2, nnue_load_pair8_neon(w + base + 16U));
                a3 = vsubq_s16(a3, nnue_load_pair8_neon(w + base + 24U));
                b0 = vsubq_s16(b0, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 0U));
                b1 = vsubq_s16(b1, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 8U));
                b2 = vsubq_s16(b2, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 16U));
                b3 = vsubq_s16(b3, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 24U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[i]];
            a0 = vsubq_s16(a0, nnue_load_ft8_neon(w + base + 0U));
            a1 = vsubq_s16(a1, nnue_load_ft8_neon(w + base + 8U));
            a2 = vsubq_s16(a2, nnue_load_ft8_neon(w + base + 16U));
            a3 = vsubq_s16(a3, nnue_load_ft8_neon(w + base + 24U));
            b0 = vsubq_s16(b0, nnue_load_ft8_neon(w + PAIR_WIDTH + base + 0U));
            b1 = vsubq_s16(b1, nnue_load_ft8_neon(w + PAIR_WIDTH + base + 8U));
            b2 = vsubq_s16(b2, nnue_load_ft8_neon(w + PAIR_WIDTH + base + 16U));
            b3 = vsubq_s16(b3, nnue_load_ft8_neon(w + PAIR_WIDTH + base + 24U));
#endif
        }
        for (uint32_t i = 0U; i < added_count; ++i) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[i];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = vaddq_s16(a0, vld1q_s16(w + base + 0U));
                a1 = vaddq_s16(a1, vld1q_s16(w + base + 8U));
                a2 = vaddq_s16(a2, vld1q_s16(w + base + 16U));
                a3 = vaddq_s16(a3, vld1q_s16(w + base + 24U));
                b0 = vaddq_s16(b0, vld1q_s16(w + PAIR_WIDTH + base + 0U));
                b1 = vaddq_s16(b1, vld1q_s16(w + PAIR_WIDTH + base + 8U));
                b2 = vaddq_s16(b2, vld1q_s16(w + PAIR_WIDTH + base + 16U));
                b3 = vaddq_s16(b3, vld1q_s16(w + PAIR_WIDTH + base + 24U));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = vaddq_s16(a0, nnue_load_pair8_neon(w + base + 0U));
                a1 = vaddq_s16(a1, nnue_load_pair8_neon(w + base + 8U));
                a2 = vaddq_s16(a2, nnue_load_pair8_neon(w + base + 16U));
                a3 = vaddq_s16(a3, nnue_load_pair8_neon(w + base + 24U));
                b0 = vaddq_s16(b0, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 0U));
                b1 = vaddq_s16(b1, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 8U));
                b2 = vaddq_s16(b2, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 16U));
                b3 = vaddq_s16(b3, nnue_load_pair8_neon(w + PAIR_WIDTH + base + 24U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[i]];
            a0 = vaddq_s16(a0, nnue_load_ft8_neon(w + base + 0U));
            a1 = vaddq_s16(a1, nnue_load_ft8_neon(w + base + 8U));
            a2 = vaddq_s16(a2, nnue_load_ft8_neon(w + base + 16U));
            a3 = vaddq_s16(a3, nnue_load_ft8_neon(w + base + 24U));
            b0 = vaddq_s16(b0, nnue_load_ft8_neon(w + PAIR_WIDTH + base + 0U));
            b1 = vaddq_s16(b1, nnue_load_ft8_neon(w + PAIR_WIDTH + base + 8U));
            b2 = vaddq_s16(b2, nnue_load_ft8_neon(w + PAIR_WIDTH + base + 16U));
            b3 = vaddq_s16(b3, nnue_load_ft8_neon(w + PAIR_WIDTH + base + 24U));
#endif
        }
        a0 = vminq_s16(vmaxq_s16(a0, zero), max_v);
        b0 = vminq_s16(vmaxq_s16(b0, zero), max_v);
        a1 = vminq_s16(vmaxq_s16(a1, zero), max_v);
        b1 = vminq_s16(vmaxq_s16(b1, zero), max_v);
        a2 = vminq_s16(vmaxq_s16(a2, zero), max_v);
        b2 = vminq_s16(vmaxq_s16(b2, zero), max_v);
        a3 = vminq_s16(vmaxq_s16(a3, zero), max_v);
        b3 = vminq_s16(vmaxq_s16(b3, zero), max_v);

        int8x16_t pk0 = vcombine_s8(vqmovn_s16(nnue_pairwise_neon(a0, b0)),
                                    vqmovn_s16(nnue_pairwise_neon(a1, b1)));
        int8x16_t pk1 = vcombine_s8(vqmovn_s16(nnue_pairwise_neon(a2, b2)),
                                    vqmovn_s16(nnue_pairwise_neon(a3, b3)));
        vst1q_s8(output + base + 0U, pk0);
        vst1q_s8(output + base + 16U, pk1);

        uint32x4_t u0 = vreinterpretq_u32_s8(pk0);
        uint32x4_t u1 = vreinterpretq_u32_s8(pk1);
        uint32_t nz0 = vaddvq_u32(vandq_u32(vtstq_u32(u0, u0), bit_w));
        uint32_t nz1 = vaddvq_u32(vandq_u32(vtstq_u32(u1, u1), bit_w));
        nz_mask |= (uint64_t)nz0 << (base >> 2U);
        nz_mask |= (uint64_t)nz1 << ((base + 16U) >> 2U);
    }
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
    union {
        _Alignas(16) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    uint64_t lo_nz =
        activate_leaf_delta_u2_neon_sparse(&inc_model->scalar, parent_first, rem_first, rc_first,
                                           add_first, ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_neon_sparse(
        &inc_model->scalar, parent_second, rem_second, rc_second, add_second, ac_second, bucket,
        &psqt_second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_neon(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                      psqt_second);
}
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
#endif
#endif

static int32_t
evaluate_accumulator_sums_fast_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                    const int16_t *MAKHOS_NNUE_RESTRICT first,
                                    const int16_t *MAKHOS_NNUE_RESTRICT second, size_t bucket,
                                    int32_t psqt_first, int32_t psqt_second) {
    int32_t output_sum = 0;
    (void)evaluate_accumulator_sums_avx2(model, first, second, bucket, psqt_first, psqt_second,
                                         &output_sum);
    return output_sum;
}
#else
static int32_t
evaluate_accumulator_sums_fast_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                    const int16_t *MAKHOS_NNUE_RESTRICT first,
                                    const int16_t *MAKHOS_NNUE_RESTRICT second) {
    int32_t output_sum = 0;
    (void)evaluate_accumulator_sums_avx2(model, first, second, &output_sum);
    return output_sum;
}
#endif
#endif
