/* NNUE score conversion, full evaluation and the leaf-delta fast path. */

static inline void native_nnue_init_atanh_lut(void) {
}

#ifndef MAKHOS_NNUE_V4_CP_SCALE
#define MAKHOS_NNUE_V4_CP_SCALE 280
#endif

static inline int native_nnue_score_from_sum(int32_t output_sum) {
    /* Direct-CP logit output: output_sum is Q14 normalized by MAKHOS_NNUE_V4_CP_SCALE. */
    const int64_t scaled = (int64_t)output_sum * MAKHOS_NNUE_V4_CP_SCALE;
    const int cp = (int)(scaled >= 0 ? (scaled + 8192) >> 14 : -((-scaled + 8192) >> 14));
    if (cp >= MAKHOS_NNUE_CP_CLIP) return MAKHOS_NNUE_CP_CLIP;
    if (cp <= -MAKHOS_NNUE_CP_CLIP) return -MAKHOS_NNUE_CP_CLIP;
    return cp;
}

static int native_nnue_evaluate(NativeSearchContext *context, Position position,
                                uint8_t perspective, int ply) {
    const bool pin_clock_zero = context != NULL && search_clock_off(context);
    if (!pin_clock_zero && position.reversible_plies >= 80) return 0;
    int32_t output_sum = 0;
#if MAKHOS_NNUE_FAST_AVX2
    if (MAKHOS_UNLIKELY(context == NULL || ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY ||
                        (perspective != RED && perspective != BLACK) ||
                        !native_nnue_ensure_accumulator(context, ply))) {
        if (context != NULL) {
            context->allocation_failed = true;
            context->stopped = true;
        }
        return 0;
    }
    const int first = perspective == RED ? 0 : 1;
    const int second = first ^ 1;
    const uint8_t eval_slot = context->nnue_slot[ply];
    const size_t bucket =
        v4_piece_king_bucket(context->nnue_pc[eval_slot][first], context->nnue_hk[eval_slot] != 0U);
#if MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2
    output_sum = evaluate_accumulator_sums_sparse_avx2(
        native_nnue_model, context->nnue_sums[eval_slot][first],
        context->nnue_sums[eval_slot][second], bucket, context->nnue_psqt[eval_slot][first][bucket],
        context->nnue_psqt[eval_slot][second][bucket]);
#else
    output_sum = evaluate_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar, context->nnue_sums[eval_slot][first],
        context->nnue_sums[eval_slot][second], bucket, context->nnue_psqt[eval_slot][first][bucket],
        context->nnue_psqt[eval_slot][second][bucket]);
#endif
#else
    if (context == NULL || ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY ||
        !native_nnue_ensure_accumulator(context, ply) ||
        !makhos_nnue_avx2_eval(native_nnue_model, &context->nnue_stack[ply], perspective,
                               &output_sum)) {
        if (context != NULL) {
            context->allocation_failed = true;
            context->stopped = true;
        }
        return 0;
    }
#endif
#if MAKHOS_NNUE_PARITY_GUARD
    uint16_t red[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t black[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t red_count = 0U;
    uint32_t black_count = 0U;
    int32_t refreshed_sum = 0;
    if (!native_nnue_features(position, RED, red, &red_count, pin_clock_zero) ||
        !native_nnue_features(position, BLACK, black, &black_count, pin_clock_zero) ||
        !makhos_nnue_incremental_eval_full(native_nnue_model, red, red_count, black, black_count,
                                           perspective, &refreshed_sum) ||
        refreshed_sum != output_sum) {
        set_error("NNUE search accumulator differs from full refresh");
        context->allocation_failed = true;
        context->stopped = true;
        return 0;
    }
#endif
    ++context->nnue_evaluations;
    return native_nnue_score_from_sum(output_sum);
}

static int native_nnue_evaluate_leaf_ptr(NativeSearchContext *context, const Position *position,
                                         uint8_t perspective, int ply) {
#if defined(MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL) && MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL &&                 \
    MAKHOS_NNUE_FAST_AVX2 && MAKHOS_NNUE_U3 && MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1
    const bool pin_clock_zero = context != NULL && search_clock_off(context);
    if (!pin_clock_zero && position->reversible_plies >= 80) return 0;
    if (MAKHOS_UNLIKELY(context == NULL || ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY ||
                        (perspective != RED && perspective != BLACK))) {
        if (context != NULL) {
            context->allocation_failed = true;
            context->stopped = true;
        }
        return 0;
    }
    const int first = perspective == RED ? 0 : 1;
    const int second = first ^ 1;
    int32_t output_sum = 0;
    if (context->nnue_valid[ply]) {
        const uint8_t slot = context->nnue_slot[ply];
        const size_t bucket =
            v4_piece_king_bucket(context->nnue_pc[slot][first], context->nnue_hk[slot] != 0U);
        output_sum = evaluate_accumulator_sums_sparse_avx2(
            native_nnue_model, context->nnue_sums[slot][first], context->nnue_sums[slot][second],
            bucket, context->nnue_psqt[slot][first][bucket],
            context->nnue_psqt[slot][second][bucket]);
    } else {
        int parent_ply = ply - 1;
#if defined(MAKHOS_SPEEDPACK_V4_NNUE) && MAKHOS_SPEEDPACK_V4_NNUE && MAKHOS_V4_S2_CHAIN
        /* Capture replies often erase the preceding mover's new features.
         * On clockless lines, fold missing capture parents directly into this
         * leaf's exact board-to-board delta while preserving quiet branch points. */
        if (pin_clock_zero) {
            const Position *after = position;
            while (parent_ply > 0 && !context->nnue_valid[parent_ply]) {
                const Position *before = &context->line[parent_ply];
                if (before->turn == RED ? before->black == after->black : before->red == after->red)
                    break;
                after = before;
                --parent_ply;
            }
        }
#endif
        if (MAKHOS_UNLIKELY(ply == 0 || !native_nnue_ensure_accumulator(context, parent_ply))) {
            context->allocation_failed = true;
            context->stopped = true;
            return 0;
        }
        const Position *parent = &context->line[parent_ply];
        if (MAKHOS_UNLIKELY(!pin_clock_zero && parent->reversible_plies >= 80)) {
            set_error("NNUE delta position cannot be encoded");
            context->allocation_failed = true;
            context->stopped = true;
            return 0;
        }
#if defined(MAKHOS_SPEEDPACK_V4_NNUE) && MAKHOS_SPEEDPACK_V4_NNUE
        U3DualDelta delta;
        u3_compute_dual_delta_v4(parent, position, &delta, pin_clock_zero);
        const uint8_t pslot = context->nnue_slot[parent_ply];
        const size_t bucket =
            v4_piece_king_bucket((uint8_t)count_bits(delta.child_occ), position->kings != 0U);
        if (delta.rc == 0U && delta.ac == 0U) {
            output_sum = evaluate_accumulator_sums_sparse_avx2(
                native_nnue_model, context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second], bucket, context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]);
        } else {
            const uint16_t *rem_first = first == 0 ? delta.rem_r : delta.rem_b;
            const uint16_t *add_first = first == 0 ? delta.add_r : delta.add_b;
            const uint16_t *rem_second = first == 0 ? delta.rem_b : delta.rem_r;
            const uint16_t *add_second = first == 0 ? delta.add_b : delta.add_r;
            output_sum = evaluate_leaf_delta_fast_v4(
                native_nnue_model, context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second], rem_first, delta.rc_base, delta.rc, add_first,
                delta.ac_base, delta.ac, rem_second, delta.rc_base, delta.rc, add_second,
                delta.ac_base, delta.ac, bucket, context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]);
            ++context->nnue_updates;
        }
#else
        uint16_t rem_r[MAKHOS_NNUE_MAX_ACTIVE];
        uint16_t add_r[MAKHOS_NNUE_MAX_ACTIVE];
        uint16_t rem_b[MAKHOS_NNUE_MAX_ACTIVE];
        uint16_t add_b[MAKHOS_NNUE_MAX_ACTIVE];
        uint32_t rc = 0U;
        uint32_t ac = 0U;
        uint32_t child_occ = 0U;
        u3_compute_dual_delta(parent, position, rem_r, rem_b, &rc, add_r, add_b, &ac, &child_occ,
                              pin_clock_zero);
        const uint8_t pslot = context->nnue_slot[ply - 1];
        const size_t bucket =
            v4_piece_king_bucket((uint8_t)count_bits(child_occ), position->kings != 0U);
        if (rc == 0U && ac == 0U) {
            output_sum = evaluate_accumulator_sums_sparse_avx2(
                native_nnue_model, context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second], bucket, context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]);
        } else {
            const uint16_t *rem_first = first == 0 ? rem_r : rem_b;
            const uint16_t *add_first = first == 0 ? add_r : add_b;
            const uint16_t *rem_second = first == 0 ? rem_b : rem_r;
            const uint16_t *add_second = first == 0 ? add_b : add_r;
            output_sum = evaluate_leaf_delta_fast_avx2(
                native_nnue_model, context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second], rem_first, rc, add_first, ac, rem_second, rc,
                add_second, ac, bucket, context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]);
            ++context->nnue_updates;
        }
#endif
    }
#if MAKHOS_NNUE_PARITY_GUARD
    uint16_t red[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t black[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t red_count = 0U;
    uint32_t black_count = 0U;
    int32_t refreshed_sum = 0;
    if (!native_nnue_features(*position, RED, red, &red_count, pin_clock_zero) ||
        !native_nnue_features(*position, BLACK, black, &black_count, pin_clock_zero) ||
        !makhos_nnue_incremental_eval_full(native_nnue_model, red, red_count, black, black_count,
                                           perspective, &refreshed_sum) ||
        refreshed_sum != output_sum) {
        set_error("NNUE leaf evaluator differs from full refresh");
        context->allocation_failed = true;
        context->stopped = true;
        return 0;
    }
#endif
    ++context->nnue_evaluations;
    return native_nnue_score_from_sum(output_sum);
#else
    return native_nnue_evaluate(context, *position, perspective, ply);
#endif
}
