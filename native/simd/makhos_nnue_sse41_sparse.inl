/* SSE4.1 sparse activation and L1/L2 shared with the leaf path. */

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
