/* AVX-512 VNNI sparse evaluation and leaf deltas using the shared vector primitives. */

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
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < added_count; ++i) {
            const uint16_t f = added[i];
            if (base == 0U && f < PSQT_DIMS) psqt_val += model->psqt_weights[f][bucket];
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
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < added_count; ++i) {
            const uint16_t f = added[i];
            if (base == 0U && f < PSQT_DIMS) psqt_val += model->psqt_weights[f][bucket];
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
