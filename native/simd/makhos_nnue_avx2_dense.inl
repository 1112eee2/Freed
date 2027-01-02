/* Shared AVX2 / VNNI vector primitives and dense evaluation. */

static MAKHOS_AVX2_TARGET inline __m256i nnue_load_ft16_avx2(const int16_t *p) {
    return _mm256_loadu_si256((const __m256i *)(const void *)p);
}

static MAKHOS_AVX2_TARGET inline __m256i nnue_load_pair16_avx2(const int8_t *p) {
    return _mm256_slli_epi16(
        _mm256_cvtepi8_epi16(_mm_loadu_si128((const __m128i *)(const void *)p)), 2);
}

static MAKHOS_AVX2_TARGET inline __m256i nnue_pairwise_avx2(__m256i a, __m256i b) {
    return _mm256_mulhrs_epi16(_mm256_slli_epi16(a, 4), b);
}

#if MAKHOS_NNUE_BACKEND_AVX512VNNI
static inline __m512i nnue_load_ft32_avx512(const int16_t *p) {
    return _mm512_loadu_si512((const void *)p);
}

static inline __m512i nnue_load_pair32_avx512(const int8_t *p) {
    return _mm512_slli_epi16(
        _mm512_cvtepi8_epi16(_mm256_loadu_si256((const __m256i *)(const void *)p)), 2);
}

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
