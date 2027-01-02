/* AVX2 / AVX-VNNI leaf evaluation from parent accumulators and feature deltas. */

#define MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL 1
#if MAKHOS_SPEEDPACK_V4_NNUE
#if defined(__clang__) || defined(__GNUC__)
static MAKHOS_AVX2_TARGET __attribute__((always_inline)) inline uint64_t
activate_leaf_delta_u2_avx2_sparse_v4(
#else
static MAKHOS_AVX2_TARGET inline uint64_t activate_leaf_delta_u2_avx2_sparse_v4(
#endif
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent, const uint16_t *MAKHOS_NNUE_RESTRICT removed,
    uint32_t rem_base_end, uint32_t removed_count, const uint16_t *MAKHOS_NNUE_RESTRICT added,
    uint32_t add_base_end, uint32_t added_count, size_t bucket,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    /* Zero-spill, zero-stack-pointer-array 8-YMM paired leaf-delta with hoisted base/pair split
     * and L2/dTLB-packed weights. */
    _Static_assert(PAIR_WIDTH % 64 == 0,
                   "AVX2 leaf-delta sparse activation requires PAIR_WIDTH % 64 == 0");
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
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
        __m256i a0 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 0U));
        __m256i a1 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 16U));
        __m256i a2 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 32U));
        __m256i a3 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 48U));
        __m256i b0 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 0U));
        __m256i b1 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 16U));
        __m256i b2 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 32U));
        __m256i b3 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 48U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]];
            a0 = _mm256_sub_epi16(
                a0, _mm256_load_si256((const __m256i *)(const void *)(w + base + 0U)));
            a1 = _mm256_sub_epi16(
                a1, _mm256_load_si256((const __m256i *)(const void *)(w + base + 16U)));
            a2 = _mm256_sub_epi16(
                a2, _mm256_load_si256((const __m256i *)(const void *)(w + base + 32U)));
            a3 = _mm256_sub_epi16(
                a3, _mm256_load_si256((const __m256i *)(const void *)(w + base + 48U)));
            b0 = _mm256_sub_epi16(
                b0, _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm256_sub_epi16(
                b1,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b2 = _mm256_sub_epi16(
                b2,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 32U)));
            b3 = _mm256_sub_epi16(
                b3,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 48U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]];
            a0 = _mm256_add_epi16(
                a0, _mm256_load_si256((const __m256i *)(const void *)(w + base + 0U)));
            a1 = _mm256_add_epi16(
                a1, _mm256_load_si256((const __m256i *)(const void *)(w + base + 16U)));
            a2 = _mm256_add_epi16(
                a2, _mm256_load_si256((const __m256i *)(const void *)(w + base + 32U)));
            a3 = _mm256_add_epi16(
                a3, _mm256_load_si256((const __m256i *)(const void *)(w + base + 48U)));
            b0 = _mm256_add_epi16(
                b0, _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm256_add_epi16(
                b1,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b2 = _mm256_add_epi16(
                b2,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 32U)));
            b3 = _mm256_add_epi16(
                b3,
                _mm256_load_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 48U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS];
            a0 = _mm256_sub_epi16(a0, nnue_load_pair16_avx2(w + base + 0U));
            a1 = _mm256_sub_epi16(a1, nnue_load_pair16_avx2(w + base + 16U));
            a2 = _mm256_sub_epi16(a2, nnue_load_pair16_avx2(w + base + 32U));
            a3 = _mm256_sub_epi16(a3, nnue_load_pair16_avx2(w + base + 48U));
            b0 = _mm256_sub_epi16(b0, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_sub_epi16(b1, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_sub_epi16(b2, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_sub_epi16(b3, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 48U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS];
            a0 = _mm256_add_epi16(a0, nnue_load_pair16_avx2(w + base + 0U));
            a1 = _mm256_add_epi16(a1, nnue_load_pair16_avx2(w + base + 16U));
            a2 = _mm256_add_epi16(a2, nnue_load_pair16_avx2(w + base + 32U));
            a3 = _mm256_add_epi16(a3, nnue_load_pair16_avx2(w + base + 48U));
            b0 = _mm256_add_epi16(b0, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_add_epi16(b1, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_add_epi16(b2, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_add_epi16(b3, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 48U));
        }

        a0 = _mm256_min_epi16(_mm256_max_epi16(a0, zero), max_v);
        b0 = _mm256_min_epi16(_mm256_max_epi16(b0, zero), max_v);
        a1 = _mm256_min_epi16(_mm256_max_epi16(a1, zero), max_v);
        b1 = _mm256_min_epi16(_mm256_max_epi16(b1, zero), max_v);
        __m256i pk0 = _mm256_packs_epi16(nnue_pairwise_avx2(a0, b0), nnue_pairwise_avx2(a1, b1));
        _mm256_store_si256((__m256i *)(void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm256_movemask_ps(
                       _mm256_castsi256_ps(_mm256_cmpgt_epi32(pk0, zero)))
                   << (base >> 2U);

        a2 = _mm256_min_epi16(_mm256_max_epi16(a2, zero), max_v);
        b2 = _mm256_min_epi16(_mm256_max_epi16(b2, zero), max_v);
        a3 = _mm256_min_epi16(_mm256_max_epi16(a3, zero), max_v);
        b3 = _mm256_min_epi16(_mm256_max_epi16(b3, zero), max_v);
        __m256i pk1 = _mm256_packs_epi16(nnue_pairwise_avx2(a2, b2), nnue_pairwise_avx2(a3, b3));
        _mm256_store_si256((__m256i *)(void *)(output + base + 32U), pk1);
        nz_mask |= (uint64_t)(uint32_t)_mm256_movemask_ps(
                       _mm256_castsi256_ps(_mm256_cmpgt_epi32(pk1, zero)))
                   << ((base + 32U) >> 2U);
    }
    *psqt_io = psqt_val;
    return nz_mask;
}

static MAKHOS_AVX2_TARGET int32_t evaluate_leaf_delta_fast_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_base_first, uint32_t rc_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_base_first, uint32_t ac_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_base_second, uint32_t rc_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_base_second, uint32_t ac_second,
    size_t bucket, int32_t parent_psqt_first, int32_t parent_psqt_second) {
    union {
        _Alignas(32) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    uint64_t lo_nz = activate_leaf_delta_u2_avx2_sparse_v4(
        inc_model, parent_first, rem_first, rc_base_first, rc_first, add_first, ac_base_first,
        ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_avx2_sparse_v4(
        inc_model, parent_second, rem_second, rc_base_second, rc_second, add_second, ac_base_second,
        ac_second, bucket, &psqt_second, features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_avx2(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                      psqt_second);
}

static MAKHOS_AVX2_TARGET int32_t evaluate_leaf_delta_fast_avx2(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second, size_t bucket,
    int32_t parent_psqt_first, int32_t parent_psqt_second) {
    return evaluate_leaf_delta_fast_v4(inc_model, parent_first, parent_second, rem_first,
                                       v4_scan_base_end(rem_first, rc_first), rc_first, add_first,
                                       v4_scan_base_end(add_first, ac_first), ac_first, rem_second,
                                       v4_scan_base_end(rem_second, rc_second), rc_second,
                                       add_second, v4_scan_base_end(add_second, ac_second),
                                       ac_second, bucket, parent_psqt_first, parent_psqt_second);
}
#else
#if defined(__clang__) || defined(__GNUC__)
static MAKHOS_AVX2_TARGET __attribute__((always_inline)) inline uint64_t
activate_leaf_delta_u2_avx2_sparse(
#else
static MAKHOS_AVX2_TARGET inline uint64_t activate_leaf_delta_u2_avx2_sparse(
#endif
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT parent,
    const uint16_t *MAKHOS_NNUE_RESTRICT removed, uint32_t removed_count,
    const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t added_count, size_t bucket,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_io, int8_t *MAKHOS_NNUE_RESTRICT output) {
    /* 8-YMM paired slices of 64 cols (10 YMM live: a0..a3, b0..b3, zero, max_v):
     * 0 YMM spills, minimal Win64 callee-save XMM pressure, fused active-bucket PSQT delta,
     * works uniformly for FT=256 (2 slices), FT=384 (3 slices), and FT=512 (4 slices). */
    _Static_assert(PAIR_WIDTH % 64 == 0,
                   "AVX2 leaf-delta sparse activation requires PAIR_WIDTH % 64 == 0");
    const __m256i zero = _mm256_setzero_si256();
    const __m256i max_v = _mm256_set1_epi16(FEATURE_SCALE - 1);
    int32_t psqt_val = *psqt_io;
    uint32_t rem_base_end = 0U;
    for (; rem_base_end < removed_count; ++rem_base_end) {
        const uint16_t f = removed[rem_base_end];
        if (f >= PSQT_DIMS) break;
        psqt_val -= model->psqt_weights[f][bucket];
    }
    uint32_t add_base_end = 0U;
    for (; add_base_end < added_count; ++add_base_end) {
        const uint16_t f = added[add_base_end];
        if (f >= PSQT_DIMS) break;
        psqt_val += model->psqt_weights[f][bucket];
    }
    uint64_t nz_mask = 0U;

    for (size_t base = 0U; base < PAIR_WIDTH; base += 64U) {
        __m256i a0 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 0U));
        __m256i a1 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 16U));
        __m256i a2 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 32U));
        __m256i a3 = _mm256_loadu_si256((const __m256i *)(const void *)(parent + base + 48U));
        __m256i b0 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 0U));
        __m256i b1 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 16U));
        __m256i b2 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 32U));
        __m256i b3 =
            _mm256_loadu_si256((const __m256i *)(const void *)(parent + PAIR_WIDTH + base + 48U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[removed[i]];
            a0 = _mm256_sub_epi16(
                a0, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 0U)));
            a1 = _mm256_sub_epi16(
                a1, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 16U)));
            a2 = _mm256_sub_epi16(
                a2, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 32U)));
            a3 = _mm256_sub_epi16(
                a3, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 48U)));
            b0 = _mm256_sub_epi16(
                b0,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm256_sub_epi16(
                b1,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b2 = _mm256_sub_epi16(
                b2,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 32U)));
            b3 = _mm256_sub_epi16(
                b3,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 48U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[added[i]];
            a0 = _mm256_add_epi16(
                a0, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 0U)));
            a1 = _mm256_add_epi16(
                a1, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 16U)));
            a2 = _mm256_add_epi16(
                a2, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 32U)));
            a3 = _mm256_add_epi16(
                a3, _mm256_loadu_si256((const __m256i *)(const void *)(w + base + 48U)));
            b0 = _mm256_add_epi16(
                b0,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 0U)));
            b1 = _mm256_add_epi16(
                b1,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 16U)));
            b2 = _mm256_add_epi16(
                b2,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 32U)));
            b3 = _mm256_add_epi16(
                b3,
                _mm256_loadu_si256((const __m256i *)(const void *)(w + PAIR_WIDTH + base + 48U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[removed[i] - PSQT_DIMS];
            a0 = _mm256_sub_epi16(a0, nnue_load_pair16_avx2(w + base + 0U));
            a1 = _mm256_sub_epi16(a1, nnue_load_pair16_avx2(w + base + 16U));
            a2 = _mm256_sub_epi16(a2, nnue_load_pair16_avx2(w + base + 32U));
            a3 = _mm256_sub_epi16(a3, nnue_load_pair16_avx2(w + base + 48U));
            b0 = _mm256_sub_epi16(b0, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_sub_epi16(b1, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_sub_epi16(b2, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_sub_epi16(b3, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 48U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[added[i] - PSQT_DIMS];
            a0 = _mm256_add_epi16(a0, nnue_load_pair16_avx2(w + base + 0U));
            a1 = _mm256_add_epi16(a1, nnue_load_pair16_avx2(w + base + 16U));
            a2 = _mm256_add_epi16(a2, nnue_load_pair16_avx2(w + base + 32U));
            a3 = _mm256_add_epi16(a3, nnue_load_pair16_avx2(w + base + 48U));
            b0 = _mm256_add_epi16(b0, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 0U));
            b1 = _mm256_add_epi16(b1, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 16U));
            b2 = _mm256_add_epi16(b2, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 32U));
            b3 = _mm256_add_epi16(b3, nnue_load_pair16_avx2(w + PAIR_WIDTH + base + 48U));
        }

        a0 = _mm256_min_epi16(_mm256_max_epi16(a0, zero), max_v);
        b0 = _mm256_min_epi16(_mm256_max_epi16(b0, zero), max_v);
        a1 = _mm256_min_epi16(_mm256_max_epi16(a1, zero), max_v);
        b1 = _mm256_min_epi16(_mm256_max_epi16(b1, zero), max_v);
        __m256i pk0 = _mm256_packs_epi16(nnue_pairwise_avx2(a0, b0), nnue_pairwise_avx2(a1, b1));
        _mm256_store_si256((__m256i *)(void *)(output + base + 0U), pk0);
        nz_mask |= (uint64_t)(uint32_t)_mm256_movemask_ps(
                       _mm256_castsi256_ps(_mm256_cmpgt_epi32(pk0, zero)))
                   << (base >> 2U);

        a2 = _mm256_min_epi16(_mm256_max_epi16(a2, zero), max_v);
        b2 = _mm256_min_epi16(_mm256_max_epi16(b2, zero), max_v);
        a3 = _mm256_min_epi16(_mm256_max_epi16(a3, zero), max_v);
        b3 = _mm256_min_epi16(_mm256_max_epi16(b3, zero), max_v);
        __m256i pk1 = _mm256_packs_epi16(nnue_pairwise_avx2(a2, b2), nnue_pairwise_avx2(a3, b3));
        _mm256_store_si256((__m256i *)(void *)(output + base + 32U), pk1);
        nz_mask |= (uint64_t)(uint32_t)_mm256_movemask_ps(
                       _mm256_castsi256_ps(_mm256_cmpgt_epi32(pk1, zero)))
                   << ((base + 32U) >> 2U);
    }
    *psqt_io = psqt_val;
    return nz_mask;
}

static MAKHOS_AVX2_TARGET int32_t evaluate_leaf_delta_fast_avx2(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_first,
    const int16_t *MAKHOS_NNUE_RESTRICT parent_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_first, uint32_t rc_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_first, uint32_t ac_first,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_second, uint32_t rc_second,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_second, uint32_t ac_second, size_t bucket,
    int32_t parent_psqt_first, int32_t parent_psqt_second) {
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model = &inc_model->scalar;
    union {
        _Alignas(32) int8_t i8[HIDDEN_INPUT_WIDTH];
        int32_t i32[HIDDEN_INPUT_WIDTH / 4U];
    } features;
    int32_t psqt_first = parent_psqt_first;
    int32_t psqt_second = parent_psqt_second;
    uint64_t lo_nz =
        activate_leaf_delta_u2_avx2_sparse(model, parent_first, rem_first, rc_first, add_first,
                                           ac_first, bucket, &psqt_first, features.i8);
    uint64_t hi_nz = activate_leaf_delta_u2_avx2_sparse(model, parent_second, rem_second, rc_second,
                                                        add_second, ac_second, bucket, &psqt_second,
                                                        features.i8 + PAIR_WIDTH);
    return evaluate_sparse_l1_l2_avx2(inc_model, features.i32, lo_nz, hi_nz, bucket, psqt_first,
                                      psqt_second);
}
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
