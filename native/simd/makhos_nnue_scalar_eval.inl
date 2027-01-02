/* Scalar implementation of the tiered evaluator and leaf-delta interface. */

static int evaluate_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                          const int16_t first[FEATURE_WIDTH],
                                          const int16_t second[FEATURE_WIDTH], size_t bucket,
                                          int32_t psqt_first, int32_t psqt_second,
                                          int32_t *output_sum) {
    return evaluate_accumulator_sums(model, first, second, bucket, psqt_first, psqt_second,
                                     output_sum);
}

#if MAKHOS_NNUE_FAST_AVX2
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
#endif
