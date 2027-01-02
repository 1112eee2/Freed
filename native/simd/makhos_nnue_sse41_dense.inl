/* SSE4.1 shared primitives and dense evaluation. */

static inline __m128i nnue_load_ft8_sse41(const int16_t *p) {
    return _mm_loadu_si128((const __m128i *)(const void *)p);
}

static inline __m128i nnue_load_pair8_sse41(const int8_t *p) {
    return _mm_slli_epi16(_mm_cvtepi8_epi16(_mm_loadl_epi64((const __m128i *)(const void *)p)), 2);
}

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
    int32_t psqt_term = (int32_t)(((int64_t)psqt_first - (int64_t)psqt_second) / 2);
    *output_sum = l2 + psqt_term;
    return 1;
}
