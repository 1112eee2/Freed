/* Non-tiered AVX2 kernels with per-function target attributes. */

static MAKHOS_AVX2_TARGET inline __m256i nnue_pairwise_avx2_legacy(__m256i a, __m256i b) {
    return _mm256_mulhrs_epi16(_mm256_slli_epi16(a, 4), b);
}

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
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    *output_sum = l2 + psqt_term;
    return 1;
}

#if MAKHOS_NNUE_FAST_AVX2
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
    int32_t output_sum_v5 = 0;
    (void)evaluate_accumulator_sums_avx2(model, first, second, bucket, psqt_first, psqt_second,
                                         &output_sum_v5);
    return output_sum_v5;
}
#endif
