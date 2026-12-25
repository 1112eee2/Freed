#include "makhos_nnue_avx2.c"

#if !MAKHOS_NNUE_EXTENDED_ISA

static MAKHOS_AVX2_TARGET int
update_accumulator_sums_avx2(const MakhosNnueScalar *model, const int16_t current[FEATURE_WIDTH],
                             const uint16_t *removed, uint32_t removed_count, const uint16_t *added,
                             uint32_t added_count, int16_t output[FEATURE_WIDTH]) {
    const __m256i maximum = _mm256_set1_epi32(INT16_MAX);
    const __m256i minimum = _mm256_set1_epi32(INT16_MIN);
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 8U) {
        __m128i encoded = _mm_loadu_si128((const __m128i *)(const void *)(current + column));
        __m256i sums = _mm256_cvtepi16_epi32(encoded);
        for (uint32_t index = 0U; index < removed_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[index];
            if (f < PSQT_DIMS) {
                __m128i weight = _mm_loadu_si128(
                    (const __m128i *)(const void *)(model->base_weights[f] + column));
                sums = _mm256_sub_epi32(sums, _mm256_cvtepi16_epi32(weight));
            } else {
                __m128i weight = _mm_loadl_epi64(
                    (const __m128i *)(const void *)(model->pair_weights[f - PSQT_DIMS] + column));
                sums = _mm256_sub_epi32(sums, _mm256_slli_epi32(_mm256_cvtepi8_epi32(weight), 2));
            }
#else
            __m128i weight = _mm_loadu_si128(
                (const __m128i *)(const void *)(model->feature_weights[removed[index]] + column));
            sums = _mm256_sub_epi32(sums, _mm256_cvtepi16_epi32(weight));
#endif
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[index];
            if (f < PSQT_DIMS) {
                __m128i weight = _mm_loadu_si128(
                    (const __m128i *)(const void *)(model->base_weights[f] + column));
                sums = _mm256_add_epi32(sums, _mm256_cvtepi16_epi32(weight));
            } else {
                __m128i weight = _mm_loadl_epi64(
                    (const __m128i *)(const void *)(model->pair_weights[f - PSQT_DIMS] + column));
                sums = _mm256_add_epi32(sums, _mm256_slli_epi32(_mm256_cvtepi8_epi32(weight), 2));
            }
#else
            __m128i weight = _mm_loadu_si128(
                (const __m128i *)(const void *)(model->feature_weights[added[index]] + column));
            sums = _mm256_add_epi32(sums, _mm256_cvtepi16_epi32(weight));
#endif
        }
        __m256i above = _mm256_cmpgt_epi32(sums, maximum);
        __m256i below = _mm256_cmpgt_epi32(minimum, sums);
        if (_mm256_movemask_epi8(_mm256_or_si256(above, below)) != 0) {
            set_error("AVX2 incremental feature update overflow");
            return 0;
        }
        __m128i packed =
            _mm_packs_epi32(_mm256_castsi256_si128(sums), _mm256_extracti128_si256(sums, 1));
        _mm_storeu_si128((__m128i *)(void *)(output + column), packed);
    }
    return 1;
}

MAKHOS_API int makhos_nnue_avx2_update(const void *opaque_model, void *opaque_accumulator,
                                       int perspective, const uint16_t *removed,
                                       uint32_t removed_count, const uint16_t *added,
                                       uint32_t added_count) {
    last_error[0] = '\0';
    if (!avx2_supported_cached()) {
        set_error("AVX2 accumulator update is unavailable on this host");
        return 0;
    }
    MakhosNnueIncrementalModel *model = checked_model(opaque_model);
    MakhosNnueAccumulator *accumulator = checked_accumulator(opaque_accumulator);
    int slot = perspective_slot(perspective);
    if (model == NULL || accumulator == NULL || slot < 0) return 0;
    if (!accumulator->valid || accumulator->model_instance != model->instance) {
        set_error("AVX2 accumulator requires refresh for this model");
        return 0;
    }
    if (!validate_delta_indices(removed, removed_count) ||
        !validate_delta_indices(added, added_count)) {
        return 0;
    }
    for (uint32_t index = 0U; index < removed_count; ++index) {
        if (!active_contains(accumulator, slot, removed[index])) {
            set_error("AVX2 removed feature is not active");
            return 0;
        }
        for (uint32_t added_index = 0U; added_index < added_count; ++added_index) {
            if (removed[index] == added[added_index]) {
                set_error("AVX2 feature cannot be both removed and added");
                return 0;
            }
        }
    }
    for (uint32_t index = 0U; index < added_count; ++index) {
        if (active_contains(accumulator, slot, added[index])) {
            set_error("AVX2 added feature is already active");
            return 0;
        }
    }
    const MakhosNnueScalar *scalar_ref = MAKHOS_INC_SCALAR(model);
    int16_t sums[FEATURE_WIDTH];
    if (!update_accumulator_sums_avx2(scalar_ref, accumulator->sums[slot], removed, removed_count,
                                      added, added_count, sums)) {
        return 0;
    }
    memcpy(accumulator->sums[slot], sums, sizeof(sums));
    for (uint32_t index = 0U; index < removed_count; ++index) {
        active_remove(accumulator, slot, removed[index]);
#if MAKHOS_NNUE_U2
        if (removed[index] < PSQT_DIMS) {
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
                accumulator->psqt[slot][b] -= scalar_ref->psqt_weights[removed[index]][b];
            }
        }
#endif
    }
    for (uint32_t index = 0U; index < added_count; ++index) {
        active_add(accumulator, slot, added[index]);
#if MAKHOS_NNUE_U2
        if (added[index] < PSQT_DIMS) {
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
                accumulator->psqt[slot][b] += scalar_ref->psqt_weights[added[index]][b];
            }
        }
#endif
    }
#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_U3
    accumulator->piece_count[slot] =
        (uint8_t)((int)accumulator->piece_count[slot] + (int)u3_count_pieces(added, added_count) -
                  (int)u3_count_pieces(removed, removed_count));
#if MAKHOS_NNUE_V4 || MAKHOS_NNUE_V5
    accumulator->king_count[slot] =
        (uint8_t)((int)accumulator->king_count[slot] + (int)v4_count_kings(added, added_count) -
                  (int)v4_count_kings(removed, removed_count));
#endif
#else
    accumulator->piece_count[slot] =
        (uint8_t)((int)accumulator->piece_count[slot] + (int)added_count - (int)removed_count);
#endif
#endif
    return 1;
}

#if MAKHOS_NNUE_FAST_AVX2
/* Direct 16-lane int16 parent->child accumulator update for the search hot path.
 * Load-time validate_model_bounds() proves every valid position's accumulator
 * sum fits in [-INT16_MAX, +INT16_MAX], and two's-complement int16 add/sub is
 * exact modulo 2^16 regardless of intermediate ordering. */
static MAKHOS_AVX2_TARGET void update_accumulator_sums_fast_avx2(
    const MakhosNnueScalar *model, const int16_t src[FEATURE_WIDTH], int16_t dst[FEATURE_WIDTH],
    const uint16_t *removed, uint32_t removed_count, const uint16_t *added, uint32_t added_count) {
#if MAKHOS_NNUE_U3 && ((MAKHOS_NNUE_FEATURE_WIDTH % 128) == 0) && !MAKHOS_NNUE_V9
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 128U) {
        __m256i r0 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 0U));
        __m256i r1 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 16U));
        __m256i r2 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 32U));
        __m256i r3 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 48U));
        __m256i r4 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 64U));
        __m256i r5 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 80U));
        __m256i r6 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 96U));
        __m256i r7 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 112U));
        for (uint32_t index = 0U; index < removed_count; ++index) {
            const int16_t *w = model->feature_weights[removed[index]] + base;
            r0 = _mm256_sub_epi16(r0, _mm256_loadu_si256((const __m256i *)(const void *)(w + 0U)));
            r1 = _mm256_sub_epi16(r1, _mm256_loadu_si256((const __m256i *)(const void *)(w + 16U)));
            r2 = _mm256_sub_epi16(r2, _mm256_loadu_si256((const __m256i *)(const void *)(w + 32U)));
            r3 = _mm256_sub_epi16(r3, _mm256_loadu_si256((const __m256i *)(const void *)(w + 48U)));
            r4 = _mm256_sub_epi16(r4, _mm256_loadu_si256((const __m256i *)(const void *)(w + 64U)));
            r5 = _mm256_sub_epi16(r5, _mm256_loadu_si256((const __m256i *)(const void *)(w + 80U)));
            r6 = _mm256_sub_epi16(r6, _mm256_loadu_si256((const __m256i *)(const void *)(w + 96U)));
            r7 =
                _mm256_sub_epi16(r7, _mm256_loadu_si256((const __m256i *)(const void *)(w + 112U)));
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
            const int16_t *w = model->feature_weights[added[index]] + base;
            r0 = _mm256_add_epi16(r0, _mm256_loadu_si256((const __m256i *)(const void *)(w + 0U)));
            r1 = _mm256_add_epi16(r1, _mm256_loadu_si256((const __m256i *)(const void *)(w + 16U)));
            r2 = _mm256_add_epi16(r2, _mm256_loadu_si256((const __m256i *)(const void *)(w + 32U)));
            r3 = _mm256_add_epi16(r3, _mm256_loadu_si256((const __m256i *)(const void *)(w + 48U)));
            r4 = _mm256_add_epi16(r4, _mm256_loadu_si256((const __m256i *)(const void *)(w + 64U)));
            r5 = _mm256_add_epi16(r5, _mm256_loadu_si256((const __m256i *)(const void *)(w + 80U)));
            r6 = _mm256_add_epi16(r6, _mm256_loadu_si256((const __m256i *)(const void *)(w + 96U)));
            r7 =
                _mm256_add_epi16(r7, _mm256_loadu_si256((const __m256i *)(const void *)(w + 112U)));
        }
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 0U), r0);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 16U), r1);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 32U), r2);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 48U), r3);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 64U), r4);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 80U), r5);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 96U), r6);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 112U), r7);
    }
#else
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 16U) {
        __m256i sums = _mm256_loadu_si256((const __m256i *)(const void *)(src + column));
        for (uint32_t index = 0U; index < removed_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[index];
            __m256i w =
                (f < PSQT_DIMS)
                    ? _mm256_loadu_si256(
                          (const __m256i *)(const void *)(model->base_weights[f] + column))
                    : _mm256_slli_epi16(
                          _mm256_cvtepi8_epi16(_mm_loadu_si128(
                              (const __m128i *)(const void *)(model->pair_weights[f - PSQT_DIMS] +
                                                              column))),
                          2);
#else
            __m256i w = _mm256_loadu_si256(
                (const __m256i *)(const void *)(model->feature_weights[removed[index]] + column));
#endif
            sums = _mm256_sub_epi16(sums, w);
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[index];
            __m256i w =
                (f < PSQT_DIMS)
                    ? _mm256_loadu_si256(
                          (const __m256i *)(const void *)(model->base_weights[f] + column))
                    : _mm256_slli_epi16(
                          _mm256_cvtepi8_epi16(_mm_loadu_si128(
                              (const __m128i *)(const void *)(model->pair_weights[f - PSQT_DIMS] +
                                                              column))),
                          2);
#else
            __m256i w = _mm256_loadu_si256(
                (const __m256i *)(const void *)(model->feature_weights[added[index]] + column));
#endif
            sums = _mm256_add_epi16(sums, w);
        }
        _mm256_storeu_si256((__m256i *)(void *)(dst + column), sums);
    }
#endif
}
#endif

#endif /* !MAKHOS_NNUE_EXTENDED_ISA */

#if MAKHOS_NNUE_EXTENDED_ISA

#if MAKHOS_NNUE_BACKEND_SCALAR
MAKHOS_API int makhos_nnue_avx2_update(const void *opaque_model, void *opaque_accumulator,
                                       int perspective, const uint16_t *removed,
                                       uint32_t removed_count, const uint16_t *added,
                                       uint32_t added_count) {
    return makhos_nnue_incremental_update(opaque_model, opaque_accumulator, perspective, removed,
                                          removed_count, added, added_count);
}
#else
#if MAKHOS_NNUE_BACKEND_NEON
#include "simd/makhos_nnue_neon_update.inl"
#elif MAKHOS_NNUE_BACKEND_SSE41
static int update_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                                        const int16_t *MAKHOS_NNUE_RESTRICT current,
                                        const uint16_t *MAKHOS_NNUE_RESTRICT removed,
                                        uint32_t removed_count,
                                        const uint16_t *MAKHOS_NNUE_RESTRICT added,
                                        uint32_t added_count,
                                        int16_t *MAKHOS_NNUE_RESTRICT output) {
    const __m128i maximum = _mm_set1_epi32(INT16_MAX);
    const __m128i minimum = _mm_set1_epi32(INT16_MIN);
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 8U) {
        __m128i encoded = _mm_loadu_si128((const __m128i *)(const void *)(current + column));
        __m128i lo = _mm_cvtepi16_epi32(encoded);
        __m128i hi = _mm_cvtepi16_epi32(_mm_srli_si128(encoded, 8));
        for (uint32_t index = 0U; index < removed_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[index];
            __m128i w = (f < PSQT_DIMS)
                            ? _mm_loadu_si128(
                                  (const __m128i *)(const void *)(model->base_weights[f] + column))
                            : nnue_load_pair8_sse41(model->pair_weights[f - PSQT_DIMS] + column);
#else
            __m128i w = nnue_load_ft8_sse41(model->feature_weights[removed[index]] + column);
#endif
            lo = _mm_sub_epi32(lo, _mm_cvtepi16_epi32(w));
            hi = _mm_sub_epi32(hi, _mm_cvtepi16_epi32(_mm_srli_si128(w, 8)));
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[index];
            __m128i w = (f < PSQT_DIMS)
                            ? _mm_loadu_si128(
                                  (const __m128i *)(const void *)(model->base_weights[f] + column))
                            : nnue_load_pair8_sse41(model->pair_weights[f - PSQT_DIMS] + column);
#else
            __m128i w = nnue_load_ft8_sse41(model->feature_weights[added[index]] + column);
#endif
            lo = _mm_add_epi32(lo, _mm_cvtepi16_epi32(w));
            hi = _mm_add_epi32(hi, _mm_cvtepi16_epi32(_mm_srli_si128(w, 8)));
        }
        __m128i ov_lo = _mm_or_si128(_mm_cmpgt_epi32(lo, maximum), _mm_cmpgt_epi32(minimum, lo));
        __m128i ov_hi = _mm_or_si128(_mm_cmpgt_epi32(hi, maximum), _mm_cmpgt_epi32(minimum, hi));
        if (_mm_movemask_epi8(_mm_or_si128(ov_lo, ov_hi)) != 0) {
            set_error("SSE4.1 incremental feature update overflow");
            return 0;
        }
        _mm_storeu_si128((__m128i *)(void *)(output + column), _mm_packs_epi32(lo, hi));
    }
    return 1;
}
#else
static MAKHOS_AVX2_TARGET int
update_accumulator_sums_avx2(const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model,
                             const int16_t *MAKHOS_NNUE_RESTRICT current,
                             const uint16_t *MAKHOS_NNUE_RESTRICT removed, uint32_t removed_count,
                             const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t added_count,
                             int16_t *MAKHOS_NNUE_RESTRICT output) {
    const __m256i maximum = _mm256_set1_epi32(INT16_MAX);
    const __m256i minimum = _mm256_set1_epi32(INT16_MIN);
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 8U) {
        __m128i encoded = _mm_loadu_si128((const __m128i *)(const void *)(current + column));
        __m256i sums = _mm256_cvtepi16_epi32(encoded);
        for (uint32_t index = 0U; index < removed_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[index];
            if (f < PSQT_DIMS) {
                __m128i weight = _mm_loadu_si128(
                    (const __m128i *)(const void *)(model->base_weights[f] + column));
                sums = _mm256_sub_epi32(sums, _mm256_cvtepi16_epi32(weight));
            } else {
                __m128i weight = _mm_loadl_epi64(
                    (const __m128i *)(const void *)(model->pair_weights[f - PSQT_DIMS] + column));
                sums = _mm256_sub_epi32(sums, _mm256_slli_epi32(_mm256_cvtepi8_epi32(weight), 2));
            }
#else
            __m128i weight = _mm_loadu_si128(
                (const __m128i *)(const void *)(model->feature_weights[removed[index]] + column));
            sums = _mm256_sub_epi32(sums, _mm256_cvtepi16_epi32(weight));
#endif
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[index];
            if (f < PSQT_DIMS) {
                __m128i weight = _mm_loadu_si128(
                    (const __m128i *)(const void *)(model->base_weights[f] + column));
                sums = _mm256_add_epi32(sums, _mm256_cvtepi16_epi32(weight));
            } else {
                __m128i weight = _mm_loadl_epi64(
                    (const __m128i *)(const void *)(model->pair_weights[f - PSQT_DIMS] + column));
                sums = _mm256_add_epi32(sums, _mm256_slli_epi32(_mm256_cvtepi8_epi32(weight), 2));
            }
#else
            __m128i weight = _mm_loadu_si128(
                (const __m128i *)(const void *)(model->feature_weights[added[index]] + column));
            sums = _mm256_add_epi32(sums, _mm256_cvtepi16_epi32(weight));
#endif
        }
        __m256i above = _mm256_cmpgt_epi32(sums, maximum);
        __m256i below = _mm256_cmpgt_epi32(minimum, sums);
        if (_mm256_movemask_epi8(_mm256_or_si256(above, below)) != 0) {
            set_error("AVX2 incremental feature update overflow");
            return 0;
        }
        __m128i packed =
            _mm_packs_epi32(_mm256_castsi256_si128(sums), _mm256_extracti128_si256(sums, 1));
        _mm_storeu_si128((__m128i *)(void *)(output + column), packed);
    }
    return 1;
}
#endif

MAKHOS_API int makhos_nnue_avx2_update(const void *opaque_model, void *opaque_accumulator,
                                       int perspective, const uint16_t *removed,
                                       uint32_t removed_count, const uint16_t *added,
                                       uint32_t added_count) {
    last_error[0] = '\0';
    if (!native_nnue_isa_host_supported()) {
        set_error("NNUE compiled ISA accumulator update is unavailable on this host");
        return 0;
    }
    MakhosNnueIncrementalModel *model = checked_model(opaque_model);
    MakhosNnueAccumulator *accumulator = checked_accumulator(opaque_accumulator);
    int slot = perspective_slot(perspective);
    if (model == NULL || accumulator == NULL || slot < 0) return 0;
    if (!accumulator->valid || accumulator->model_instance != model->instance) {
        set_error("AVX2 accumulator requires refresh for this model");
        return 0;
    }
    if (!validate_delta_indices(removed, removed_count) ||
        !validate_delta_indices(added, added_count)) {
        return 0;
    }
    for (uint32_t index = 0U; index < removed_count; ++index) {
        if (!active_contains(accumulator, slot, removed[index])) {
            set_error("AVX2 removed feature is not active");
            return 0;
        }
        for (uint32_t added_index = 0U; added_index < added_count; ++added_index) {
            if (removed[index] == added[added_index]) {
                set_error("AVX2 feature cannot be both removed and added");
                return 0;
            }
        }
    }
    for (uint32_t index = 0U; index < added_count; ++index) {
        if (active_contains(accumulator, slot, added[index])) {
            set_error("AVX2 added feature is already active");
            return 0;
        }
    }
    const MakhosNnueScalar *scalar_ref = MAKHOS_INC_SCALAR(model);
    int16_t sums[FEATURE_WIDTH];
    if (!update_accumulator_sums_avx2(scalar_ref, accumulator->sums[slot], removed, removed_count,
                                      added, added_count, sums)) {
        return 0;
    }
    memcpy(accumulator->sums[slot], sums, sizeof(sums));
    for (uint32_t index = 0U; index < removed_count; ++index) {
        active_remove(accumulator, slot, removed[index]);
#if MAKHOS_NNUE_U2
        if (removed[index] < PSQT_DIMS) {
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
                accumulator->psqt[slot][b] -= scalar_ref->psqt_weights[removed[index]][b];
            }
        }
#endif
    }
    for (uint32_t index = 0U; index < added_count; ++index) {
        active_add(accumulator, slot, added[index]);
#if MAKHOS_NNUE_U2
        if (added[index] < PSQT_DIMS) {
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
                accumulator->psqt[slot][b] += scalar_ref->psqt_weights[added[index]][b];
            }
        }
#endif
    }
#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_U3
    accumulator->piece_count[slot] =
        (uint8_t)((int)accumulator->piece_count[slot] + (int)u3_count_pieces(added, added_count) -
                  (int)u3_count_pieces(removed, removed_count));
#if MAKHOS_NNUE_V4 || MAKHOS_NNUE_V5
    accumulator->king_count[slot] =
        (uint8_t)((int)accumulator->king_count[slot] + (int)v4_count_kings(added, added_count) -
                  (int)v4_count_kings(removed, removed_count));
#endif
#else
    accumulator->piece_count[slot] =
        (uint8_t)((int)accumulator->piece_count[slot] + (int)added_count - (int)removed_count);
#endif
#endif
    return 1;
}
#endif
#endif /* MAKHOS_NNUE_EXTENDED_ISA (refresh) */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_FAST_AVX2
static MAKHOS_AVX2_TARGET void update_accumulator_sums_fast_avx2(
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT src,
    int16_t *MAKHOS_NNUE_RESTRICT dst, const uint16_t *MAKHOS_NNUE_RESTRICT removed,
    uint32_t removed_count, const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t added_count) {
#if MAKHOS_NNUE_BACKEND_SCALAR
    memcpy(dst, src, sizeof(int16_t) * FEATURE_WIDTH);
    for (uint32_t index = 0U; index < removed_count; ++index) {
        const uint16_t f = removed[index];
        for (size_t column = 0U; column < FEATURE_WIDTH; ++column) {
            dst[column] =
                (int16_t)((uint16_t)dst[column] - (uint16_t)nnue_ft_weight_i16(model, f, column));
        }
    }
    for (uint32_t index = 0U; index < added_count; ++index) {
        const uint16_t f = added[index];
        for (size_t column = 0U; column < FEATURE_WIDTH; ++column) {
            dst[column] =
                (int16_t)((uint16_t)dst[column] + (uint16_t)nnue_ft_weight_i16(model, f, column));
        }
    }
#elif MAKHOS_NNUE_BACKEND_NEON
    update_accumulator_sums_fast_neon(model, src, dst, removed, removed_count, added, added_count);
#elif MAKHOS_NNUE_BACKEND_SSE41
#if (MAKHOS_NNUE_FEATURE_WIDTH % 128) == 0
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 128U) {
        __m128i r0 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 0U));
        __m128i r1 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 8U));
        __m128i r2 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 16U));
        __m128i r3 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 24U));
        __m128i r4 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 32U));
        __m128i r5 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 40U));
        __m128i r6 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 48U));
        __m128i r7 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 56U));
        __m128i r8 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 64U));
        __m128i r9 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 72U));
        __m128i r10 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 80U));
        __m128i r11 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 88U));
        __m128i r12 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 96U));
        __m128i r13 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 104U));
        __m128i r14 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 112U));
        __m128i r15 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 120U));
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < removed_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[index];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f] + base;
                r0 = _mm_sub_epi16(r0, _mm_loadu_si128((const __m128i *)(const void *)(w + 0U)));
                r1 = _mm_sub_epi16(r1, _mm_loadu_si128((const __m128i *)(const void *)(w + 8U)));
                r2 = _mm_sub_epi16(r2, _mm_loadu_si128((const __m128i *)(const void *)(w + 16U)));
                r3 = _mm_sub_epi16(r3, _mm_loadu_si128((const __m128i *)(const void *)(w + 24U)));
                r4 = _mm_sub_epi16(r4, _mm_loadu_si128((const __m128i *)(const void *)(w + 32U)));
                r5 = _mm_sub_epi16(r5, _mm_loadu_si128((const __m128i *)(const void *)(w + 40U)));
                r6 = _mm_sub_epi16(r6, _mm_loadu_si128((const __m128i *)(const void *)(w + 48U)));
                r7 = _mm_sub_epi16(r7, _mm_loadu_si128((const __m128i *)(const void *)(w + 56U)));
                r8 = _mm_sub_epi16(r8, _mm_loadu_si128((const __m128i *)(const void *)(w + 64U)));
                r9 = _mm_sub_epi16(r9, _mm_loadu_si128((const __m128i *)(const void *)(w + 72U)));
                r10 = _mm_sub_epi16(r10, _mm_loadu_si128((const __m128i *)(const void *)(w + 80U)));
                r11 = _mm_sub_epi16(r11, _mm_loadu_si128((const __m128i *)(const void *)(w + 88U)));
                r12 = _mm_sub_epi16(r12, _mm_loadu_si128((const __m128i *)(const void *)(w + 96U)));
                r13 =
                    _mm_sub_epi16(r13, _mm_loadu_si128((const __m128i *)(const void *)(w + 104U)));
                r14 =
                    _mm_sub_epi16(r14, _mm_loadu_si128((const __m128i *)(const void *)(w + 112U)));
                r15 =
                    _mm_sub_epi16(r15, _mm_loadu_si128((const __m128i *)(const void *)(w + 120U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS] + base;
                r0 = _mm_sub_epi16(r0, nnue_load_pair8_sse41(w + 0U));
                r1 = _mm_sub_epi16(r1, nnue_load_pair8_sse41(w + 8U));
                r2 = _mm_sub_epi16(r2, nnue_load_pair8_sse41(w + 16U));
                r3 = _mm_sub_epi16(r3, nnue_load_pair8_sse41(w + 24U));
                r4 = _mm_sub_epi16(r4, nnue_load_pair8_sse41(w + 32U));
                r5 = _mm_sub_epi16(r5, nnue_load_pair8_sse41(w + 40U));
                r6 = _mm_sub_epi16(r6, nnue_load_pair8_sse41(w + 48U));
                r7 = _mm_sub_epi16(r7, nnue_load_pair8_sse41(w + 56U));
                r8 = _mm_sub_epi16(r8, nnue_load_pair8_sse41(w + 64U));
                r9 = _mm_sub_epi16(r9, nnue_load_pair8_sse41(w + 72U));
                r10 = _mm_sub_epi16(r10, nnue_load_pair8_sse41(w + 80U));
                r11 = _mm_sub_epi16(r11, nnue_load_pair8_sse41(w + 88U));
                r12 = _mm_sub_epi16(r12, nnue_load_pair8_sse41(w + 96U));
                r13 = _mm_sub_epi16(r13, nnue_load_pair8_sse41(w + 104U));
                r14 = _mm_sub_epi16(r14, nnue_load_pair8_sse41(w + 112U));
                r15 = _mm_sub_epi16(r15, nnue_load_pair8_sse41(w + 120U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[index]] + base;
            r0 = _mm_sub_epi16(r0, nnue_load_ft8_sse41(w + 0U));
            r1 = _mm_sub_epi16(r1, nnue_load_ft8_sse41(w + 8U));
            r2 = _mm_sub_epi16(r2, nnue_load_ft8_sse41(w + 16U));
            r3 = _mm_sub_epi16(r3, nnue_load_ft8_sse41(w + 24U));
            r4 = _mm_sub_epi16(r4, nnue_load_ft8_sse41(w + 32U));
            r5 = _mm_sub_epi16(r5, nnue_load_ft8_sse41(w + 40U));
            r6 = _mm_sub_epi16(r6, nnue_load_ft8_sse41(w + 48U));
            r7 = _mm_sub_epi16(r7, nnue_load_ft8_sse41(w + 56U));
            r8 = _mm_sub_epi16(r8, nnue_load_ft8_sse41(w + 64U));
            r9 = _mm_sub_epi16(r9, nnue_load_ft8_sse41(w + 72U));
            r10 = _mm_sub_epi16(r10, nnue_load_ft8_sse41(w + 80U));
            r11 = _mm_sub_epi16(r11, nnue_load_ft8_sse41(w + 88U));
            r12 = _mm_sub_epi16(r12, nnue_load_ft8_sse41(w + 96U));
            r13 = _mm_sub_epi16(r13, nnue_load_ft8_sse41(w + 104U));
            r14 = _mm_sub_epi16(r14, nnue_load_ft8_sse41(w + 112U));
            r15 = _mm_sub_epi16(r15, nnue_load_ft8_sse41(w + 120U));
#endif
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < added_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[index];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f] + base;
                r0 = _mm_add_epi16(r0, _mm_loadu_si128((const __m128i *)(const void *)(w + 0U)));
                r1 = _mm_add_epi16(r1, _mm_loadu_si128((const __m128i *)(const void *)(w + 8U)));
                r2 = _mm_add_epi16(r2, _mm_loadu_si128((const __m128i *)(const void *)(w + 16U)));
                r3 = _mm_add_epi16(r3, _mm_loadu_si128((const __m128i *)(const void *)(w + 24U)));
                r4 = _mm_add_epi16(r4, _mm_loadu_si128((const __m128i *)(const void *)(w + 32U)));
                r5 = _mm_add_epi16(r5, _mm_loadu_si128((const __m128i *)(const void *)(w + 40U)));
                r6 = _mm_add_epi16(r6, _mm_loadu_si128((const __m128i *)(const void *)(w + 48U)));
                r7 = _mm_add_epi16(r7, _mm_loadu_si128((const __m128i *)(const void *)(w + 56U)));
                r8 = _mm_add_epi16(r8, _mm_loadu_si128((const __m128i *)(const void *)(w + 64U)));
                r9 = _mm_add_epi16(r9, _mm_loadu_si128((const __m128i *)(const void *)(w + 72U)));
                r10 = _mm_add_epi16(r10, _mm_loadu_si128((const __m128i *)(const void *)(w + 80U)));
                r11 = _mm_add_epi16(r11, _mm_loadu_si128((const __m128i *)(const void *)(w + 88U)));
                r12 = _mm_add_epi16(r12, _mm_loadu_si128((const __m128i *)(const void *)(w + 96U)));
                r13 =
                    _mm_add_epi16(r13, _mm_loadu_si128((const __m128i *)(const void *)(w + 104U)));
                r14 =
                    _mm_add_epi16(r14, _mm_loadu_si128((const __m128i *)(const void *)(w + 112U)));
                r15 =
                    _mm_add_epi16(r15, _mm_loadu_si128((const __m128i *)(const void *)(w + 120U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS] + base;
                r0 = _mm_add_epi16(r0, nnue_load_pair8_sse41(w + 0U));
                r1 = _mm_add_epi16(r1, nnue_load_pair8_sse41(w + 8U));
                r2 = _mm_add_epi16(r2, nnue_load_pair8_sse41(w + 16U));
                r3 = _mm_add_epi16(r3, nnue_load_pair8_sse41(w + 24U));
                r4 = _mm_add_epi16(r4, nnue_load_pair8_sse41(w + 32U));
                r5 = _mm_add_epi16(r5, nnue_load_pair8_sse41(w + 40U));
                r6 = _mm_add_epi16(r6, nnue_load_pair8_sse41(w + 48U));
                r7 = _mm_add_epi16(r7, nnue_load_pair8_sse41(w + 56U));
                r8 = _mm_add_epi16(r8, nnue_load_pair8_sse41(w + 64U));
                r9 = _mm_add_epi16(r9, nnue_load_pair8_sse41(w + 72U));
                r10 = _mm_add_epi16(r10, nnue_load_pair8_sse41(w + 80U));
                r11 = _mm_add_epi16(r11, nnue_load_pair8_sse41(w + 88U));
                r12 = _mm_add_epi16(r12, nnue_load_pair8_sse41(w + 96U));
                r13 = _mm_add_epi16(r13, nnue_load_pair8_sse41(w + 104U));
                r14 = _mm_add_epi16(r14, nnue_load_pair8_sse41(w + 112U));
                r15 = _mm_add_epi16(r15, nnue_load_pair8_sse41(w + 120U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[index]] + base;
            r0 = _mm_add_epi16(r0, nnue_load_ft8_sse41(w + 0U));
            r1 = _mm_add_epi16(r1, nnue_load_ft8_sse41(w + 8U));
            r2 = _mm_add_epi16(r2, nnue_load_ft8_sse41(w + 16U));
            r3 = _mm_add_epi16(r3, nnue_load_ft8_sse41(w + 24U));
            r4 = _mm_add_epi16(r4, nnue_load_ft8_sse41(w + 32U));
            r5 = _mm_add_epi16(r5, nnue_load_ft8_sse41(w + 40U));
            r6 = _mm_add_epi16(r6, nnue_load_ft8_sse41(w + 48U));
            r7 = _mm_add_epi16(r7, nnue_load_ft8_sse41(w + 56U));
            r8 = _mm_add_epi16(r8, nnue_load_ft8_sse41(w + 64U));
            r9 = _mm_add_epi16(r9, nnue_load_ft8_sse41(w + 72U));
            r10 = _mm_add_epi16(r10, nnue_load_ft8_sse41(w + 80U));
            r11 = _mm_add_epi16(r11, nnue_load_ft8_sse41(w + 88U));
            r12 = _mm_add_epi16(r12, nnue_load_ft8_sse41(w + 96U));
            r13 = _mm_add_epi16(r13, nnue_load_ft8_sse41(w + 104U));
            r14 = _mm_add_epi16(r14, nnue_load_ft8_sse41(w + 112U));
            r15 = _mm_add_epi16(r15, nnue_load_ft8_sse41(w + 120U));
#endif
        }
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 0U), r0);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 8U), r1);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 16U), r2);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 24U), r3);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 32U), r4);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 40U), r5);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 48U), r6);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 56U), r7);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 64U), r8);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 72U), r9);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 80U), r10);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 88U), r11);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 96U), r12);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 104U), r13);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 112U), r14);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 120U), r15);
    }
#else
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 8U) {
        __m128i sums = _mm_loadu_si128((const __m128i *)(const void *)(src + column));
        for (uint32_t index = 0U; index < removed_count; ++index) {
            sums = _mm_sub_epi16(
                sums, nnue_load_ft8_sse41(model->feature_weights[removed[index]] + column));
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
            sums = _mm_add_epi16(
                sums, nnue_load_ft8_sse41(model->feature_weights[added[index]] + column));
        }
        _mm_storeu_si128((__m128i *)(void *)(dst + column), sums);
    }
#endif
#elif MAKHOS_NNUE_BACKEND_AVX512VNNI
#if ((MAKHOS_NNUE_FEATURE_WIDTH % 256) == 0) && !MAKHOS_NNUE_V9
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 256U) {
        __m512i r0 = _mm512_loadu_si512((const void *)(src + base + 0U));
        __m512i r1 = _mm512_loadu_si512((const void *)(src + base + 32U));
        __m512i r2 = _mm512_loadu_si512((const void *)(src + base + 64U));
        __m512i r3 = _mm512_loadu_si512((const void *)(src + base + 96U));
        __m512i r4 = _mm512_loadu_si512((const void *)(src + base + 128U));
        __m512i r5 = _mm512_loadu_si512((const void *)(src + base + 160U));
        __m512i r6 = _mm512_loadu_si512((const void *)(src + base + 192U));
        __m512i r7 = _mm512_loadu_si512((const void *)(src + base + 224U));
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < removed_count; ++index) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[index]] + base;
            r0 = _mm512_sub_epi16(r0, nnue_load_ft32_avx512(w + 0U));
            r1 = _mm512_sub_epi16(r1, nnue_load_ft32_avx512(w + 32U));
            r2 = _mm512_sub_epi16(r2, nnue_load_ft32_avx512(w + 64U));
            r3 = _mm512_sub_epi16(r3, nnue_load_ft32_avx512(w + 96U));
            r4 = _mm512_sub_epi16(r4, nnue_load_ft32_avx512(w + 128U));
            r5 = _mm512_sub_epi16(r5, nnue_load_ft32_avx512(w + 160U));
            r6 = _mm512_sub_epi16(r6, nnue_load_ft32_avx512(w + 192U));
            r7 = _mm512_sub_epi16(r7, nnue_load_ft32_avx512(w + 224U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < added_count; ++index) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[index]] + base;
            r0 = _mm512_add_epi16(r0, nnue_load_ft32_avx512(w + 0U));
            r1 = _mm512_add_epi16(r1, nnue_load_ft32_avx512(w + 32U));
            r2 = _mm512_add_epi16(r2, nnue_load_ft32_avx512(w + 64U));
            r3 = _mm512_add_epi16(r3, nnue_load_ft32_avx512(w + 96U));
            r4 = _mm512_add_epi16(r4, nnue_load_ft32_avx512(w + 128U));
            r5 = _mm512_add_epi16(r5, nnue_load_ft32_avx512(w + 160U));
            r6 = _mm512_add_epi16(r6, nnue_load_ft32_avx512(w + 192U));
            r7 = _mm512_add_epi16(r7, nnue_load_ft32_avx512(w + 224U));
        }
        _mm512_storeu_si512((void *)(dst + base + 0U), r0);
        _mm512_storeu_si512((void *)(dst + base + 32U), r1);
        _mm512_storeu_si512((void *)(dst + base + 64U), r2);
        _mm512_storeu_si512((void *)(dst + base + 96U), r3);
        _mm512_storeu_si512((void *)(dst + base + 128U), r4);
        _mm512_storeu_si512((void *)(dst + base + 160U), r5);
        _mm512_storeu_si512((void *)(dst + base + 192U), r6);
        _mm512_storeu_si512((void *)(dst + base + 224U), r7);
    }
#elif (MAKHOS_NNUE_FEATURE_WIDTH % 128) == 0
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 128U) {
        __m512i r0 = _mm512_loadu_si512((const void *)(src + base + 0U));
        __m512i r1 = _mm512_loadu_si512((const void *)(src + base + 32U));
        __m512i r2 = _mm512_loadu_si512((const void *)(src + base + 64U));
        __m512i r3 = _mm512_loadu_si512((const void *)(src + base + 96U));
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < removed_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = removed[index];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f] + base;
                r0 = _mm512_sub_epi16(r0, _mm512_loadu_si512((const void *)(w + 0U)));
                r1 = _mm512_sub_epi16(r1, _mm512_loadu_si512((const void *)(w + 32U)));
                r2 = _mm512_sub_epi16(r2, _mm512_loadu_si512((const void *)(w + 64U)));
                r3 = _mm512_sub_epi16(r3, _mm512_loadu_si512((const void *)(w + 96U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS] + base;
                r0 = _mm512_sub_epi16(r0, nnue_load_pair32_avx512(w + 0U));
                r1 = _mm512_sub_epi16(r1, nnue_load_pair32_avx512(w + 32U));
                r2 = _mm512_sub_epi16(r2, nnue_load_pair32_avx512(w + 64U));
                r3 = _mm512_sub_epi16(r3, nnue_load_pair32_avx512(w + 96U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[index]] + base;
            r0 = _mm512_sub_epi16(r0, nnue_load_ft32_avx512(w + 0U));
            r1 = _mm512_sub_epi16(r1, nnue_load_ft32_avx512(w + 32U));
            r2 = _mm512_sub_epi16(r2, nnue_load_ft32_avx512(w + 64U));
            r3 = _mm512_sub_epi16(r3, nnue_load_ft32_avx512(w + 96U));
#endif
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < added_count; ++index) {
#if MAKHOS_NNUE_V9
            const uint16_t f = added[index];
            if (f < PSQT_DIMS) {
                const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[f] + base;
                r0 = _mm512_add_epi16(r0, _mm512_loadu_si512((const void *)(w + 0U)));
                r1 = _mm512_add_epi16(r1, _mm512_loadu_si512((const void *)(w + 32U)));
                r2 = _mm512_add_epi16(r2, _mm512_loadu_si512((const void *)(w + 64U)));
                r3 = _mm512_add_epi16(r3, _mm512_loadu_si512((const void *)(w + 96U)));
            } else {
                const int8_t *MAKHOS_NNUE_RESTRICT w = model->pair_weights[f - PSQT_DIMS] + base;
                r0 = _mm512_add_epi16(r0, nnue_load_pair32_avx512(w + 0U));
                r1 = _mm512_add_epi16(r1, nnue_load_pair32_avx512(w + 32U));
                r2 = _mm512_add_epi16(r2, nnue_load_pair32_avx512(w + 64U));
                r3 = _mm512_add_epi16(r3, nnue_load_pair32_avx512(w + 96U));
            }
#else
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[index]] + base;
            r0 = _mm512_add_epi16(r0, nnue_load_ft32_avx512(w + 0U));
            r1 = _mm512_add_epi16(r1, nnue_load_ft32_avx512(w + 32U));
            r2 = _mm512_add_epi16(r2, nnue_load_ft32_avx512(w + 64U));
            r3 = _mm512_add_epi16(r3, nnue_load_ft32_avx512(w + 96U));
#endif
        }
        _mm512_storeu_si512((void *)(dst + base + 0U), r0);
        _mm512_storeu_si512((void *)(dst + base + 32U), r1);
        _mm512_storeu_si512((void *)(dst + base + 64U), r2);
        _mm512_storeu_si512((void *)(dst + base + 96U), r3);
    }
#else
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 32U) {
        __m512i sums = _mm512_loadu_si512((const void *)(src + column));
        for (uint32_t index = 0U; index < removed_count; ++index) {
            sums = _mm512_sub_epi16(
                sums, nnue_load_ft32_avx512(model->feature_weights[removed[index]] + column));
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
            sums = _mm512_add_epi16(
                sums, nnue_load_ft32_avx512(model->feature_weights[added[index]] + column));
        }
        _mm512_storeu_si512((void *)(dst + column), sums);
    }
#endif
#else /* AVX2 / AVXVNNI: register-resident 16-YMM (256-col) or 8-YMM (128-col) update */
#if ((MAKHOS_NNUE_FEATURE_WIDTH % 256) == 0) && !MAKHOS_NNUE_V9
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 256U) {
        __m256i r0 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 0U));
        __m256i r1 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 16U));
        __m256i r2 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 32U));
        __m256i r3 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 48U));
        __m256i r4 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 64U));
        __m256i r5 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 80U));
        __m256i r6 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 96U));
        __m256i r7 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 112U));
        __m256i r8 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 128U));
        __m256i r9 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 144U));
        __m256i r10 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 160U));
        __m256i r11 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 176U));
        __m256i r12 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 192U));
        __m256i r13 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 208U));
        __m256i r14 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 224U));
        __m256i r15 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 240U));
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < removed_count; ++index) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[index]] + base;
            r0 = _mm256_sub_epi16(r0, nnue_load_ft16_avx2(w + 0U));
            r1 = _mm256_sub_epi16(r1, nnue_load_ft16_avx2(w + 16U));
            r2 = _mm256_sub_epi16(r2, nnue_load_ft16_avx2(w + 32U));
            r3 = _mm256_sub_epi16(r3, nnue_load_ft16_avx2(w + 48U));
            r4 = _mm256_sub_epi16(r4, nnue_load_ft16_avx2(w + 64U));
            r5 = _mm256_sub_epi16(r5, nnue_load_ft16_avx2(w + 80U));
            r6 = _mm256_sub_epi16(r6, nnue_load_ft16_avx2(w + 96U));
            r7 = _mm256_sub_epi16(r7, nnue_load_ft16_avx2(w + 112U));
            r8 = _mm256_sub_epi16(r8, nnue_load_ft16_avx2(w + 128U));
            r9 = _mm256_sub_epi16(r9, nnue_load_ft16_avx2(w + 144U));
            r10 = _mm256_sub_epi16(r10, nnue_load_ft16_avx2(w + 160U));
            r11 = _mm256_sub_epi16(r11, nnue_load_ft16_avx2(w + 176U));
            r12 = _mm256_sub_epi16(r12, nnue_load_ft16_avx2(w + 192U));
            r13 = _mm256_sub_epi16(r13, nnue_load_ft16_avx2(w + 208U));
            r14 = _mm256_sub_epi16(r14, nnue_load_ft16_avx2(w + 224U));
            r15 = _mm256_sub_epi16(r15, nnue_load_ft16_avx2(w + 240U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < added_count; ++index) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[index]] + base;
            r0 = _mm256_add_epi16(r0, nnue_load_ft16_avx2(w + 0U));
            r1 = _mm256_add_epi16(r1, nnue_load_ft16_avx2(w + 16U));
            r2 = _mm256_add_epi16(r2, nnue_load_ft16_avx2(w + 32U));
            r3 = _mm256_add_epi16(r3, nnue_load_ft16_avx2(w + 48U));
            r4 = _mm256_add_epi16(r4, nnue_load_ft16_avx2(w + 64U));
            r5 = _mm256_add_epi16(r5, nnue_load_ft16_avx2(w + 80U));
            r6 = _mm256_add_epi16(r6, nnue_load_ft16_avx2(w + 96U));
            r7 = _mm256_add_epi16(r7, nnue_load_ft16_avx2(w + 112U));
            r8 = _mm256_add_epi16(r8, nnue_load_ft16_avx2(w + 128U));
            r9 = _mm256_add_epi16(r9, nnue_load_ft16_avx2(w + 144U));
            r10 = _mm256_add_epi16(r10, nnue_load_ft16_avx2(w + 160U));
            r11 = _mm256_add_epi16(r11, nnue_load_ft16_avx2(w + 176U));
            r12 = _mm256_add_epi16(r12, nnue_load_ft16_avx2(w + 192U));
            r13 = _mm256_add_epi16(r13, nnue_load_ft16_avx2(w + 208U));
            r14 = _mm256_add_epi16(r14, nnue_load_ft16_avx2(w + 224U));
            r15 = _mm256_add_epi16(r15, nnue_load_ft16_avx2(w + 240U));
        }
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 0U), r0);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 16U), r1);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 32U), r2);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 48U), r3);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 64U), r4);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 80U), r5);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 96U), r6);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 112U), r7);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 128U), r8);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 144U), r9);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 160U), r10);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 176U), r11);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 192U), r12);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 208U), r13);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 224U), r14);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 240U), r15);
    }
#elif (MAKHOS_NNUE_FEATURE_WIDTH % 128) == 0
#if MAKHOS_NNUE_V9
    uint32_t rem_base_end = 0U;
    while (rem_base_end < removed_count && removed[rem_base_end] < PSQT_DIMS)
        ++rem_base_end;
    uint32_t add_base_end = 0U;
    while (add_base_end < added_count && added[add_base_end] < PSQT_DIMS)
        ++add_base_end;
#endif
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 128U) {
        __m256i r0 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 0U));
        __m256i r1 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 16U));
        __m256i r2 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 32U));
        __m256i r3 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 48U));
        __m256i r4 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 64U));
        __m256i r5 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 80U));
        __m256i r6 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 96U));
        __m256i r7 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 112U));
#if MAKHOS_NNUE_V9
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < rem_base_end; ++index) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[removed[index]] + base;
            r0 = _mm256_sub_epi16(r0, _mm256_loadu_si256((const __m256i *)(const void *)(w + 0U)));
            r1 = _mm256_sub_epi16(r1, _mm256_loadu_si256((const __m256i *)(const void *)(w + 16U)));
            r2 = _mm256_sub_epi16(r2, _mm256_loadu_si256((const __m256i *)(const void *)(w + 32U)));
            r3 = _mm256_sub_epi16(r3, _mm256_loadu_si256((const __m256i *)(const void *)(w + 48U)));
            r4 = _mm256_sub_epi16(r4, _mm256_loadu_si256((const __m256i *)(const void *)(w + 64U)));
            r5 = _mm256_sub_epi16(r5, _mm256_loadu_si256((const __m256i *)(const void *)(w + 80U)));
            r6 = _mm256_sub_epi16(r6, _mm256_loadu_si256((const __m256i *)(const void *)(w + 96U)));
            r7 =
                _mm256_sub_epi16(r7, _mm256_loadu_si256((const __m256i *)(const void *)(w + 112U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < add_base_end; ++index) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->base_weights[added[index]] + base;
            r0 = _mm256_add_epi16(r0, _mm256_loadu_si256((const __m256i *)(const void *)(w + 0U)));
            r1 = _mm256_add_epi16(r1, _mm256_loadu_si256((const __m256i *)(const void *)(w + 16U)));
            r2 = _mm256_add_epi16(r2, _mm256_loadu_si256((const __m256i *)(const void *)(w + 32U)));
            r3 = _mm256_add_epi16(r3, _mm256_loadu_si256((const __m256i *)(const void *)(w + 48U)));
            r4 = _mm256_add_epi16(r4, _mm256_loadu_si256((const __m256i *)(const void *)(w + 64U)));
            r5 = _mm256_add_epi16(r5, _mm256_loadu_si256((const __m256i *)(const void *)(w + 80U)));
            r6 = _mm256_add_epi16(r6, _mm256_loadu_si256((const __m256i *)(const void *)(w + 96U)));
            r7 =
                _mm256_add_epi16(r7, _mm256_loadu_si256((const __m256i *)(const void *)(w + 112U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = rem_base_end; index < removed_count; ++index) {
            const int8_t *MAKHOS_NNUE_RESTRICT w =
                model->pair_weights[removed[index] - PSQT_DIMS] + base;
            r0 = _mm256_sub_epi16(r0, nnue_load_pair16_avx2(w + 0U));
            r1 = _mm256_sub_epi16(r1, nnue_load_pair16_avx2(w + 16U));
            r2 = _mm256_sub_epi16(r2, nnue_load_pair16_avx2(w + 32U));
            r3 = _mm256_sub_epi16(r3, nnue_load_pair16_avx2(w + 48U));
            r4 = _mm256_sub_epi16(r4, nnue_load_pair16_avx2(w + 64U));
            r5 = _mm256_sub_epi16(r5, nnue_load_pair16_avx2(w + 80U));
            r6 = _mm256_sub_epi16(r6, nnue_load_pair16_avx2(w + 96U));
            r7 = _mm256_sub_epi16(r7, nnue_load_pair16_avx2(w + 112U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = add_base_end; index < added_count; ++index) {
            const int8_t *MAKHOS_NNUE_RESTRICT w =
                model->pair_weights[added[index] - PSQT_DIMS] + base;
            r0 = _mm256_add_epi16(r0, nnue_load_pair16_avx2(w + 0U));
            r1 = _mm256_add_epi16(r1, nnue_load_pair16_avx2(w + 16U));
            r2 = _mm256_add_epi16(r2, nnue_load_pair16_avx2(w + 32U));
            r3 = _mm256_add_epi16(r3, nnue_load_pair16_avx2(w + 48U));
            r4 = _mm256_add_epi16(r4, nnue_load_pair16_avx2(w + 64U));
            r5 = _mm256_add_epi16(r5, nnue_load_pair16_avx2(w + 80U));
            r6 = _mm256_add_epi16(r6, nnue_load_pair16_avx2(w + 96U));
            r7 = _mm256_add_epi16(r7, nnue_load_pair16_avx2(w + 112U));
        }
#else
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < removed_count; ++index) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[removed[index]] + base;
            r0 = _mm256_sub_epi16(r0, nnue_load_ft16_avx2(w + 0U));
            r1 = _mm256_sub_epi16(r1, nnue_load_ft16_avx2(w + 16U));
            r2 = _mm256_sub_epi16(r2, nnue_load_ft16_avx2(w + 32U));
            r3 = _mm256_sub_epi16(r3, nnue_load_ft16_avx2(w + 48U));
            r4 = _mm256_sub_epi16(r4, nnue_load_ft16_avx2(w + 64U));
            r5 = _mm256_sub_epi16(r5, nnue_load_ft16_avx2(w + 80U));
            r6 = _mm256_sub_epi16(r6, nnue_load_ft16_avx2(w + 96U));
            r7 = _mm256_sub_epi16(r7, nnue_load_ft16_avx2(w + 112U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (uint32_t index = 0U; index < added_count; ++index) {
            const int16_t *MAKHOS_NNUE_RESTRICT w = model->feature_weights[added[index]] + base;
            r0 = _mm256_add_epi16(r0, nnue_load_ft16_avx2(w + 0U));
            r1 = _mm256_add_epi16(r1, nnue_load_ft16_avx2(w + 16U));
            r2 = _mm256_add_epi16(r2, nnue_load_ft16_avx2(w + 32U));
            r3 = _mm256_add_epi16(r3, nnue_load_ft16_avx2(w + 48U));
            r4 = _mm256_add_epi16(r4, nnue_load_ft16_avx2(w + 64U));
            r5 = _mm256_add_epi16(r5, nnue_load_ft16_avx2(w + 80U));
            r6 = _mm256_add_epi16(r6, nnue_load_ft16_avx2(w + 96U));
            r7 = _mm256_add_epi16(r7, nnue_load_ft16_avx2(w + 112U));
        }
#endif
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 0U), r0);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 16U), r1);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 32U), r2);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 48U), r3);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 64U), r4);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 80U), r5);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 96U), r6);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 112U), r7);
    }
#else
    for (size_t column = 0U; column < FEATURE_WIDTH; column += 16U) {
        __m256i sums = _mm256_loadu_si256((const __m256i *)(const void *)(src + column));
        for (uint32_t index = 0U; index < removed_count; ++index) {
            sums = _mm256_sub_epi16(
                sums, nnue_load_ft16_avx2(model->feature_weights[removed[index]] + column));
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
            sums = _mm256_add_epi16(
                sums, nnue_load_ft16_avx2(model->feature_weights[added[index]] + column));
        }
        _mm256_storeu_si256((__m256i *)(void *)(dst + column), sums);
    }
#endif
#endif
}
#endif /* MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_FAST_AVX2 (sums) */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_FAST_AVX2 && MAKHOS_SPEEDPACK_V3 && MAKHOS_NNUE_U2
#define MAKHOS_HAS_NNUE_DUAL_UPDATE 1
static MAKHOS_AVX2_TARGET void update_accumulator_dual_fast_avx2(
    const MakhosNnueScalar *MAKHOS_NNUE_RESTRICT model, const int16_t *MAKHOS_NNUE_RESTRICT src_r,
    int16_t *MAKHOS_NNUE_RESTRICT dst_r, const int16_t *MAKHOS_NNUE_RESTRICT src_b,
    int16_t *MAKHOS_NNUE_RESTRICT dst_b, const uint16_t *MAKHOS_NNUE_RESTRICT rem_r,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_b, uint32_t rc,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_r, const uint16_t *MAKHOS_NNUE_RESTRICT add_b,
    uint32_t ac, const int32_t *MAKHOS_NNUE_RESTRICT psqt_src_r,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_dst_r, const int32_t *MAKHOS_NNUE_RESTRICT psqt_src_b,
    int32_t *MAKHOS_NNUE_RESTRICT psqt_dst_b) {
    if (rc == 0U && ac == 0U) {
        memcpy(dst_r, src_r, sizeof(int16_t) * FEATURE_WIDTH);
        memcpy(dst_b, src_b, sizeof(int16_t) * FEATURE_WIDTH);
        memcpy(psqt_dst_r, psqt_src_r, sizeof(int32_t) * OUTPUT_BUCKETS);
        memcpy(psqt_dst_b, psqt_src_b, sizeof(int32_t) * OUTPUT_BUCKETS);
        return;
    }
    update_accumulator_sums_fast_avx2(model, src_r, dst_r, rem_r, rc, add_r, ac);
    update_accumulator_sums_fast_avx2(model, src_b, dst_b, rem_b, rc, add_b, ac);
#if (MAKHOS_NNUE_BUCKETS == 2) && MAKHOS_NNUE_BACKEND_NEON
    int32x2_t pr = vld1_s32(psqt_src_r);
    int32x2_t pb = vld1_s32(psqt_src_b);
    for (uint32_t i = 0U; i < rc; ++i) {
        pr = vsub_s32(pr, vld1_s32(model->psqt_weights[rem_r[i]]));
        pb = vsub_s32(pb, vld1_s32(model->psqt_weights[rem_b[i]]));
    }
    for (uint32_t i = 0U; i < ac; ++i) {
        pr = vadd_s32(pr, vld1_s32(model->psqt_weights[add_r[i]]));
        pb = vadd_s32(pb, vld1_s32(model->psqt_weights[add_b[i]]));
    }
    vst1_s32(psqt_dst_r, pr);
    vst1_s32(psqt_dst_b, pb);
#elif (MAKHOS_NNUE_BUCKETS == 8) && MAKHOS_NNUE_BACKEND_NEON
    int32x4_t pr0 = vld1q_s32(psqt_src_r + 0U);
    int32x4_t pr1 = vld1q_s32(psqt_src_r + 4U);
    int32x4_t pb0 = vld1q_s32(psqt_src_b + 0U);
    int32x4_t pb1 = vld1q_s32(psqt_src_b + 4U);
    for (uint32_t i = 0U; i < rc; ++i) {
#if (defined(MAKHOS_NNUE_V4) && MAKHOS_NNUE_V4) || (defined(MAKHOS_NNUE_V5) && MAKHOS_NNUE_V5)
        if (rem_r[i] >= PSQT_DIMS) break;
#endif
        pr0 = vsubq_s32(pr0, vld1q_s32(model->psqt_weights[rem_r[i]] + 0U));
        pr1 = vsubq_s32(pr1, vld1q_s32(model->psqt_weights[rem_r[i]] + 4U));
        pb0 = vsubq_s32(pb0, vld1q_s32(model->psqt_weights[rem_b[i]] + 0U));
        pb1 = vsubq_s32(pb1, vld1q_s32(model->psqt_weights[rem_b[i]] + 4U));
    }
    for (uint32_t i = 0U; i < ac; ++i) {
#if (defined(MAKHOS_NNUE_V4) && MAKHOS_NNUE_V4) || (defined(MAKHOS_NNUE_V5) && MAKHOS_NNUE_V5)
        if (add_r[i] >= PSQT_DIMS) break;
#endif
        pr0 = vaddq_s32(pr0, vld1q_s32(model->psqt_weights[add_r[i]] + 0U));
        pr1 = vaddq_s32(pr1, vld1q_s32(model->psqt_weights[add_r[i]] + 4U));
        pb0 = vaddq_s32(pb0, vld1q_s32(model->psqt_weights[add_b[i]] + 0U));
        pb1 = vaddq_s32(pb1, vld1q_s32(model->psqt_weights[add_b[i]] + 4U));
    }
    vst1q_s32(psqt_dst_r + 0U, pr0);
    vst1q_s32(psqt_dst_r + 4U, pr1);
    vst1q_s32(psqt_dst_b + 0U, pb0);
    vst1q_s32(psqt_dst_b + 4U, pb1);
#elif (MAKHOS_NNUE_BUCKETS == 2) && !MAKHOS_NNUE_BACKEND_SCALAR
    __m128i pr = _mm_loadl_epi64((const __m128i *)(const void *)psqt_src_r);
    __m128i pb = _mm_loadl_epi64((const __m128i *)(const void *)psqt_src_b);
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
    for (uint32_t i = 0U; i < rc; ++i) {
        pr = _mm_sub_epi32(
            pr, _mm_loadl_epi64((const __m128i *)(const void *)model->psqt_weights[rem_r[i]]));
        pb = _mm_sub_epi32(
            pb, _mm_loadl_epi64((const __m128i *)(const void *)model->psqt_weights[rem_b[i]]));
    }
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
    for (uint32_t i = 0U; i < ac; ++i) {
        pr = _mm_add_epi32(
            pr, _mm_loadl_epi64((const __m128i *)(const void *)model->psqt_weights[add_r[i]]));
        pb = _mm_add_epi32(
            pb, _mm_loadl_epi64((const __m128i *)(const void *)model->psqt_weights[add_b[i]]));
    }
    _mm_storel_epi64((__m128i *)(void *)psqt_dst_r, pr);
    _mm_storel_epi64((__m128i *)(void *)psqt_dst_b, pb);
#elif (MAKHOS_NNUE_BUCKETS == 8) &&                                                                \
    (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI || MAKHOS_NNUE_BACKEND_AVX512VNNI)
    __m256i pr = _mm256_loadu_si256((const __m256i *)(const void *)psqt_src_r);
    __m256i pb = _mm256_loadu_si256((const __m256i *)(const void *)psqt_src_b);
    for (uint32_t i = 0U; i < rc; ++i) {
        if (rem_r[i] >= PSQT_DIMS) break;
        pr = _mm256_sub_epi32(
            pr, _mm256_loadu_si256((const __m256i *)(const void *)model->psqt_weights[rem_r[i]]));
        pb = _mm256_sub_epi32(
            pb, _mm256_loadu_si256((const __m256i *)(const void *)model->psqt_weights[rem_b[i]]));
    }
    for (uint32_t i = 0U; i < ac; ++i) {
        if (add_r[i] >= PSQT_DIMS) break;
        pr = _mm256_add_epi32(
            pr, _mm256_loadu_si256((const __m256i *)(const void *)model->psqt_weights[add_r[i]]));
        pb = _mm256_add_epi32(
            pb, _mm256_loadu_si256((const __m256i *)(const void *)model->psqt_weights[add_b[i]]));
    }
    _mm256_storeu_si256((__m256i *)(void *)psqt_dst_r, pr);
    _mm256_storeu_si256((__m256i *)(void *)psqt_dst_b, pb);
#elif (MAKHOS_NNUE_BUCKETS == 12) && MAKHOS_NNUE_BACKEND_NEON
    int32x4_t pr0 = vld1q_s32(psqt_src_r + 0U);
    int32x4_t pr1 = vld1q_s32(psqt_src_r + 4U);
    int32x4_t pr2 = vld1q_s32(psqt_src_r + 8U);
    int32x4_t pb0 = vld1q_s32(psqt_src_b + 0U);
    int32x4_t pb1 = vld1q_s32(psqt_src_b + 4U);
    int32x4_t pb2 = vld1q_s32(psqt_src_b + 8U);
    for (uint32_t i = 0U; i < rc; ++i) {
        if (rem_r[i] >= PSQT_DIMS) break;
        pr0 = vsubq_s32(pr0, vld1q_s32(model->psqt_weights[rem_r[i]] + 0U));
        pr1 = vsubq_s32(pr1, vld1q_s32(model->psqt_weights[rem_r[i]] + 4U));
        pr2 = vsubq_s32(pr2, vld1q_s32(model->psqt_weights[rem_r[i]] + 8U));
        pb0 = vsubq_s32(pb0, vld1q_s32(model->psqt_weights[rem_b[i]] + 0U));
        pb1 = vsubq_s32(pb1, vld1q_s32(model->psqt_weights[rem_b[i]] + 4U));
        pb2 = vsubq_s32(pb2, vld1q_s32(model->psqt_weights[rem_b[i]] + 8U));
    }
    for (uint32_t i = 0U; i < ac; ++i) {
        if (add_r[i] >= PSQT_DIMS) break;
        pr0 = vaddq_s32(pr0, vld1q_s32(model->psqt_weights[add_r[i]] + 0U));
        pr1 = vaddq_s32(pr1, vld1q_s32(model->psqt_weights[add_r[i]] + 4U));
        pr2 = vaddq_s32(pr2, vld1q_s32(model->psqt_weights[add_r[i]] + 8U));
        pb0 = vaddq_s32(pb0, vld1q_s32(model->psqt_weights[add_b[i]] + 0U));
        pb1 = vaddq_s32(pb1, vld1q_s32(model->psqt_weights[add_b[i]] + 4U));
        pb2 = vaddq_s32(pb2, vld1q_s32(model->psqt_weights[add_b[i]] + 8U));
    }
    vst1q_s32(psqt_dst_r + 0U, pr0);
    vst1q_s32(psqt_dst_r + 4U, pr1);
    vst1q_s32(psqt_dst_r + 8U, pr2);
    vst1q_s32(psqt_dst_b + 0U, pb0);
    vst1q_s32(psqt_dst_b + 4U, pb1);
    vst1q_s32(psqt_dst_b + 8U, pb2);
#elif (MAKHOS_NNUE_BUCKETS == 12) &&                                                               \
    (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI || MAKHOS_NNUE_BACKEND_AVX512VNNI)
    __m256i pr0 = _mm256_loadu_si256((const __m256i *)(const void *)(psqt_src_r + 0U));
    __m128i pr1 = _mm_loadu_si128((const __m128i *)(const void *)(psqt_src_r + 8U));
    __m256i pb0 = _mm256_loadu_si256((const __m256i *)(const void *)(psqt_src_b + 0U));
    __m128i pb1 = _mm_loadu_si128((const __m128i *)(const void *)(psqt_src_b + 8U));
    for (uint32_t i = 0U; i < rc; ++i) {
        if (rem_r[i] >= PSQT_DIMS) break;
        pr0 = _mm256_sub_epi32(
            pr0, _mm256_loadu_si256(
                     (const __m256i *)(const void *)(model->psqt_weights[rem_r[i]] + 0U)));
        pr1 = _mm_sub_epi32(
            pr1,
            _mm_loadu_si128((const __m128i *)(const void *)(model->psqt_weights[rem_r[i]] + 8U)));
        pb0 = _mm256_sub_epi32(
            pb0, _mm256_loadu_si256(
                     (const __m256i *)(const void *)(model->psqt_weights[rem_b[i]] + 0U)));
        pb1 = _mm_sub_epi32(
            pb1,
            _mm_loadu_si128((const __m128i *)(const void *)(model->psqt_weights[rem_b[i]] + 8U)));
    }
    for (uint32_t i = 0U; i < ac; ++i) {
        if (add_r[i] >= PSQT_DIMS) break;
        pr0 = _mm256_add_epi32(
            pr0, _mm256_loadu_si256(
                     (const __m256i *)(const void *)(model->psqt_weights[add_r[i]] + 0U)));
        pr1 = _mm_add_epi32(
            pr1,
            _mm_loadu_si128((const __m128i *)(const void *)(model->psqt_weights[add_r[i]] + 8U)));
        pb0 = _mm256_add_epi32(
            pb0, _mm256_loadu_si256(
                     (const __m256i *)(const void *)(model->psqt_weights[add_b[i]] + 0U)));
        pb1 = _mm_add_epi32(
            pb1,
            _mm_loadu_si128((const __m128i *)(const void *)(model->psqt_weights[add_b[i]] + 8U)));
    }
    _mm256_storeu_si256((__m256i *)(void *)(psqt_dst_r + 0U), pr0);
    _mm_storeu_si128((__m128i *)(void *)(psqt_dst_r + 8U), pr1);
    _mm256_storeu_si256((__m256i *)(void *)(psqt_dst_b + 0U), pb0);
    _mm_storeu_si128((__m128i *)(void *)(psqt_dst_b + 8U), pb1);
#else
    int32_t pr[OUTPUT_BUCKETS];
    int32_t pb[OUTPUT_BUCKETS];
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        pr[b] = psqt_src_r[b];
        pb[b] = psqt_src_b[b];
    }
    for (uint32_t i = 0U; i < rc; ++i) {
        if (rem_r[i] < PSQT_DIMS) {
            const int32_t *wr = model->psqt_weights[rem_r[i]];
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b)
                pr[b] -= wr[b];
        }
        if (rem_b[i] < PSQT_DIMS) {
            const int32_t *wb = model->psqt_weights[rem_b[i]];
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b)
                pb[b] -= wb[b];
        }
    }
    for (uint32_t i = 0U; i < ac; ++i) {
        if (add_r[i] < PSQT_DIMS) {
            const int32_t *wr = model->psqt_weights[add_r[i]];
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b)
                pr[b] += wr[b];
        }
        if (add_b[i] < PSQT_DIMS) {
            const int32_t *wb = model->psqt_weights[add_b[i]];
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b)
                pb[b] += wb[b];
        }
    }
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        psqt_dst_r[b] = pr[b];
        psqt_dst_b[b] = pb[b];
    }
#endif
}
#endif /* MAKHOS_SPEEDPACK_V3 && MAKHOS_NNUE_U2 */

#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_FAST_AVX2 && MAKHOS_SPEEDPACK_V3 && MAKHOS_NNUE_U2 &&  \
    MAKHOS_SPEEDPACK_V4_NNUE
static MAKHOS_AVX2_TARGET void update_accumulator_sums_fast_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT src, int16_t *MAKHOS_NNUE_RESTRICT dst,
    const uint16_t *MAKHOS_NNUE_RESTRICT removed, uint32_t rem_base_end, uint32_t removed_count,
    const uint16_t *MAKHOS_NNUE_RESTRICT added, uint32_t add_base_end, uint32_t added_count) {
#if MAKHOS_NNUE_BACKEND_SCALAR
    memcpy(dst, src, sizeof(int16_t) * FEATURE_WIDTH);
    for (uint32_t i = 0U; i < rem_base_end; ++i) {
        const int16_t *w = inc_model->base_weights[removed[i]];
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            dst[c] = (int16_t)((uint16_t)dst[c] - (uint16_t)w[c]);
        }
    }
    for (uint32_t i = 0U; i < add_base_end; ++i) {
        const int16_t *w = inc_model->base_weights[added[i]];
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            dst[c] = (int16_t)((uint16_t)dst[c] + (uint16_t)w[c]);
        }
    }
    if ((removed_count - rem_base_end) != 0U || (added_count - add_base_end) != 0U) {
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            int32_t pd = 0;
            for (uint32_t i = rem_base_end; i < removed_count; ++i) {
                pd -= (int32_t)inc_model->pair_weights[removed[i] - PSQT_DIMS][c];
            }
            for (uint32_t i = add_base_end; i < added_count; ++i) {
                pd += (int32_t)inc_model->pair_weights[added[i] - PSQT_DIMS][c];
            }
            dst[c] = (int16_t)((uint16_t)dst[c] + (uint16_t)((uint32_t)pd << 2U));
        }
    }
#elif MAKHOS_NNUE_BACKEND_NEON
    update_accumulator_sums_fast_v4_neon(inc_model, src, dst, removed, rem_base_end, removed_count,
                                         added, add_base_end, added_count);
#else
    _Static_assert((FEATURE_WIDTH % 128) == 0, "SpeedPackV4 expects FEATURE_WIDTH % 128 == 0");
#if MAKHOS_NNUE_BACKEND_SSE41
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 64U) {
        __m128i r0 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 0U));
        __m128i r1 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 8U));
        __m128i r2 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 16U));
        __m128i r3 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 24U));
        __m128i r4 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 32U));
        __m128i r5 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 40U));
        __m128i r6 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 48U));
        __m128i r7 = _mm_loadu_si128((const __m128i *)(const void *)(src + base + 56U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]] + base;
            r0 = _mm_sub_epi16(r0, _mm_load_si128((const __m128i *)(const void *)(w + 0U)));
            r1 = _mm_sub_epi16(r1, _mm_load_si128((const __m128i *)(const void *)(w + 8U)));
            r2 = _mm_sub_epi16(r2, _mm_load_si128((const __m128i *)(const void *)(w + 16U)));
            r3 = _mm_sub_epi16(r3, _mm_load_si128((const __m128i *)(const void *)(w + 24U)));
            r4 = _mm_sub_epi16(r4, _mm_load_si128((const __m128i *)(const void *)(w + 32U)));
            r5 = _mm_sub_epi16(r5, _mm_load_si128((const __m128i *)(const void *)(w + 40U)));
            r6 = _mm_sub_epi16(r6, _mm_load_si128((const __m128i *)(const void *)(w + 48U)));
            r7 = _mm_sub_epi16(r7, _mm_load_si128((const __m128i *)(const void *)(w + 56U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]] + base;
            r0 = _mm_add_epi16(r0, _mm_load_si128((const __m128i *)(const void *)(w + 0U)));
            r1 = _mm_add_epi16(r1, _mm_load_si128((const __m128i *)(const void *)(w + 8U)));
            r2 = _mm_add_epi16(r2, _mm_load_si128((const __m128i *)(const void *)(w + 16U)));
            r3 = _mm_add_epi16(r3, _mm_load_si128((const __m128i *)(const void *)(w + 24U)));
            r4 = _mm_add_epi16(r4, _mm_load_si128((const __m128i *)(const void *)(w + 32U)));
            r5 = _mm_add_epi16(r5, _mm_load_si128((const __m128i *)(const void *)(w + 40U)));
            r6 = _mm_add_epi16(r6, _mm_load_si128((const __m128i *)(const void *)(w + 48U)));
            r7 = _mm_add_epi16(r7, _mm_load_si128((const __m128i *)(const void *)(w + 56U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS] + base;
            r0 = _mm_sub_epi16(r0, nnue_load_pair8_sse41(w + 0U));
            r1 = _mm_sub_epi16(r1, nnue_load_pair8_sse41(w + 8U));
            r2 = _mm_sub_epi16(r2, nnue_load_pair8_sse41(w + 16U));
            r3 = _mm_sub_epi16(r3, nnue_load_pair8_sse41(w + 24U));
            r4 = _mm_sub_epi16(r4, nnue_load_pair8_sse41(w + 32U));
            r5 = _mm_sub_epi16(r5, nnue_load_pair8_sse41(w + 40U));
            r6 = _mm_sub_epi16(r6, nnue_load_pair8_sse41(w + 48U));
            r7 = _mm_sub_epi16(r7, nnue_load_pair8_sse41(w + 56U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS] + base;
            r0 = _mm_add_epi16(r0, nnue_load_pair8_sse41(w + 0U));
            r1 = _mm_add_epi16(r1, nnue_load_pair8_sse41(w + 8U));
            r2 = _mm_add_epi16(r2, nnue_load_pair8_sse41(w + 16U));
            r3 = _mm_add_epi16(r3, nnue_load_pair8_sse41(w + 24U));
            r4 = _mm_add_epi16(r4, nnue_load_pair8_sse41(w + 32U));
            r5 = _mm_add_epi16(r5, nnue_load_pair8_sse41(w + 40U));
            r6 = _mm_add_epi16(r6, nnue_load_pair8_sse41(w + 48U));
            r7 = _mm_add_epi16(r7, nnue_load_pair8_sse41(w + 56U));
        }
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 0U), r0);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 8U), r1);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 16U), r2);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 24U), r3);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 32U), r4);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 40U), r5);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 48U), r6);
        _mm_storeu_si128((__m128i *)(void *)(dst + base + 56U), r7);
    }
#elif MAKHOS_NNUE_BACKEND_AVX512VNNI
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 128U) {
        __m512i r0 = _mm512_loadu_si512((const void *)(src + base + 0U));
        __m512i r1 = _mm512_loadu_si512((const void *)(src + base + 32U));
        __m512i r2 = _mm512_loadu_si512((const void *)(src + base + 64U));
        __m512i r3 = _mm512_loadu_si512((const void *)(src + base + 96U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]] + base;
            r0 = _mm512_sub_epi16(r0, _mm512_load_si512((const void *)(w + 0U)));
            r1 = _mm512_sub_epi16(r1, _mm512_load_si512((const void *)(w + 32U)));
            r2 = _mm512_sub_epi16(r2, _mm512_load_si512((const void *)(w + 64U)));
            r3 = _mm512_sub_epi16(r3, _mm512_load_si512((const void *)(w + 96U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]] + base;
            r0 = _mm512_add_epi16(r0, _mm512_load_si512((const void *)(w + 0U)));
            r1 = _mm512_add_epi16(r1, _mm512_load_si512((const void *)(w + 32U)));
            r2 = _mm512_add_epi16(r2, _mm512_load_si512((const void *)(w + 64U)));
            r3 = _mm512_add_epi16(r3, _mm512_load_si512((const void *)(w + 96U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS] + base;
            r0 = _mm512_sub_epi16(r0, nnue_load_pair32_avx512(w + 0U));
            r1 = _mm512_sub_epi16(r1, nnue_load_pair32_avx512(w + 32U));
            r2 = _mm512_sub_epi16(r2, nnue_load_pair32_avx512(w + 64U));
            r3 = _mm512_sub_epi16(r3, nnue_load_pair32_avx512(w + 96U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS] + base;
            r0 = _mm512_add_epi16(r0, nnue_load_pair32_avx512(w + 0U));
            r1 = _mm512_add_epi16(r1, nnue_load_pair32_avx512(w + 32U));
            r2 = _mm512_add_epi16(r2, nnue_load_pair32_avx512(w + 64U));
            r3 = _mm512_add_epi16(r3, nnue_load_pair32_avx512(w + 96U));
        }
        _mm512_storeu_si512((void *)(dst + base + 0U), r0);
        _mm512_storeu_si512((void *)(dst + base + 32U), r1);
        _mm512_storeu_si512((void *)(dst + base + 64U), r2);
        _mm512_storeu_si512((void *)(dst + base + 96U), r3);
    }
#else /* AVX2 / AVXVNNI: zero-spill 8-YMM slice, zero stack pointer array */
    for (size_t base = 0U; base < FEATURE_WIDTH; base += 128U) {
        __m256i r0 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 0U));
        __m256i r1 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 16U));
        __m256i r2 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 32U));
        __m256i r3 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 48U));
        __m256i r4 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 64U));
        __m256i r5 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 80U));
        __m256i r6 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 96U));
        __m256i r7 = _mm256_loadu_si256((const __m256i *)(const void *)(src + base + 112U));
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < rem_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[removed[i]] + base;
            r0 = _mm256_sub_epi16(r0, _mm256_load_si256((const __m256i *)(const void *)(w + 0U)));
            r1 = _mm256_sub_epi16(r1, _mm256_load_si256((const __m256i *)(const void *)(w + 16U)));
            r2 = _mm256_sub_epi16(r2, _mm256_load_si256((const __m256i *)(const void *)(w + 32U)));
            r3 = _mm256_sub_epi16(r3, _mm256_load_si256((const __m256i *)(const void *)(w + 48U)));
            r4 = _mm256_sub_epi16(r4, _mm256_load_si256((const __m256i *)(const void *)(w + 64U)));
            r5 = _mm256_sub_epi16(r5, _mm256_load_si256((const __m256i *)(const void *)(w + 80U)));
            r6 = _mm256_sub_epi16(r6, _mm256_load_si256((const __m256i *)(const void *)(w + 96U)));
            r7 = _mm256_sub_epi16(r7, _mm256_load_si256((const __m256i *)(const void *)(w + 112U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = 0U; i < add_base_end; ++i) {
            const int16_t *w = inc_model->base_weights[added[i]] + base;
            r0 = _mm256_add_epi16(r0, _mm256_load_si256((const __m256i *)(const void *)(w + 0U)));
            r1 = _mm256_add_epi16(r1, _mm256_load_si256((const __m256i *)(const void *)(w + 16U)));
            r2 = _mm256_add_epi16(r2, _mm256_load_si256((const __m256i *)(const void *)(w + 32U)));
            r3 = _mm256_add_epi16(r3, _mm256_load_si256((const __m256i *)(const void *)(w + 48U)));
            r4 = _mm256_add_epi16(r4, _mm256_load_si256((const __m256i *)(const void *)(w + 64U)));
            r5 = _mm256_add_epi16(r5, _mm256_load_si256((const __m256i *)(const void *)(w + 80U)));
            r6 = _mm256_add_epi16(r6, _mm256_load_si256((const __m256i *)(const void *)(w + 96U)));
            r7 = _mm256_add_epi16(r7, _mm256_load_si256((const __m256i *)(const void *)(w + 112U)));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = rem_base_end; i < removed_count; ++i) {
            const int8_t *w = inc_model->pair_weights[removed[i] - PSQT_DIMS] + base;
            r0 = _mm256_sub_epi16(r0, nnue_load_pair16_avx2(w + 0U));
            r1 = _mm256_sub_epi16(r1, nnue_load_pair16_avx2(w + 16U));
            r2 = _mm256_sub_epi16(r2, nnue_load_pair16_avx2(w + 32U));
            r3 = _mm256_sub_epi16(r3, nnue_load_pair16_avx2(w + 48U));
            r4 = _mm256_sub_epi16(r4, nnue_load_pair16_avx2(w + 64U));
            r5 = _mm256_sub_epi16(r5, nnue_load_pair16_avx2(w + 80U));
            r6 = _mm256_sub_epi16(r6, nnue_load_pair16_avx2(w + 96U));
            r7 = _mm256_sub_epi16(r7, nnue_load_pair16_avx2(w + 112U));
        }
#if defined(__clang__)
#pragma clang loop unroll(disable) vectorize(disable)
#endif
        for (uint32_t i = add_base_end; i < added_count; ++i) {
            const int8_t *w = inc_model->pair_weights[added[i] - PSQT_DIMS] + base;
            r0 = _mm256_add_epi16(r0, nnue_load_pair16_avx2(w + 0U));
            r1 = _mm256_add_epi16(r1, nnue_load_pair16_avx2(w + 16U));
            r2 = _mm256_add_epi16(r2, nnue_load_pair16_avx2(w + 32U));
            r3 = _mm256_add_epi16(r3, nnue_load_pair16_avx2(w + 48U));
            r4 = _mm256_add_epi16(r4, nnue_load_pair16_avx2(w + 64U));
            r5 = _mm256_add_epi16(r5, nnue_load_pair16_avx2(w + 80U));
            r6 = _mm256_add_epi16(r6, nnue_load_pair16_avx2(w + 96U));
            r7 = _mm256_add_epi16(r7, nnue_load_pair16_avx2(w + 112U));
        }
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 0U), r0);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 16U), r1);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 32U), r2);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 48U), r3);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 64U), r4);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 80U), r5);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 96U), r6);
        _mm256_storeu_si256((__m256i *)(void *)(dst + base + 112U), r7);
    }
#endif
#endif
}

static MAKHOS_AVX2_TARGET void update_accumulator_dual_fast_v4(
    const MakhosNnueIncrementalModel *MAKHOS_NNUE_RESTRICT inc_model,
    const int16_t *MAKHOS_NNUE_RESTRICT src_r, int16_t *MAKHOS_NNUE_RESTRICT dst_r,
    const int16_t *MAKHOS_NNUE_RESTRICT src_b, int16_t *MAKHOS_NNUE_RESTRICT dst_b,
    const uint16_t *MAKHOS_NNUE_RESTRICT rem_r, const uint16_t *MAKHOS_NNUE_RESTRICT rem_b,
    uint32_t rc_base, uint32_t rc, const uint16_t *MAKHOS_NNUE_RESTRICT add_r,
    const uint16_t *MAKHOS_NNUE_RESTRICT add_b, uint32_t ac_base, uint32_t ac,
    const int32_t *MAKHOS_NNUE_RESTRICT psqt_src_r, int32_t *MAKHOS_NNUE_RESTRICT psqt_dst_r,
    const int32_t *MAKHOS_NNUE_RESTRICT psqt_src_b, int32_t *MAKHOS_NNUE_RESTRICT psqt_dst_b) {
    if (rc == 0U && ac == 0U) {
        memcpy(dst_r, src_r, sizeof(int16_t) * FEATURE_WIDTH);
        memcpy(dst_b, src_b, sizeof(int16_t) * FEATURE_WIDTH);
        memcpy(psqt_dst_r, psqt_src_r, sizeof(int32_t) * OUTPUT_BUCKETS);
        memcpy(psqt_dst_b, psqt_src_b, sizeof(int32_t) * OUTPUT_BUCKETS);
        return;
    }
    update_accumulator_sums_fast_v4(inc_model, src_r, dst_r, rem_r, rc_base, rc, add_r, ac_base,
                                    ac);
    update_accumulator_sums_fast_v4(inc_model, src_b, dst_b, rem_b, rc_base, rc, add_b, ac_base,
                                    ac);
#if (MAKHOS_NNUE_BUCKETS == 8) && MAKHOS_NNUE_BACKEND_NEON
    int32x4_t pr0 = vld1q_s32(psqt_src_r + 0U);
    int32x4_t pr1 = vld1q_s32(psqt_src_r + 4U);
    int32x4_t pb0 = vld1q_s32(psqt_src_b + 0U);
    int32x4_t pb1 = vld1q_s32(psqt_src_b + 4U);
    for (uint32_t i = 0U; i < rc_base; ++i) {
        const int32_t *wr = inc_model->psqt_weights[rem_r[i]];
        const int32_t *wb = inc_model->psqt_weights[rem_b[i]];
        pr0 = vsubq_s32(pr0, vld1q_s32(wr + 0U));
        pr1 = vsubq_s32(pr1, vld1q_s32(wr + 4U));
        pb0 = vsubq_s32(pb0, vld1q_s32(wb + 0U));
        pb1 = vsubq_s32(pb1, vld1q_s32(wb + 4U));
    }
    for (uint32_t i = 0U; i < ac_base; ++i) {
        const int32_t *wr = inc_model->psqt_weights[add_r[i]];
        const int32_t *wb = inc_model->psqt_weights[add_b[i]];
        pr0 = vaddq_s32(pr0, vld1q_s32(wr + 0U));
        pr1 = vaddq_s32(pr1, vld1q_s32(wr + 4U));
        pb0 = vaddq_s32(pb0, vld1q_s32(wb + 0U));
        pb1 = vaddq_s32(pb1, vld1q_s32(wb + 4U));
    }
    vst1q_s32(psqt_dst_r + 0U, pr0);
    vst1q_s32(psqt_dst_r + 4U, pr1);
    vst1q_s32(psqt_dst_b + 0U, pb0);
    vst1q_s32(psqt_dst_b + 4U, pb1);
#elif (MAKHOS_NNUE_BUCKETS == 12) && MAKHOS_NNUE_BACKEND_NEON
    int32x4_t pr0 = vld1q_s32(psqt_src_r + 0U);
    int32x4_t pr1 = vld1q_s32(psqt_src_r + 4U);
    int32x4_t pr2 = vld1q_s32(psqt_src_r + 8U);
    int32x4_t pb0 = vld1q_s32(psqt_src_b + 0U);
    int32x4_t pb1 = vld1q_s32(psqt_src_b + 4U);
    int32x4_t pb2 = vld1q_s32(psqt_src_b + 8U);
    for (uint32_t i = 0U; i < rc_base; ++i) {
        const int32_t *wr = inc_model->psqt_weights[rem_r[i]];
        const int32_t *wb = inc_model->psqt_weights[rem_b[i]];
        pr0 = vsubq_s32(pr0, vld1q_s32(wr + 0U));
        pr1 = vsubq_s32(pr1, vld1q_s32(wr + 4U));
        pr2 = vsubq_s32(pr2, vld1q_s32(wr + 8U));
        pb0 = vsubq_s32(pb0, vld1q_s32(wb + 0U));
        pb1 = vsubq_s32(pb1, vld1q_s32(wb + 4U));
        pb2 = vsubq_s32(pb2, vld1q_s32(wb + 8U));
    }
    for (uint32_t i = 0U; i < ac_base; ++i) {
        const int32_t *wr = inc_model->psqt_weights[add_r[i]];
        const int32_t *wb = inc_model->psqt_weights[add_b[i]];
        pr0 = vaddq_s32(pr0, vld1q_s32(wr + 0U));
        pr1 = vaddq_s32(pr1, vld1q_s32(wr + 4U));
        pr2 = vaddq_s32(pr2, vld1q_s32(wr + 8U));
        pb0 = vaddq_s32(pb0, vld1q_s32(wb + 0U));
        pb1 = vaddq_s32(pb1, vld1q_s32(wb + 4U));
        pb2 = vaddq_s32(pb2, vld1q_s32(wb + 8U));
    }
    vst1q_s32(psqt_dst_r + 0U, pr0);
    vst1q_s32(psqt_dst_r + 4U, pr1);
    vst1q_s32(psqt_dst_r + 8U, pr2);
    vst1q_s32(psqt_dst_b + 0U, pb0);
    vst1q_s32(psqt_dst_b + 4U, pb1);
    vst1q_s32(psqt_dst_b + 8U, pb2);
#elif (MAKHOS_NNUE_BUCKETS == 8) &&                                                                \
    (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI || MAKHOS_NNUE_BACKEND_AVX512VNNI)
    __m256i pr = _mm256_loadu_si256((const __m256i *)(const void *)psqt_src_r);
    __m256i pb = _mm256_loadu_si256((const __m256i *)(const void *)psqt_src_b);
    for (uint32_t i = 0U; i < rc_base; ++i) {
        pr = _mm256_sub_epi32(
            pr,
            _mm256_load_si256((const __m256i *)(const void *)inc_model->psqt_weights[rem_r[i]]));
        pb = _mm256_sub_epi32(
            pb,
            _mm256_load_si256((const __m256i *)(const void *)inc_model->psqt_weights[rem_b[i]]));
    }
    for (uint32_t i = 0U; i < ac_base; ++i) {
        pr = _mm256_add_epi32(
            pr,
            _mm256_load_si256((const __m256i *)(const void *)inc_model->psqt_weights[add_r[i]]));
        pb = _mm256_add_epi32(
            pb,
            _mm256_load_si256((const __m256i *)(const void *)inc_model->psqt_weights[add_b[i]]));
    }
    _mm256_storeu_si256((__m256i *)(void *)psqt_dst_r, pr);
    _mm256_storeu_si256((__m256i *)(void *)psqt_dst_b, pb);
#elif (MAKHOS_NNUE_BUCKETS == 12) &&                                                               \
    (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI || MAKHOS_NNUE_BACKEND_AVX512VNNI)
    __m256i pr0 = _mm256_loadu_si256((const __m256i *)(const void *)(psqt_src_r + 0U));
    __m128i pr1 = _mm_loadu_si128((const __m128i *)(const void *)(psqt_src_r + 8U));
    __m256i pb0 = _mm256_loadu_si256((const __m256i *)(const void *)(psqt_src_b + 0U));
    __m128i pb1 = _mm_loadu_si128((const __m128i *)(const void *)(psqt_src_b + 8U));
    for (uint32_t i = 0U; i < rc_base; ++i) {
        const int32_t *wr = inc_model->psqt_weights[rem_r[i]];
        const int32_t *wb = inc_model->psqt_weights[rem_b[i]];
        pr0 = _mm256_sub_epi32(pr0, _mm256_loadu_si256((const __m256i *)(const void *)(wr + 0U)));
        pr1 = _mm_sub_epi32(pr1, _mm_loadu_si128((const __m128i *)(const void *)(wr + 8U)));
        pb0 = _mm256_sub_epi32(pb0, _mm256_loadu_si256((const __m256i *)(const void *)(wb + 0U)));
        pb1 = _mm_sub_epi32(pb1, _mm_loadu_si128((const __m128i *)(const void *)(wb + 8U)));
    }
    for (uint32_t i = 0U; i < ac_base; ++i) {
        const int32_t *wr = inc_model->psqt_weights[add_r[i]];
        const int32_t *wb = inc_model->psqt_weights[add_b[i]];
        pr0 = _mm256_add_epi32(pr0, _mm256_loadu_si256((const __m256i *)(const void *)(wr + 0U)));
        pr1 = _mm_add_epi32(pr1, _mm_loadu_si128((const __m128i *)(const void *)(wr + 8U)));
        pb0 = _mm256_add_epi32(pb0, _mm256_loadu_si256((const __m256i *)(const void *)(wb + 0U)));
        pb1 = _mm_add_epi32(pb1, _mm_loadu_si128((const __m128i *)(const void *)(wb + 8U)));
    }
    _mm256_storeu_si256((__m256i *)(void *)(psqt_dst_r + 0U), pr0);
    _mm_storeu_si128((__m128i *)(void *)(psqt_dst_r + 8U), pr1);
    _mm256_storeu_si256((__m256i *)(void *)(psqt_dst_b + 0U), pb0);
    _mm_storeu_si128((__m128i *)(void *)(psqt_dst_b + 8U), pb1);
#else
    int32_t pr[OUTPUT_BUCKETS];
    int32_t pb[OUTPUT_BUCKETS];
    memcpy(pr, psqt_src_r, sizeof(pr));
    memcpy(pb, psqt_src_b, sizeof(pb));
    for (uint32_t i = 0U; i < rc_base; ++i) {
        const int32_t *wr = inc_model->psqt_weights[rem_r[i]];
        const int32_t *wb = inc_model->psqt_weights[rem_b[i]];
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            pr[b] -= wr[b];
            pb[b] -= wb[b];
        }
    }
    for (uint32_t i = 0U; i < ac_base; ++i) {
        const int32_t *wr = inc_model->psqt_weights[add_r[i]];
        const int32_t *wb = inc_model->psqt_weights[add_b[i]];
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            pr[b] += wr[b];
            pb[b] += wb[b];
        }
    }
    memcpy(psqt_dst_r, pr, sizeof(pr));
    memcpy(psqt_dst_b, pb, sizeof(pb));
#endif
}
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
