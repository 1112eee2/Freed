/*
 * Freed ARM64 / NEON NNUE accumulator update kernels (bit-exact with scalar).
 *
 * Included by native/makhos_nnue_avx2_update.c when MAKHOS_NNUE_BACKEND_NEON
 * is active. Uses 16 NEON 128-bit registers per 128-element slice (zero spills
 * on AArch64's 32 vector registers).
 */

static int update_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                        const int16_t *MAKHOS_NNUE_RESTRICT current,
                                        const uint16_t *MAKHOS_NNUE_RESTRICT removed,
                                        uint32_t removed_count,
                                        const uint16_t *MAKHOS_NNUE_RESTRICT added,
                                        uint32_t added_count,
                                        int16_t *MAKHOS_NNUE_RESTRICT output) {
    const int32x4_t max_i16 = vdupq_n_s32(INT16_MAX);
    const int32x4_t min_i16 = vdupq_n_s32(INT16_MIN);
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 8U) {
        int16x8_t cur = vld1q_s16(current + column);
        int32x4_t lo = vmovl_s16(vget_low_s16(cur));
        int32x4_t hi = vmovl_s16(vget_high_s16(cur));
        for (uint32_t index = 0U; index < removed_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[index];
            int16x8_t w = (f < PSQT_DIMS)
                              ? vld1q_s16(model->base_weights[f] + column)
                              : nnue_load_pair8_neon(model->pair_weights[f - PSQT_DIMS] + column);
#else
            int16x8_t w = nnue_load_ft8_neon(model->feature_weights[removed[index]] + column);
#endif
            lo = vsubq_s32(lo, vmovl_s16(vget_low_s16(w)));
            hi = vsubq_s32(hi, vmovl_s16(vget_high_s16(w)));
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[index];
            int16x8_t w = (f < PSQT_DIMS)
                              ? vld1q_s16(model->base_weights[f] + column)
                              : nnue_load_pair8_neon(model->pair_weights[f - PSQT_DIMS] + column);
#else
            int16x8_t w = nnue_load_ft8_neon(model->feature_weights[added[index]] + column);
#endif
            lo = vaddq_s32(lo, vmovl_s16(vget_low_s16(w)));
            hi = vaddq_s32(hi, vmovl_s16(vget_high_s16(w)));
        }
        uint32x4_t oob_lo = vorrq_u32(vcgtq_s32(lo, max_i16), vcltq_s32(lo, min_i16));
        uint32x4_t oob_hi = vorrq_u32(vcgtq_s32(hi, max_i16), vcltq_s32(hi, min_i16));
        if (vmaxvq_u32(vorrq_u32(oob_lo, oob_hi)) != 0U) {
            set_error("incremental accumulator overflowed int16");
            return 0;
        }
        vst1q_s16(output + column, vcombine_s16(vqmovn_s32(lo), vqmovn_s32(hi)));
    }
    return 1;
}

#if MAKHOS_NNUE_FAST_AVX2
static void update_accumulator_sums_fast_neon(
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT src,
    int16_t *MAKHOS_NNUE_RESTRICT dst, const uint16_t *MAKHOS_NNUE_RESTRICT removed,
    uint32_t removed_count, const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t added_count) {
#if (MAKHOS_NNUE_FEATURE_WIDTH % 128) == 0
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 128U) {
        int16x8_t r0 = vld1q_s16(src + base + 0U);
        int16x8_t r1 = vld1q_s16(src + base + 8U);
        int16x8_t r2 = vld1q_s16(src + base + 16U);
        int16x8_t r3 = vld1q_s16(src + base + 24U);
        int16x8_t r4 = vld1q_s16(src + base + 32U);
        int16x8_t r5 = vld1q_s16(src + base + 40U);
        int16x8_t r6 = vld1q_s16(src + base + 48U);
        int16x8_t r7 = vld1q_s16(src + base + 56U);
        int16x8_t r8 = vld1q_s16(src + base + 64U);
        int16x8_t r9 = vld1q_s16(src + base + 72U);
        int16x8_t r10 = vld1q_s16(src + base + 80U);
        int16x8_t r11 = vld1q_s16(src + base + 88U);
        int16x8_t r12 = vld1q_s16(src + base + 96U);
        int16x8_t r13 = vld1q_s16(src + base + 104U);
        int16x8_t r14 = vld1q_s16(src + base + 112U);
        int16x8_t r15 = vld1q_s16(src + base + 120U);
        for (uint32_t index = 0U; index < removed_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[index];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f] + base;
                r0 = vsubq_s16(r0, vld1q_s16(w + 0U));
                r1 = vsubq_s16(r1, vld1q_s16(w + 8U));
                r2 = vsubq_s16(r2, vld1q_s16(w + 16U));
                r3 = vsubq_s16(r3, vld1q_s16(w + 24U));
                r4 = vsubq_s16(r4, vld1q_s16(w + 32U));
                r5 = vsubq_s16(r5, vld1q_s16(w + 40U));
                r6 = vsubq_s16(r6, vld1q_s16(w + 48U));
                r7 = vsubq_s16(r7, vld1q_s16(w + 56U));
                r8 = vsubq_s16(r8, vld1q_s16(w + 64U));
                r9 = vsubq_s16(r9, vld1q_s16(w + 72U));
                r10 = vsubq_s16(r10, vld1q_s16(w + 80U));
                r11 = vsubq_s16(r11, vld1q_s16(w + 88U));
                r12 = vsubq_s16(r12, vld1q_s16(w + 96U));
                r13 = vsubq_s16(r13, vld1q_s16(w + 104U));
                r14 = vsubq_s16(r14, vld1q_s16(w + 112U));
                r15 = vsubq_s16(r15, vld1q_s16(w + 120U));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS] + base;
                r0 = vsubq_s16(r0, nnue_load_pair8_neon(w + 0U));
                r1 = vsubq_s16(r1, nnue_load_pair8_neon(w + 8U));
                r2 = vsubq_s16(r2, nnue_load_pair8_neon(w + 16U));
                r3 = vsubq_s16(r3, nnue_load_pair8_neon(w + 24U));
                r4 = vsubq_s16(r4, nnue_load_pair8_neon(w + 32U));
                r5 = vsubq_s16(r5, nnue_load_pair8_neon(w + 40U));
                r6 = vsubq_s16(r6, nnue_load_pair8_neon(w + 48U));
                r7 = vsubq_s16(r7, nnue_load_pair8_neon(w + 56U));
                r8 = vsubq_s16(r8, nnue_load_pair8_neon(w + 64U));
                r9 = vsubq_s16(r9, nnue_load_pair8_neon(w + 72U));
                r10 = vsubq_s16(r10, nnue_load_pair8_neon(w + 80U));
                r11 = vsubq_s16(r11, nnue_load_pair8_neon(w + 88U));
                r12 = vsubq_s16(r12, nnue_load_pair8_neon(w + 96U));
                r13 = vsubq_s16(r13, nnue_load_pair8_neon(w + 104U));
                r14 = vsubq_s16(r14, nnue_load_pair8_neon(w + 112U));
                r15 = vsubq_s16(r15, nnue_load_pair8_neon(w + 120U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[index]] + base;
            r0 = vsubq_s16(r0, nnue_load_ft8_neon(w + 0U));
            r1 = vsubq_s16(r1, nnue_load_ft8_neon(w + 8U));
            r2 = vsubq_s16(r2, nnue_load_ft8_neon(w + 16U));
            r3 = vsubq_s16(r3, nnue_load_ft8_neon(w + 24U));
            r4 = vsubq_s16(r4, nnue_load_ft8_neon(w + 32U));
            r5 = vsubq_s16(r5, nnue_load_ft8_neon(w + 40U));
            r6 = vsubq_s16(r6, nnue_load_ft8_neon(w + 48U));
            r7 = vsubq_s16(r7, nnue_load_ft8_neon(w + 56U));
            r8 = vsubq_s16(r8, nnue_load_ft8_neon(w + 64U));
            r9 = vsubq_s16(r9, nnue_load_ft8_neon(w + 72U));
            r10 = vsubq_s16(r10, nnue_load_ft8_neon(w + 80U));
            r11 = vsubq_s16(r11, nnue_load_ft8_neon(w + 88U));
            r12 = vsubq_s16(r12, nnue_load_ft8_neon(w + 96U));
            r13 = vsubq_s16(r13, nnue_load_ft8_neon(w + 104U));
            r14 = vsubq_s16(r14, nnue_load_ft8_neon(w + 112U));
            r15 = vsubq_s16(r15, nnue_load_ft8_neon(w + 120U));
#endif
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[index];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f] + base;
                r0 = vaddq_s16(r0, vld1q_s16(w + 0U));
                r1 = vaddq_s16(r1, vld1q_s16(w + 8U));
                r2 = vaddq_s16(r2, vld1q_s16(w + 16U));
                r3 = vaddq_s16(r3, vld1q_s16(w + 24U));
                r4 = vaddq_s16(r4, vld1q_s16(w + 32U));
                r5 = vaddq_s16(r5, vld1q_s16(w + 40U));
                r6 = vaddq_s16(r6, vld1q_s16(w + 48U));
                r7 = vaddq_s16(r7, vld1q_s16(w + 56U));
                r8 = vaddq_s16(r8, vld1q_s16(w + 64U));
                r9 = vaddq_s16(r9, vld1q_s16(w + 72U));
                r10 = vaddq_s16(r10, vld1q_s16(w + 80U));
                r11 = vaddq_s16(r11, vld1q_s16(w + 88U));
                r12 = vaddq_s16(r12, vld1q_s16(w + 96U));
                r13 = vaddq_s16(r13, vld1q_s16(w + 104U));
                r14 = vaddq_s16(r14, vld1q_s16(w + 112U));
                r15 = vaddq_s16(r15, vld1q_s16(w + 120U));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS] + base;
                r0 = vaddq_s16(r0, nnue_load_pair8_neon(w + 0U));
                r1 = vaddq_s16(r1, nnue_load_pair8_neon(w + 8U));
                r2 = vaddq_s16(r2, nnue_load_pair8_neon(w + 16U));
                r3 = vaddq_s16(r3, nnue_load_pair8_neon(w + 24U));
                r4 = vaddq_s16(r4, nnue_load_pair8_neon(w + 32U));
                r5 = vaddq_s16(r5, nnue_load_pair8_neon(w + 40U));
                r6 = vaddq_s16(r6, nnue_load_pair8_neon(w + 48U));
                r7 = vaddq_s16(r7, nnue_load_pair8_neon(w + 56U));
                r8 = vaddq_s16(r8, nnue_load_pair8_neon(w + 64U));
                r9 = vaddq_s16(r9, nnue_load_pair8_neon(w + 72U));
                r10 = vaddq_s16(r10, nnue_load_pair8_neon(w + 80U));
                r11 = vaddq_s16(r11, nnue_load_pair8_neon(w + 88U));
                r12 = vaddq_s16(r12, nnue_load_pair8_neon(w + 96U));
                r13 = vaddq_s16(r13, nnue_load_pair8_neon(w + 104U));
                r14 = vaddq_s16(r14, nnue_load_pair8_neon(w + 112U));
                r15 = vaddq_s16(r15, nnue_load_pair8_neon(w + 120U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[index]] + base;
            r0 = vaddq_s16(r0, nnue_load_ft8_neon(w + 0U));
            r1 = vaddq_s16(r1, nnue_load_ft8_neon(w + 8U));
            r2 = vaddq_s16(r2, nnue_load_ft8_neon(w + 16U));
            r3 = vaddq_s16(r3, nnue_load_ft8_neon(w + 24U));
            r4 = vaddq_s16(r4, nnue_load_ft8_neon(w + 32U));
            r5 = vaddq_s16(r5, nnue_load_ft8_neon(w + 40U));
            r6 = vaddq_s16(r6, nnue_load_ft8_neon(w + 48U));
            r7 = vaddq_s16(r7, nnue_load_ft8_neon(w + 56U));
            r8 = vaddq_s16(r8, nnue_load_ft8_neon(w + 64U));
            r9 = vaddq_s16(r9, nnue_load_ft8_neon(w + 72U));
            r10 = vaddq_s16(r10, nnue_load_ft8_neon(w + 80U));
            r11 = vaddq_s16(r11, nnue_load_ft8_neon(w + 88U));
            r12 = vaddq_s16(r12, nnue_load_ft8_neon(w + 96U));
            r13 = vaddq_s16(r13, nnue_load_ft8_neon(w + 104U));
            r14 = vaddq_s16(r14, nnue_load_ft8_neon(w + 112U));
            r15 = vaddq_s16(r15, nnue_load_ft8_neon(w + 120U));
#endif
        }
        vst1q_s16(dst + base + 0U, r0);
        vst1q_s16(dst + base + 8U, r1);
        vst1q_s16(dst + base + 16U, r2);
        vst1q_s16(dst + base + 24U, r3);
        vst1q_s16(dst + base + 32U, r4);
        vst1q_s16(dst + base + 40U, r5);
        vst1q_s16(dst + base + 48U, r6);
        vst1q_s16(dst + base + 56U, r7);
        vst1q_s16(dst + base + 64U, r8);
        vst1q_s16(dst + base + 72U, r9);
        vst1q_s16(dst + base + 80U, r10);
        vst1q_s16(dst + base + 88U, r11);
        vst1q_s16(dst + base + 96U, r12);
        vst1q_s16(dst + base + 104U, r13);
        vst1q_s16(dst + base + 112U, r14);
        vst1q_s16(dst + base + 120U, r15);
    }
#else
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 64U) {
        int16x8_t r0 = vld1q_s16(src + base + 0U);
        int16x8_t r1 = vld1q_s16(src + base + 8U);
        int16x8_t r2 = vld1q_s16(src + base + 16U);
        int16x8_t r3 = vld1q_s16(src + base + 24U);
        int16x8_t r4 = vld1q_s16(src + base + 32U);
        int16x8_t r5 = vld1q_s16(src + base + 40U);
        int16x8_t r6 = vld1q_s16(src + base + 48U);
        int16x8_t r7 = vld1q_s16(src + base + 56U);
        for (uint32_t index = 0U; index < removed_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[index];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f] + base;
                r0 = vsubq_s16(r0, vld1q_s16(w + 0U));
                r1 = vsubq_s16(r1, vld1q_s16(w + 8U));
                r2 = vsubq_s16(r2, vld1q_s16(w + 16U));
                r3 = vsubq_s16(r3, vld1q_s16(w + 24U));
                r4 = vsubq_s16(r4, vld1q_s16(w + 32U));
                r5 = vsubq_s16(r5, vld1q_s16(w + 40U));
                r6 = vsubq_s16(r6, vld1q_s16(w + 48U));
                r7 = vsubq_s16(r7, vld1q_s16(w + 56U));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS] + base;
                r0 = vsubq_s16(r0, nnue_load_pair8_neon(w + 0U));
                r1 = vsubq_s16(r1, nnue_load_pair8_neon(w + 8U));
                r2 = vsubq_s16(r2, nnue_load_pair8_neon(w + 16U));
                r3 = vsubq_s16(r3, nnue_load_pair8_neon(w + 24U));
                r4 = vsubq_s16(r4, nnue_load_pair8_neon(w + 32U));
                r5 = vsubq_s16(r5, nnue_load_pair8_neon(w + 40U));
                r6 = vsubq_s16(r6, nnue_load_pair8_neon(w + 48U));
                r7 = vsubq_s16(r7, nnue_load_pair8_neon(w + 56U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[index]] + base;
            r0 = vsubq_s16(r0, nnue_load_ft8_neon(w + 0U));
            r1 = vsubq_s16(r1, nnue_load_ft8_neon(w + 8U));
            r2 = vsubq_s16(r2, nnue_load_ft8_neon(w + 16U));
            r3 = vsubq_s16(r3, nnue_load_ft8_neon(w + 24U));
            r4 = vsubq_s16(r4, nnue_load_ft8_neon(w + 32U));
            r5 = vsubq_s16(r5, nnue_load_ft8_neon(w + 40U));
            r6 = vsubq_s16(r6, nnue_load_ft8_neon(w + 48U));
            r7 = vsubq_s16(r7, nnue_load_ft8_neon(w + 56U));
#endif
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[index];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f] + base;
                r0 = vaddq_s16(r0, vld1q_s16(w + 0U));
                r1 = vaddq_s16(r1, vld1q_s16(w + 8U));
                r2 = vaddq_s16(r2, vld1q_s16(w + 16U));
                r3 = vaddq_s16(r3, vld1q_s16(w + 24U));
                r4 = vaddq_s16(r4, vld1q_s16(w + 32U));
                r5 = vaddq_s16(r5, vld1q_s16(w + 40U));
                r6 = vaddq_s16(r6, vld1q_s16(w + 48U));
                r7 = vaddq_s16(r7, vld1q_s16(w + 56U));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS] + base;
                r0 = vaddq_s16(r0, nnue_load_pair8_neon(w + 0U));
                r1 = vaddq_s16(r1, nnue_load_pair8_neon(w + 8U));
                r2 = vaddq_s16(r2, nnue_load_pair8_neon(w + 16U));
                r3 = vaddq_s16(r3, nnue_load_pair8_neon(w + 24U));
                r4 = vaddq_s16(r4, nnue_load_pair8_neon(w + 32U));
                r5 = vaddq_s16(r5, nnue_load_pair8_neon(w + 40U));
                r6 = vaddq_s16(r6, nnue_load_pair8_neon(w + 48U));
                r7 = vaddq_s16(r7, nnue_load_pair8_neon(w + 56U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[index]] + base;
            r0 = vaddq_s16(r0, nnue_load_ft8_neon(w + 0U));
            r1 = vaddq_s16(r1, nnue_load_ft8_neon(w + 8U));
            r2 = vaddq_s16(r2, nnue_load_ft8_neon(w + 16U));
            r3 = vaddq_s16(r3, nnue_load_ft8_neon(w + 24U));
            r4 = vaddq_s16(r4, nnue_load_ft8_neon(w + 32U));
            r5 = vaddq_s16(r5, nnue_load_ft8_neon(w + 40U));
            r6 = vaddq_s16(r6, nnue_load_ft8_neon(w + 48U));
            r7 = vaddq_s16(r7, nnue_load_ft8_neon(w + 56U));
#endif
        }
        vst1q_s16(dst + base + 0U, r0);
        vst1q_s16(dst + base + 8U, r1);
        vst1q_s16(dst + base + 16U, r2);
        vst1q_s16(dst + base + 24U, r3);
        vst1q_s16(dst + base + 32U, r4);
        vst1q_s16(dst + base + 40U, r5);
        vst1q_s16(dst + base + 48U, r6);
        vst1q_s16(dst + base + 56U, r7);
    }
#endif
}

#if MAKHOS_SPEEDPACK_V4_NNUE
static void update_accumulator_sums_fast_v4_neon(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT src, int16_t *MAKHOS_NNUE_RESTRICT dst,
    const uint16_t *MAKHOS_NNUE_RESTRICT removed, uint32_t rem_base_end, uint32_t removed_count,
    const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t add_base_end, uint32_t added_count) {
    _Static_assert((FEATURE_WIDTH % 128) == 0, "SpeedPackV4 NEON expects FEATURE_WIDTH % 128 == 0");

    for (size_t base = 0U; base < FEATURE_WIDTH; base += 128U) {
        int16x8_t r0 = vld1q_s16(src + base + 0U);
        int16x8_t r1 = vld1q_s16(src + base + 8U);
        int16x8_t r2 = vld1q_s16(src + base + 16U);
        int16x8_t r3 = vld1q_s16(src + base + 24U);
        int16x8_t r4 = vld1q_s16(src + base + 32U);
        int16x8_t r5 = vld1q_s16(src + base + 40U);
        int16x8_t r6 = vld1q_s16(src + base + 48U);
        int16x8_t r7 = vld1q_s16(src + base + 56U);
        int16x8_t r8 = vld1q_s16(src + base + 64U);
        int16x8_t r9 = vld1q_s16(src + base + 72U);
        int16x8_t r10 = vld1q_s16(src + base + 80U);
        int16x8_t r11 = vld1q_s16(src + base + 88U);
        int16x8_t r12 = vld1q_s16(src + base + 96U);
        int16x8_t r13 = vld1q_s16(src + base + 104U);
        int16x8_t r14 = vld1q_s16(src + base + 112U);
        int16x8_t r15 = vld1q_s16(src + base + 120U);
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]] + base;
            r0 = vsubq_s16(r0, vld1q_s16(w + 0U));
            r1 = vsubq_s16(r1, vld1q_s16(w + 8U));
            r2 = vsubq_s16(r2, vld1q_s16(w + 16U));
            r3 = vsubq_s16(r3, vld1q_s16(w + 24U));
            r4 = vsubq_s16(r4, vld1q_s16(w + 32U));
            r5 = vsubq_s16(r5, vld1q_s16(w + 40U));
            r6 = vsubq_s16(r6, vld1q_s16(w + 48U));
            r7 = vsubq_s16(r7, vld1q_s16(w + 56U));
            r8 = vsubq_s16(r8, vld1q_s16(w + 64U));
            r9 = vsubq_s16(r9, vld1q_s16(w + 72U));
            r10 = vsubq_s16(r10, vld1q_s16(w + 80U));
            r11 = vsubq_s16(r11, vld1q_s16(w + 88U));
            r12 = vsubq_s16(r12, vld1q_s16(w + 96U));
            r13 = vsubq_s16(r13, vld1q_s16(w + 104U));
            r14 = vsubq_s16(r14, vld1q_s16(w + 112U));
            r15 = vsubq_s16(r15, vld1q_s16(w + 120U));
        }
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]] + base;
            r0 = vaddq_s16(r0, vld1q_s16(w + 0U));
            r1 = vaddq_s16(r1, vld1q_s16(w + 8U));
            r2 = vaddq_s16(r2, vld1q_s16(w + 16U));
            r3 = vaddq_s16(r3, vld1q_s16(w + 24U));
            r4 = vaddq_s16(r4, vld1q_s16(w + 32U));
            r5 = vaddq_s16(r5, vld1q_s16(w + 40U));
            r6 = vaddq_s16(r6, vld1q_s16(w + 48U));
            r7 = vaddq_s16(r7, vld1q_s16(w + 56U));
            r8 = vaddq_s16(r8, vld1q_s16(w + 64U));
            r9 = vaddq_s16(r9, vld1q_s16(w + 72U));
            r10 = vaddq_s16(r10, vld1q_s16(w + 80U));
            r11 = vaddq_s16(r11, vld1q_s16(w + 88U));
            r12 = vaddq_s16(r12, vld1q_s16(w + 96U));
            r13 = vaddq_s16(r13, vld1q_s16(w + 104U));
            r14 = vaddq_s16(r14, vld1q_s16(w + 112U));
            r15 = vaddq_s16(r15, vld1q_s16(w + 120U));
        }
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS] + base;
            r0 = vsubq_s16(r0, nnue_load_pair8_neon(w + 0U));
            r1 = vsubq_s16(r1, nnue_load_pair8_neon(w + 8U));
            r2 = vsubq_s16(r2, nnue_load_pair8_neon(w + 16U));
            r3 = vsubq_s16(r3, nnue_load_pair8_neon(w + 24U));
            r4 = vsubq_s16(r4, nnue_load_pair8_neon(w + 32U));
            r5 = vsubq_s16(r5, nnue_load_pair8_neon(w + 40U));
            r6 = vsubq_s16(r6, nnue_load_pair8_neon(w + 48U));
            r7 = vsubq_s16(r7, nnue_load_pair8_neon(w + 56U));
            r8 = vsubq_s16(r8, nnue_load_pair8_neon(w + 64U));
            r9 = vsubq_s16(r9, nnue_load_pair8_neon(w + 72U));
            r10 = vsubq_s16(r10, nnue_load_pair8_neon(w + 80U));
            r11 = vsubq_s16(r11, nnue_load_pair8_neon(w + 88U));
            r12 = vsubq_s16(r12, nnue_load_pair8_neon(w + 96U));
            r13 = vsubq_s16(r13, nnue_load_pair8_neon(w + 104U));
            r14 = vsubq_s16(r14, nnue_load_pair8_neon(w + 112U));
            r15 = vsubq_s16(r15, nnue_load_pair8_neon(w + 120U));
        }
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS] + base;
            r0 = vaddq_s16(r0, nnue_load_pair8_neon(w + 0U));
            r1 = vaddq_s16(r1, nnue_load_pair8_neon(w + 8U));
            r2 = vaddq_s16(r2, nnue_load_pair8_neon(w + 16U));
            r3 = vaddq_s16(r3, nnue_load_pair8_neon(w + 24U));
            r4 = vaddq_s16(r4, nnue_load_pair8_neon(w + 32U));
            r5 = vaddq_s16(r5, nnue_load_pair8_neon(w + 40U));
            r6 = vaddq_s16(r6, nnue_load_pair8_neon(w + 48U));
            r7 = vaddq_s16(r7, nnue_load_pair8_neon(w + 56U));
            r8 = vaddq_s16(r8, nnue_load_pair8_neon(w + 64U));
            r9 = vaddq_s16(r9, nnue_load_pair8_neon(w + 72U));
            r10 = vaddq_s16(r10, nnue_load_pair8_neon(w + 80U));
            r11 = vaddq_s16(r11, nnue_load_pair8_neon(w + 88U));
            r12 = vaddq_s16(r12, nnue_load_pair8_neon(w + 96U));
            r13 = vaddq_s16(r13, nnue_load_pair8_neon(w + 104U));
            r14 = vaddq_s16(r14, nnue_load_pair8_neon(w + 112U));
            r15 = vaddq_s16(r15, nnue_load_pair8_neon(w + 120U));
        }
        vst1q_s16(dst + base + 0U, r0);
        vst1q_s16(dst + base + 8U, r1);
        vst1q_s16(dst + base + 16U, r2);
        vst1q_s16(dst + base + 24U, r3);
        vst1q_s16(dst + base + 32U, r4);
        vst1q_s16(dst + base + 40U, r5);
        vst1q_s16(dst + base + 48U, r6);
        vst1q_s16(dst + base + 56U, r7);
        vst1q_s16(dst + base + 64U, r8);
        vst1q_s16(dst + base + 72U, r9);
        vst1q_s16(dst + base + 80U, r10);
        vst1q_s16(dst + base + 88U, r11);
        vst1q_s16(dst + base + 96U, r12);
        vst1q_s16(dst + base + 104U, r13);
        vst1q_s16(dst + base + 112U, r14);
        vst1q_s16(dst + base + 120U, r15);
    }
}
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
#endif
