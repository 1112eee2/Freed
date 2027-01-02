/* Per-ply NNUE stack: root refresh, invalidation and lazy child materialization. */

#define MAKHOS_NNUE_HOST_READY() native_nnue_isa_host_supported()

static void native_nnue_initialize_stack(NativeSearchContext *context) {
#if MAKHOS_NNUE_FAST_AVX2
    (void)context;
#else
    for (size_t ply = 0U; ply <= MAKHOS_SEARCH_MAX_PLY; ++ply) {
        context->nnue_stack[ply].magic = INCREMENTAL_ACCUMULATOR_MAGIC;
    }
#endif
}

static bool native_nnue_refresh_root(NativeSearchContext *context, Position root) {
    const bool pin_clock_zero = search_clock_off(context);
    uint16_t red[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t black[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t red_count = 0U;
    uint32_t black_count = 0U;
#if MAKHOS_NNUE_FAST_AVX2
    MakhosNnueAccumulator root_acc;
    memset(&root_acc, 0, sizeof(root_acc));
    root_acc.magic = INCREMENTAL_ACCUMULATOR_MAGIC;
    if (MAKHOS_UNLIKELY(native_nnue_model == NULL ||
                        !native_nnue_features(root, RED, red, &red_count, pin_clock_zero) ||
                        !native_nnue_features(root, BLACK, black, &black_count, pin_clock_zero) ||
                        !makhos_nnue_incremental_refresh(native_nnue_model, &root_acc, red,
                                                         red_count, black, black_count))) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    memcpy(context->nnue_sums[0], root_acc.sums, sizeof(context->nnue_sums[0]));
    memcpy(context->nnue_psqt[0], root_acc.psqt, sizeof(context->nnue_psqt[0]));
    context->nnue_pc[0][0] = root_acc.piece_count[0];
    context->nnue_pc[0][1] = root_acc.piece_count[1];
    context->nnue_hk[0] = (root_acc.king_count[0] != 0U) ? 1U : 0U;
#else
    if (native_nnue_model == NULL ||
        !native_nnue_features(root, RED, red, &red_count, pin_clock_zero) ||
        !native_nnue_features(root, BLACK, black, &black_count, pin_clock_zero) ||
        !makhos_nnue_incremental_refresh(native_nnue_model, &context->nnue_stack[0], red, red_count,
                                         black, black_count)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
#endif
    memset(context->nnue_valid, 0, sizeof(context->nnue_valid));
    context->nnue_valid[0] = 1U;
#if MAKHOS_NNUE_FAST_AVX2
    context->nnue_slot[0] = 0U;
#endif
    ++context->nnue_refreshes;
    return true;
}

static bool native_nnue_perspective_delta(Position parent, Position child, uint8_t perspective,
                                          uint16_t removed[MAKHOS_NNUE_MAX_ACTIVE],
                                          uint32_t *removed_count,
                                          uint16_t added[MAKHOS_NNUE_MAX_ACTIVE],
                                          uint32_t *added_count, bool pin_clock_zero) {
    if ((perspective != RED && perspective != BLACK) ||
        (!pin_clock_zero && (parent.reversible_plies >= 80 || child.reversible_plies >= 80))) {
        set_error("NNUE delta position cannot be encoded");
        return false;
    }
    *removed_count = 0U;
    *added_count = 0U;
    uint32_t parent_occupied = parent.red | parent.black;
    uint32_t child_occupied = child.red | child.black;
    uint32_t changed =
        (parent.red ^ child.red) | (parent.black ^ child.black) | (parent.kings ^ child.kings);
    uint32_t changed_orig = changed;
    while (changed != 0U) {
        int square = pop_lsb(&changed);
        uint32_t bit = UINT32_C(1) << square;
        if ((parent_occupied & bit) != 0U) {
            removed[(*removed_count)++] = native_nnue_piece_feature(parent, square, perspective);
        }
        if ((child_occupied & bit) != 0U) {
            added[(*added_count)++] = native_nnue_piece_feature(child, square, perspective);
        }
    }
    if (!pin_clock_zero) {
        uint16_t parent_bucket =
            parent.reversible_plies == 0 ? 0U : (uint16_t)(1U + parent.reversible_plies / 10U);
        uint16_t child_bucket =
            child.reversible_plies == 0 ? 0U : (uint16_t)(1U + child.reversible_plies / 10U);
        if (parent_bucket != child_bucket) {
            removed[(*removed_count)++] = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + parent_bucket);
            added[(*added_count)++] = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + child_bucket);
        }
    }
    uint64_t seen_edges = 0U;
    uint32_t ch = changed_orig;
    while (ch != 0U) {
        int sq = pop_lsb(&ch);
        uint32_t csq = perspective == BLACK ? (uint32_t)sq : (uint32_t)(31 - sq);
        uint32_t ec = U3_CSQ_EDGE_COUNT[csq];
        for (uint32_t k = 0U; k < ec; ++k) {
            uint32_t e = U3_CSQ_EDGES[csq][k];
            uint64_t ebit = UINT64_C(1) << e;
            if ((seen_edges & ebit) != 0U) continue;
            seen_edges |= ebit;
            int pa = perspective == BLACK ? (int)U3_PAIR_A[e] : (31 - (int)U3_PAIR_A[e]);
            int pb = perspective == BLACK ? (int)U3_PAIR_B[e] : (31 - (int)U3_PAIR_B[e]);
            uint32_t ba = UINT32_C(1) << pa;
            uint32_t bb = UINT32_C(1) << pb;
            bool had_old = ((parent_occupied & ba) != 0U) && ((parent_occupied & bb) != 0U);
            bool has_new = ((child_occupied & ba) != 0U) && ((child_occupied & bb) != 0U);
            uint16_t old_f = 0U;
            uint16_t new_f = 0U;
            if (had_old) {
                uint16_t ca = native_nnue_piece_category(parent, pa, perspective);
                uint16_t cb = native_nnue_piece_category(parent, pb, perspective);
                old_f = (uint16_t)(MAKHOS_NNUE_PAIR_OFFSET + e * 16U + ca * 4U + cb);
            }
            if (has_new) {
                uint16_t ca = native_nnue_piece_category(child, pa, perspective);
                uint16_t cb = native_nnue_piece_category(child, pb, perspective);
                new_f = (uint16_t)(MAKHOS_NNUE_PAIR_OFFSET + e * 16U + ca * 4U + cb);
            }
            if (had_old && has_new && old_f == new_f) continue;
            if (had_old) removed[(*removed_count)++] = old_f;
            if (has_new) added[(*added_count)++] = new_f;
        }
    }
    return true;
}

static bool native_nnue_materialize_child(NativeSearchContext *context, Position child,
                                          int child_ply) {
    const bool pin_clock_zero = search_clock_off(context);
    if (MAKHOS_UNLIKELY(child_ply < 1 || child_ply > MAKHOS_SEARCH_MAX_PLY)) {
        set_error("NNUE child ply is invalid");
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    if (MAKHOS_UNLIKELY(!pin_clock_zero && child.reversible_plies >= 80)) {
#if MAKHOS_NNUE_FAST_AVX2
        context->nnue_slot[child_ply] = (uint8_t)child_ply;
        memset(context->nnue_sums[child_ply], 0, sizeof(context->nnue_sums[child_ply]));
        memset(context->nnue_psqt[child_ply], 0, sizeof(context->nnue_psqt[child_ply]));
        context->nnue_pc[child_ply][0] = 0U;
        context->nnue_pc[child_ply][1] = 0U;
#else
        memset(&context->nnue_stack[child_ply], 0, sizeof(context->nnue_stack[child_ply]));
        context->nnue_stack[child_ply].magic = INCREMENTAL_ACCUMULATOR_MAGIC;
#endif
        return true;
    }
#if MAKHOS_NNUE_FAST_AVX2
    const uint8_t parent_slot = context->nnue_slot[child_ply - 1];
    const int16_t *parent_sums_r = context->nnue_sums[parent_slot][0];
    const int16_t *parent_sums_b = context->nnue_sums[parent_slot][1];
    int16_t *child_sums_r = context->nnue_sums[child_ply][0];
    int16_t *child_sums_b = context->nnue_sums[child_ply][1];
    const int32_t *parent_psqt_r = context->nnue_psqt[parent_slot][0];
    const int32_t *parent_psqt_b = context->nnue_psqt[parent_slot][1];
    int32_t *child_psqt_r = context->nnue_psqt[child_ply][0];
    int32_t *child_psqt_b = context->nnue_psqt[child_ply][1];
    Position parent = context->line[child_ply - 1];
    if (MAKHOS_UNLIKELY(!pin_clock_zero && parent.reversible_plies >= 80)) {
        set_error("NNUE delta position cannot be encoded");
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
#if defined(MAKHOS_SPEEDPACK_V4_NNUE) && MAKHOS_SPEEDPACK_V4_NNUE
    U3DualDelta delta;
    u3_compute_dual_delta_v4(&context->line[child_ply - 1], &child, &delta, pin_clock_zero);
    if (delta.rc == 0U && delta.ac == 0U) {
        context->nnue_slot[child_ply] = parent_slot;
        context->nnue_valid[child_ply] = 1U;
        ++context->nnue_updates;
        return true;
    }
    update_accumulator_dual_fast_v4(native_nnue_model, parent_sums_r, child_sums_r, parent_sums_b,
                                    child_sums_b, delta.rem_r, delta.rem_b, delta.rc_base, delta.rc,
                                    delta.add_r, delta.add_b, delta.ac_base, delta.ac,
                                    parent_psqt_r, child_psqt_r, parent_psqt_b, child_psqt_b);
    uint32_t child_occ = delta.child_occ;
#else
    uint16_t rem_r[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t add_r[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t rem_b[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t add_b[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t rc = 0U;
    uint32_t ac = 0U;
    uint32_t child_occ = 0U;
    u3_compute_dual_delta(&context->line[child_ply - 1], &child, rem_r, rem_b, &rc, add_r, add_b,
                          &ac, &child_occ, pin_clock_zero);
    if (rc == 0U && ac == 0U) {
        context->nnue_slot[child_ply] = parent_slot;
        context->nnue_valid[child_ply] = 1U;
        ++context->nnue_updates;
        return true;
    }
#if defined(MAKHOS_HAS_NNUE_DUAL_UPDATE) && MAKHOS_HAS_NNUE_DUAL_UPDATE
    update_accumulator_dual_fast_avx2(&native_nnue_model->scalar, parent_sums_r, child_sums_r,
                                      parent_sums_b, child_sums_b, rem_r, rem_b, rc, add_r, add_b,
                                      ac, parent_psqt_r, child_psqt_r, parent_psqt_b, child_psqt_b);
#else
    update_accumulator_sums_fast_avx2(&native_nnue_model->scalar, parent_sums_r, child_sums_r,
                                      rem_r, rc, add_r, ac);
    update_accumulator_sums_fast_avx2(&native_nnue_model->scalar, parent_sums_b, child_sums_b,
                                      rem_b, rc, add_b, ac);
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        int32_t psqt0 = parent_psqt_r[b];
        int32_t psqt1 = parent_psqt_b[b];
        for (uint32_t i = 0U; i < rc; ++i) {
            if (rem_r[i] < PSQT_DIMS) psqt0 -= native_nnue_model->scalar.psqt_weights[rem_r[i]][b];
            if (rem_b[i] < PSQT_DIMS) psqt1 -= native_nnue_model->scalar.psqt_weights[rem_b[i]][b];
        }
        for (uint32_t i = 0U; i < ac; ++i) {
            if (add_r[i] < PSQT_DIMS) psqt0 += native_nnue_model->scalar.psqt_weights[add_r[i]][b];
            if (add_b[i] < PSQT_DIMS) psqt1 += native_nnue_model->scalar.psqt_weights[add_b[i]][b];
        }
        child_psqt_r[b] = psqt0;
        child_psqt_b[b] = psqt1;
    }
#endif
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
    uint8_t child_pc = (uint8_t)count_bits(child_occ);
    context->nnue_pc[child_ply][0] = child_pc;
    context->nnue_pc[child_ply][1] = child_pc;
    context->nnue_hk[child_ply] = (child.kings != 0U) ? 1U : 0U;
    context->nnue_slot[child_ply] = (uint8_t)child_ply;
    context->nnue_valid[child_ply] = 1U;
    ++context->nnue_updates;
    return true;
#else
    MakhosNnueAccumulator candidate = context->nnue_stack[child_ply - 1];
    Position parent = context->line[child_ply - 1];
    uint16_t removed[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t added[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t removed_count;
    uint32_t added_count;
    if (!native_nnue_perspective_delta(parent, child, RED, removed, &removed_count, added,
                                       &added_count, pin_clock_zero) ||
        !makhos_nnue_avx2_update(native_nnue_model, &candidate, RED, removed, removed_count, added,
                                 added_count) ||
        !native_nnue_perspective_delta(parent, child, BLACK, removed, &removed_count, added,
                                       &added_count, pin_clock_zero) ||
        !makhos_nnue_avx2_update(native_nnue_model, &candidate, BLACK, removed, removed_count,
                                 added, added_count)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    context->nnue_stack[child_ply] = candidate;
    context->nnue_valid[child_ply] = 1U;
    ++context->nnue_updates;
    return true;
#endif
}

static MAKHOS_NOINLINE bool native_nnue_ensure_accumulator_slow(NativeSearchContext *context,
                                                                int ply) {
    if (MAKHOS_UNLIKELY(ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY)) {
        set_error("NNUE accumulator ply is invalid");
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    int first = ply;
    while (first > 0 && !context->nnue_valid[first]) {
        --first;
    }
    if (MAKHOS_UNLIKELY(!context->nnue_valid[first])) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    for (int p = first + 1; p <= ply; ++p) {
        if (MAKHOS_UNLIKELY(!native_nnue_materialize_child(context, context->line[p], p))) {
            context->allocation_failed = true;
            context->stopped = true;
            return false;
        }
    }
    return true;
}

static inline bool native_nnue_ensure_accumulator(NativeSearchContext *context, int ply) {
    if (MAKHOS_LIKELY(ply >= 0 && ply <= MAKHOS_SEARCH_MAX_PLY && context->nnue_valid[ply])) {
        return true;
    }
    return native_nnue_ensure_accumulator_slow(context, ply);
}

static bool native_nnue_prepare_child(NativeSearchContext *context, Position child, int child_ply) {
    (void)child;
    if (child_ply < 1 || child_ply > MAKHOS_SEARCH_MAX_PLY) {
        set_error("NNUE child ply is invalid");
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    context->nnue_valid[child_ply] = 0U;
    return true;
}
