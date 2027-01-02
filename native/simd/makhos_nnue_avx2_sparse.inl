/* AVX2 / AVX-VNNI sparse activation and L1/L2 shared with the leaf path. */

static MAKHOS_AVX2_TARGET uint64_t activate_accumulator_u2_avx2_sparse(
    const int16_t *MAKHOS_NNUE_RESTRICT input, int8_t *MAKHOS_NNUE_RESTRICT output) {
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
