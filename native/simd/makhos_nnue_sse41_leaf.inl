/* SSE4.1 leaf evaluation from parent accumulators and feature deltas. */

#define MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL 1
#if MAKHOS_SPEEDPACK_V4_NNUE
static uint64_t activate_leaf_delta_u2_sse41_sparse_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent, const uint16_t *MAKHOS_NNUE_RESTRICT removed,
    uint32_t rem_base_end, uint32_t removed_count, const uint16_t *MAKHOS_NNUE_RESTRICT added,
    uint32_t add_base_end, uint32_t added_count, size_t bucket,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m128i zero = _mm_setzero_si128();
    const __m128i max_v = _mm_set1_epi16(FEATURE_SCALE - 1);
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
    for (size_t base = 0U; base < PAIR_WIDTH; base += 32U) {
        __m128i a0 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 0U));
        __m128i a1 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 8U));
        __m128i a2 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 16U));
        __m128i a3 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 24U));
        __m128i b0 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 0U));
        __m128i b1 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 8U));
        __m128i b2 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 16U));
        __m128i b3 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 24U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]];
            a0 = _mm_sub_epi16(a0, _mm_load_si128((const __m128i *)(const void *)(w + base + 0U)));
            a1 = _mm_sub_epi16(a1, _mm_load_si128((const __m128i *)(const void *)(w + base + 8U)));
            a2 = _mm_sub_epi16(a2, _mm_load_si128((const __m128i *)(const void *)(w + base + 16U)));
            a3 = _mm_sub_epi16(a3, _mm_load_si128((const __m128i *)(const void *)(w + base + 24U)));
            b0 = _mm_sub_epi16(
                b0, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm_sub_epi16(
                b1, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 8U)));
            b2 = _mm_sub_epi16(
                b2, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b3 = _mm_sub_epi16(
                b3, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 24U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]];
            a0 = _mm_add_epi16(a0, _mm_load_si128((const __m128i *)(const void *)(w + base + 0U)));
            a1 = _mm_add_epi16(a1, _mm_load_si128((const __m128i *)(const void *)(w + base + 8U)));
            a2 = _mm_add_epi16(a2, _mm_load_si128((const __m128i *)(const void *)(w + base + 16U)));
            a3 = _mm_add_epi16(a3, _mm_load_si128((const __m128i *)(const void *)(w + base + 24U)));
            b0 = _mm_add_epi16(
                b0, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm_add_epi16(
                b1, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 8U)));
            b2 = _mm_add_epi16(
                b2, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b3 = _mm_add_epi16(
                b3, _mm_load_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 24U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS];
            a0 = _mm_sub_epi16(a0, nnue_load_pair8_sse41(w + base + 0U));
            a1 = _mm_sub_epi16(a1, nnue_load_pair8_sse41(w + base + 8U));
            a2 = _mm_sub_epi16(a2, nnue_load_pair8_sse41(w + base + 16U));
            a3 = _mm_sub_epi16(a3, nnue_load_pair8_sse41(w + base + 24U));
            b0 = _mm_sub_epi16(b0, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 0U));
            b1 = _mm_sub_epi16(b1, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 8U));
            b2 = _mm_sub_epi16(b2, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 16U));
            b3 = _mm_sub_epi16(b3, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 24U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS];
            a0 = _mm_add_epi16(a0, nnue_load_pair8_sse41(w + base + 0U));
            a1 = _mm_add_epi16(a1, nnue_load_pair8_sse41(w + base + 8U));
            a2 = _mm_add_epi16(a2, nnue_load_pair8_sse41(w + base + 16U));
            a3 = _mm_add_epi16(a3, nnue_load_pair8_sse41(w + base + 24U));
            b0 = _mm_add_epi16(b0, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 0U));
            b1 = _mm_add_epi16(b1, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 8U));
            b2 = _mm_add_epi16(b2, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 16U));
            b3 = _mm_add_epi16(b3, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 24U));
        }
        a0 = _mm_min_epi16(_mm_max_epi16(a0, zero), max_v);
        b0 = _mm_min_epi16(_mm_max_epi16(b0, zero), max_v);
        a1 = _mm_min_epi16(_mm_max_epi16(a1, zero), max_v);
        b1 = _mm_min_epi16(_mm_max_epi16(b1, zero), max_v);
        __m128i pk0 = _mm_packs_epi16(nnue_pairwise_sse41(a0, b0), nnue_pairwise_sse41(a1, b1));
        _mm_store_si128((__m128i *)(void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(pk0, zero)))
                   << (base >> 2U);

        a2 = _mm_min_epi16(_mm_max_epi16(a2, zero), max_v);
        b2 = _mm_min_epi16(_mm_max_epi16(b2, zero), max_v);
        a3 = _mm_min_epi16(_mm_max_epi16(a3, zero), max_v);
        b3 = _mm_min_epi16(_mm_max_epi16(b3, zero), max_v);
        __m128i pk1 = _mm_packs_epi16(nnue_pairwise_sse41(a2, b2), nnue_pairwise_sse41(a3, b3));
        _mm_store_si128((__m128i *)(void *)(output + base + 16U), pk1);
        nz_mask |= (uint64_t)(uint32_t)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(pk1, zero)))
                   << ((base + 16U) >> 2U);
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
    uint64_t lo_nz = activate_leaf_delta_u2_sse41_sparse_v4(
        inc_model, parent_first, rem_first, rc_base_first, rc_first, add_first, ac_base_first,
        ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_sse41_sparse_v4(
        inc_model, parent_second, rem_second, rc_base_second, rc_second, add_second, ac_base_second,
        ac_second, bucket, &psqt_second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_sse41(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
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
static uint64_t activate_leaf_delta_u2_sse41_sparse(
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT parent,
    const uint16_t *MAKHOS_NNUE_RESTRICT removed, uint32_t removed_count,
    const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t added_count,
    int8_t *MAKHOS_NNUE_RESTRICT output) {
    const __m128i zero = _mm_setzero_si128();
    const __m128i max_v = _mm_set1_epi16(FEATURE_SCALE - 1);
    uint64_t nz_mask = 0U;
    for (size_t base = 0U; base < PAIR_WIDTH; base += 32U) {
        __m128i a0 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 0U));
        __m128i a1 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 8U));
        __m128i a2 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 16U));
        __m128i a3 = _mm_loadu_si128((const __m128i *)(const void *)(parent + base + 24U));
        __m128i b0 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 0U));
        __m128i b1 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 8U));
        __m128i b2 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 16U));
        __m128i b3 =
            _mm_loadu_si128((const __m128i *)(const void *)(parent + PAIR_WIDTH + base + 24U));
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t i = 0U; i < removed_count; ++i) {
            const uint16_t f = removed[i];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = _mm_sub_epi16(a0,
                                   _mm_loadu_si128((const __m128i *)(const void *)(w + base + 0U)));
                a1 = _mm_sub_epi16(a1,
                                   _mm_loadu_si128((const __m128i *)(const void *)(w + base + 8U)));
                a2 = _mm_sub_epi16(
                    a2, _mm_loadu_si128((const __m128i *)(const void *)(w + base + 16U)));
                a3 = _mm_sub_epi16(
                    a3, _mm_loadu_si128((const __m128i *)(const void *)(w + base + 24U)));
                b0 = _mm_sub_epi16(
                    b0,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
                b1 = _mm_sub_epi16(
                    b1,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 8U)));
                b2 = _mm_sub_epi16(
                    b2,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
                b3 = _mm_sub_epi16(
                    b3,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 24U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = _mm_sub_epi16(a0, nnue_load_pair8_sse41(w + base + 0U));
                a1 = _mm_sub_epi16(a1, nnue_load_pair8_sse41(w + base + 8U));
                a2 = _mm_sub_epi16(a2, nnue_load_pair8_sse41(w + base + 16U));
                a3 = _mm_sub_epi16(a3, nnue_load_pair8_sse41(w + base + 24U));
                b0 = _mm_sub_epi16(b0, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 0U));
                b1 = _mm_sub_epi16(b1, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 8U));
                b2 = _mm_sub_epi16(b2, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 16U));
                b3 = _mm_sub_epi16(b3, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 24U));
            }
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t i = 0U; i < added_count; ++i) {
            const uint16_t f = added[i];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f];
                a0 = _mm_add_epi16(a0,
                                   _mm_loadu_si128((const __m128i *)(const void *)(w + base + 0U)));
                a1 = _mm_add_epi16(a1,
                                   _mm_loadu_si128((const __m128i *)(const void *)(w + base + 8U)));
                a2 = _mm_add_epi16(
                    a2, _mm_loadu_si128((const __m128i *)(const void *)(w + base + 16U)));
                a3 = _mm_add_epi16(
                    a3, _mm_loadu_si128((const __m128i *)(const void *)(w + base + 24U)));
                b0 = _mm_add_epi16(
                    b0,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
                b1 = _mm_add_epi16(
                    b1,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 8U)));
                b2 = _mm_add_epi16(
                    b2,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
                b3 = _mm_add_epi16(
                    b3,
                    _mm_loadu_si128((const __m128i *)(const void *)(w + PAIR_WIDTH + base + 24U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS];
                a0 = _mm_add_epi16(a0, nnue_load_pair8_sse41(w + base + 0U));
                a1 = _mm_add_epi16(a1, nnue_load_pair8_sse41(w + base + 8U));
                a2 = _mm_add_epi16(a2, nnue_load_pair8_sse41(w + base + 16U));
                a3 = _mm_add_epi16(a3, nnue_load_pair8_sse41(w + base + 24U));
                b0 = _mm_add_epi16(b0, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 0U));
                b1 = _mm_add_epi16(b1, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 8U));
                b2 = _mm_add_epi16(b2, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 16U));
                b3 = _mm_add_epi16(b3, nnue_load_pair8_sse41(w + PAIR_WIDTH + base + 24U));
            }
        }
        a0 = _mm_min_epi16(_mm_max_epi16(a0, zero), max_v);
        b0 = _mm_min_epi16(_mm_max_epi16(b0, zero), max_v);
        a1 = _mm_min_epi16(_mm_max_epi16(a1, zero), max_v);
        b1 = _mm_min_epi16(_mm_max_epi16(b1, zero), max_v);
        __m128i pk0 = _mm_packs_epi16(nnue_pairwise_sse41(a0, b0), nnue_pairwise_sse41(a1, b1));
        _mm_store_si128((__m128i *)(void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(pk0, zero)))
                   << (base >> 2U);

        a2 = _mm_min_epi16(_mm_max_epi16(a2, zero), max_v);
        b2 = _mm_min_epi16(_mm_max_epi16(b2, zero), max_v);
        a3 = _mm_min_epi16(_mm_max_epi16(a3, zero), max_v);
        b3 = _mm_min_epi16(_mm_max_epi16(b3, zero), max_v);
        __m128i pk1 = _mm_packs_epi16(nnue_pairwise_sse41(a2, b2), nnue_pairwise_sse41(a3, b3));
        _mm_store_si128((__m128i *)(void *)(output + base + 16U), pk1);
        nz_mask |= (uint64_t)(uint32_t)_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(pk1, zero)))
                   << ((base + 16U) >> 2U);
    }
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
        _Alignas(16) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    uint64_t lo_nz = activate_leaf_delta_u2_sse41_sparse(model, parent_first, rem_first, rc_first,
                                                         add_first, ac_first, features.i8);
    uint64_t hi_nz =
        activate_leaf_delta_u2_sse41_sparse(model, parent_second, rem_second, rc_second, add_second,
                                            ac_second, features.i8 + PAIR_WIDTH);
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < rc_first; ++i)
        if (rem_first[i] < PSQT_DIMS) psqt_first -= model->psqt_weights[rem_first[i]][bucket];
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < ac_first; ++i)
        if (add_first[i] < PSQT_DIMS) psqt_first += model->psqt_weights[add_first[i]][bucket];
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < rc_second; ++i)
        if (rem_second[i] < PSQT_DIMS) psqt_second -= model->psqt_weights[rem_second[i]][bucket];
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
    for (uint32_t i = 0U; i < ac_second; ++i)
        if (add_second[i] < PSQT_DIMS) psqt_second += model->psqt_weights[add_second[i]][bucket];
    return evaluate_sparse_l1_l2_sse41(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                       psqt_second);
}
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
