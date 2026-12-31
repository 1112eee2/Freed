static uint32_t search_elapsed_ms(const NativeSearchContext *context) {
    double elapsed = search_now_seconds() - context->start;
    if (elapsed <= 0) return 0;
    double milliseconds = elapsed * 1000.0;
    return milliseconds >= (double)UINT32_MAX ? UINT32_MAX : (uint32_t)(milliseconds + 0.5);
}

#if MAKHOS_NATIVE_LAZY_SMP
static bool allocate_native_search_entries(NativeSearchContext *context, size_t tt_count) {
#else
static bool allocate_native_search(NativeSearchContext *context, int hash_power) {
#endif
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    if (native_nnue_model == NULL || !MAKHOS_NNUE_HOST_READY()) return false;
#endif
    memset(context, 0, sizeof(*context));
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    native_nnue_initialize_stack(context);
#endif
#if MAKHOS_NATIVE_LAZY_SMP
#if MAKHOS_TT_CLUSTER16
    tt_count &= ~(size_t)3U;
    if (tt_count < 4U) tt_count = 4U;
#endif
    context->tt_count = tt_count;
    context->tt_power_of_two = (tt_count & (tt_count - 1)) == 0;
#else
    context->tt_count = (size_t)1 << hash_power;
#endif
#if MAKHOS_SHARED_TT
    NativeSharedTT *shared = makhos_aligned_calloc64(1, sizeof(*shared));
    if (shared == NULL) {
        memset(context, 0, sizeof(*context));
        return false;
    }
    shared->entries = alloc_tt_large_or_aligned64(context->tt_count, sizeof(*shared->entries),
                                                  &shared->large_pages);
    if (shared->entries == NULL) {
        makhos_aligned_free64(shared);
        memset(context, 0, sizeof(*context));
        return false;
    }
    shared->count = context->tt_count;
    atomic_init(&shared->references, 1);
    context->shared_tt = shared;
    context->owns_shared_tt = true;
    context->tt = shared->entries;
#else
    context->tt = alloc_tt_large_or_aligned64(context->tt_count, sizeof(*context->tt),
                                              &context->tt_is_large_pages);
    if (context->tt == NULL) {
        memset(context, 0, sizeof(*context));
        return false;
    }
#endif
    context->generation = 1;
    return true;
}

#if MAKHOS_NATIVE_LAZY_SMP
static bool allocate_native_search(NativeSearchContext *context, int hash_power) {
    return allocate_native_search_entries(context, (size_t)1 << hash_power);
}
#endif

#if MAKHOS_SHARED_TT
static bool allocate_native_search_shared(NativeSearchContext *context,
                                          NativeSearchContext *owner) {
    if (owner == NULL || owner->shared_tt == NULL) return false;
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    if (native_nnue_model == NULL || !MAKHOS_NNUE_HOST_READY()) return false;
#endif
    memset(context, 0, sizeof(*context));
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    native_nnue_initialize_stack(context);
#endif
    context->shared_tt = owner->shared_tt;
    context->tt = context->shared_tt->entries;
    context->tt_count = context->shared_tt->count;
#if MAKHOS_NATIVE_LAZY_SMP
    context->tt_power_of_two = owner->tt_power_of_two;
#endif
    context->owns_shared_tt = false;
    atomic_fetch_add_explicit(&context->shared_tt->references, 1, memory_order_relaxed);
    context->generation = 1;
    return true;
}
#endif

#if MAKHOS_TUNABLE
static MakhosOsOnce tunables_once = MAKHOS_OS_ONCE_INIT;
static int tune_unknown_names;

static int *tunable_slot(const char *name) {
    if (strcmp(name, "lmr_base") == 0) return &tune_lmr_base;
    if (strcmp(name, "lmr_div") == 0) return &tune_lmr_div;
    if (strcmp(name, "null_deep_reduction") == 0) return &tune_null_deep_reduction;
    if (strcmp(name, "null_deep_depth") == 0) return &tune_null_deep_depth;
    if (strcmp(name, "history_bonus") == 0) return &tune_history_bonus;
    if (strcmp(name, "rfp_margin") == 0) return &tune_rfp_margin;
    if (strcmp(name, "deep_nmp_div") == 0) return &tune_deep_nmp_div;
    if (strcmp(name, "singular_margin") == 0) return &tune_singular_margin;
    if (strcmp(name, "probcut_margin") == 0) return &tune_probcut_margin;
    if (strcmp(name, "razor_margin") == 0) return &tune_razor_margin;
    return NULL;
}

/* Read "<this library>.tune" once per process; a missing file keeps the defaults. */
static void load_tunables_body(void) {
    char path[4096];
    size_t length = makhos_os_module_path(&tunables_once, path, sizeof(path) - 6U);
    if (length == 0U || length + 6U > sizeof(path)) return;
    memcpy(path + length, ".tune", 6);
    FILE *file = fopen(path, "r");
    if (file == NULL) return;
    char name[64];
    int value;
    while (fscanf(file, "%63s %d", name, &value) == 2) {
        int *slot = tunable_slot(name);
        if (slot == NULL) {
            ++tune_unknown_names;
        } else {
            *slot = value;
        }
    }
    fclose(file);
    if (tune_null_deep_reduction < 1) tune_null_deep_reduction = 1;
    if (tune_null_deep_depth < 3) tune_null_deep_depth = 3;
    if (tune_history_bonus < 1) tune_history_bonus = 1;
    if (tune_lmr_div < 50) tune_lmr_div = 50;
    if (tune_rfp_margin < 20) tune_rfp_margin = 20;
    if (tune_deep_nmp_div < 40) tune_deep_nmp_div = 40;
    if (tune_singular_margin < 1) tune_singular_margin = 1;
    if (tune_probcut_margin < 40) tune_probcut_margin = 40;
    if (tune_razor_margin < 40) tune_razor_margin = 40;
#if MAKHOS_LMR_LOG
    if (tune_lmr_base != 75 || tune_lmr_div != 223) {
        for (int depth = 0; depth < 64; ++depth) {
            for (int move = 0; move < 32; ++move) {
                double reduction = depth < 1 || move < 1
                                       ? 0.0
                                       : tune_lmr_base / 100.0 + log((double)depth) *
                                                                     log((double)move) /
                                                                     (tune_lmr_div / 100.0);
                if (reduction < 0.0) reduction = 0.0;
                if (reduction > 63.0) reduction = 63.0;
                lmr_tuned_table[depth][move] = (uint8_t)floor(reduction);
            }
        }
        lmr_tuned = true;
    }
#endif
}

MAKHOS_OS_DEFINE_ONCE_FN(load_tunables_cb, load_tunables_body)

static void ensure_tunables(void) {
    makhos_os_call_once(&tunables_once, load_tunables_cb);
}
#endif

static void prepare_native_search(NativeSearchContext *context, int no_progress_plies,
                                  int repetition_limit, int time_ms,
                                  const MakhosHistoryEntry *history, uint32_t history_count) {
#if MAKHOS_TUNABLE
    ensure_tunables();
#endif
    context->nodes = 0;
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    context->nnue_refreshes = 0U;
    context->nnue_updates = 0U;
    context->nnue_evaluations = 0U;
#endif
#if MAKHOS_SEARCH_TELEMETRY
    memset(&context->telemetry, 0, sizeof(context->telemetry));
#endif
#if MAKHOS_IIR_CENSUS
    memset(&context->iir_census_telemetry, 0, sizeof(context->iir_census_telemetry));
#endif
#if MAKHOS_REPETITION_CENSUS
    memset(&context->repetition_census_telemetry, 0, sizeof(context->repetition_census_telemetry));
#endif
#if MAKHOS_RFP_CENSUS
    memset(&context->rfp_census_telemetry, 0, sizeof(context->rfp_census_telemetry));
#endif
    context->stopped = false;
    context->allocation_failed = false;
    context->has_deadline = false;
    v3b_ensure_king_tables();
    context->move_arena_top = 0U;
    context->filtered_history_ready = false;
    context->filtered_history_count = 0U;
    context->has_sub_root_history = false;
    makhos_ensure_qpc_freq();
    int64_t start_ticks = search_now_ticks();
    context->start = makhos_os_monotonic_freq() > 0
                         ? (double)start_ticks * makhos_os_monotonic_inv_freq()
                         : search_now_seconds();
    context->deadline_ticks = 0;
    context->no_progress_plies = (uint8_t)no_progress_plies;
    context->repetition_limit = (uint8_t)repetition_limit;
    ++context->generation;
    if (context->generation == 0) {
        context->generation = 1;
    }
    context->initial_history = history;
    context->initial_history_count = history_count;
    memset(context->pv_length, 0, sizeof(context->pv_length));
    if (time_ms > 0) {
        context->has_deadline = true;
        context->deadline = context->start + (double)time_ms / 1000.0;
        context->deadline_ticks = search_deadline_ticks_from_now(start_ticks, time_ms);
    }
    if (context->pending_soft_time_ms > 0 && time_ms > 0) {
        int capped =
            context->pending_soft_time_ms < time_ms ? context->pending_soft_time_ms : time_ms;
        context->soft_time_sec = (double)capped / 1000.0;
    } else {
        context->soft_time_sec = 0.0;
    }
    context->pending_soft_time_ms = 0;
    context->max_nodes = context->pending_max_nodes;
    context->pending_max_nodes = 0U;
    atomic_store_explicit(&context->external_stop, false, memory_order_relaxed);
}

static bool initialize_native_search(NativeSearchContext *context, int hash_power,
                                     int no_progress_plies, int repetition_limit, int time_ms,
                                     const MakhosHistoryEntry *history, uint32_t history_count) {
    if (!allocate_native_search(context, hash_power)) return false;
    prepare_native_search(context, no_progress_plies, repetition_limit, time_ms, history,
                          history_count);
    return true;
}

static void destroy_native_search(NativeSearchContext *context) {
#if MAKHOS_SHARED_TT
    NativeSharedTT *shared = context->shared_tt;
    if (shared != NULL &&
        atomic_fetch_sub_explicit(&shared->references, 1, memory_order_acq_rel) == 1) {
        free_tt_large_or_aligned64(shared->entries, shared->large_pages);
        makhos_aligned_free64(shared);
    }
#else
    free_tt_large_or_aligned64(context->tt, context->tt_is_large_pages);
    context->tt_is_large_pages = false;
#endif
    free(context->history_lookup);
#if MAKHOS_ITERATIVE_SESSION
    free(context->session_history);
    context->session_history = NULL;
    context->session_history_count = 0;
    context->session_history_capacity = 0;
    context->session_active = false;
#endif
    for (size_t ply = 0; ply < MAKHOS_SEARCH_MAX_PLY; ++ply) {
        free(context->workspace[ply]);
        context->workspace[ply] = NULL;
    }
    makhos_aligned_free64(context->move_arena);
    context->move_arena = NULL;
    context->move_arena_top = 0U;
    free(context->order_keys_overflow);
    context->order_keys_overflow = NULL;
    free(context->filtered_history);
    context->filtered_history = NULL;
    context->filtered_history_count = 0U;
    context->filtered_history_capacity = 0U;
    context->filtered_history_ready = false;
    context->has_sub_root_history = false;
    context->tt = NULL;
#if MAKHOS_SHARED_TT
    context->shared_tt = NULL;
#endif
    context->history_lookup = NULL;
    context->history_lookup_capacity = 0;
    context->history_lookup_ready = false;
    context->workspace_count = 0;
}

static int validate_native_search_inputs(uint32_t red, uint32_t black, uint32_t kings, int turn,
                                         int reversible_plies, int max_depth, int time_ms,
                                         int no_progress_plies, int repetition_limit,
                                         const MakhosHistoryEntry *history, uint32_t history_count,
                                         MakhosSearchResult *result, Position *root) {
    uint32_t all = red | black;
    if (result == NULL || root == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) || reversible_plies < 0 || reversible_plies > 255 ||
        max_depth < 1 || max_depth >= MAKHOS_SEARCH_MAX_PLY - 1 || time_ms < 0 ||
        time_ms > MAKHOS_MAX_SEARCH_TIME_MS || no_progress_plies < 1 || no_progress_plies > 255 ||
        (repetition_limit != 0 && (repetition_limit < 2 || repetition_limit > 20)) ||
        (history_count > 0 && history == NULL)) {
        return 1;
    }
    for (uint32_t index = 0; index < history_count; ++index) {
        uint32_t history_all = history[index].red | history[index].black;
        if ((history[index].red & history[index].black) != 0 ||
            (history[index].kings & ~history_all) != 0 ||
            (history[index].turn != RED && history[index].turn != BLACK) ||
            history[index].count == 0) {
            return 1;
        }
    }
    root->red = red;
    root->black = black;
    root->kings = kings;
    root->turn = (uint8_t)turn;
    root->reversible_plies = (uint8_t)reversible_plies;
    if (no_progress_plies == MAKHOS_NO_PROGRESS_OFF) {
        /* No clock: the root clock does not exist. */
        root->reversible_plies = 0;
    }
    if (root->reversible_plies >= no_progress_plies) return 4;
    memset(result, 0, sizeof(*result));
    return 0;
}

#if MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH
/* Stockfish's classic helper schedule: helper i skips the iterations where
 * (depth + phase) / size is odd, so helpers spread over the next depths
 * instead of repeating the leader's.  Worker zero searches every depth. */
static const uint8_t lazy_smp_skip_size[20] = {1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                               3, 3, 4, 4, 4, 4, 4, 4, 4, 4};
static const uint8_t lazy_smp_skip_phase[20] = {0, 1, 0, 1, 2, 3, 0, 1, 2, 3,
                                                4, 5, 0, 1, 2, 3, 4, 5, 6, 7};

static bool lazy_smp_helper_skips_depth(uint32_t worker_index, int depth) {
    if (worker_index == 0) return false;
    uint32_t slot = (worker_index - 1) % 20;
    return ((depth + lazy_smp_skip_phase[slot]) / lazy_smp_skip_size[slot]) % 2 != 0;
}
#endif

#if MAKHOS_NMP_TAINT_VERIFY
static int verify_root_tainted_draw(NativeSearchContext *context, Position root, uint64_t root_key,
                                    const Move *move, int depth, int score) {
    if (context->stopped) return score;
#if MAKHOS_NMP_TAINT_SMP_ONLY && MAKHOS_NATIVE_LAZY_SMP
    if (context->lazy_smp_control == NULL) return score;
#endif
    uint32_t root_pieces = (uint32_t)native_count_bits(occupied(root));
    if (depth < MAKHOS_NMP_TAINT_MIN_DEPTH || root_pieces < MAKHOS_NMP_TAINT_MIN_PIECES ||
        score < -MAKHOS_TAINT_DRAW_BAND || score > MAKHOS_TAINT_DRAW_BAND) {
        return score;
    }
    int vdepth = depth - MAKHOS_NMP_TAINT_REDUCE;
    if (vdepth < 14) vdepth = 14;
    if (vdepth > MAKHOS_NMP_TAINT_MAX_VDEPTH) vdepth = MAKHOS_NMP_TAINT_MAX_VDEPTH;
    if (vdepth > depth - 1) vdepth = depth - 1;

    uint64_t move_tag =
        root_key ^ ((uint64_t)encode_tt16_move(move) * UINT64_C(0x9E3779B97F4A7C15));
    uint64_t tag_hi = move_tag & UINT64_C(0xFFFFFFFFFFFF0000);
    size_t slot = (size_t)((move_tag ^ (move_tag >> 16) ^ (move_tag >> 32)) &
                           (MAKHOS_ROOT_VERIFY_SLOTS - 1U));
    NativeSharedTT *shared = context->shared_tt;
    if (shared != NULL) {
        uint64_t v = atomic_load_explicit(&shared->root_verify[slot].val, memory_order_acquire);
        uint64_t k = atomic_load_explicit(&shared->root_verify[slot].key, memory_order_relaxed);
        if ((k ^ v) == move_tag) {
            int cached_d = (int)(v & 0xFFFFU);
            int cached_sc = (int)((uint32_t)(v >> 16)) - 1000000;
            if (cached_sc <= -MAKHOS_TAINT_DRAW_BAND) {
                return (cached_sc < score) ? cached_sc : score;
            }
            if (cached_sc >= 0 && vdepth <= cached_d + MAKHOS_NMP_TAINT_COOLDOWN - 1) {
                return score;
            }
        }
    }
    if (context->nmp_tainted[1] == 0) {
        return score;
    }
    uint64_t claim_tok = tag_hi | (uint64_t)((uint16_t)vdepth);
    if (shared != NULL) {
        uint64_t prev =
            atomic_load_explicit(&shared->root_verify[slot].claim, memory_order_relaxed);
        if ((prev & UINT64_C(0xFFFFFFFFFFFF0000)) == tag_hi && (int)(prev & 0xFFFFU) >= vdepth) {
            return score;
        }
        if (!atomic_compare_exchange_strong_explicit(&shared->root_verify[slot].claim, &prev,
                                                     claim_tok, memory_order_acq_rel,
                                                     memory_order_relaxed)) {
            return score;
        }
    }
    int saved_min_ply = context->verify_nmp_min_ply;
    uint8_t saved_side = context->verify_nmp_side;
    bool saved_draw = context->verify_nmp_draw;
    context->verify_nmp_min_ply = MAKHOS_NMP_TAINT_LOCK_PLY;
    context->verify_nmp_side = root.turn;
    context->verify_nmp_draw = true;
    int vscore = -native_negamax(context, move->next, vdepth, 0, 1, 1, true);
    if (!context->stopped && vscore < 0) {
        vscore = -native_negamax(context, move->next, vdepth, 0, MAKHOS_SEARCH_INFINITY, 1, true);
    }
    context->verify_nmp_min_ply = saved_min_ply;
    context->verify_nmp_side = saved_side;
    context->verify_nmp_draw = saved_draw;
    if (context->stopped) {
        if (shared != NULL) {
            uint64_t cur = claim_tok;
            (void)atomic_compare_exchange_strong_explicit(&shared->root_verify[slot].claim, &cur,
                                                          UINT64_C(0), memory_order_release,
                                                          memory_order_relaxed);
        }
        return score;
    }
    if (shared != NULL) {
        int clamped_sc = vscore < -900000 ? -900000 : (vscore > 900000 ? 900000 : vscore);
        uint64_t val =
            ((uint64_t)(uint32_t)(clamped_sc + 1000000) << 16) | (uint64_t)((uint16_t)vdepth);
        atomic_store_explicit(&shared->root_verify[slot].key, move_tag ^ val, memory_order_relaxed);
        atomic_store_explicit(&shared->root_verify[slot].val, val, memory_order_release);
    }
    return (vscore < score) ? vscore : score;
}
#endif

static int execute_native_search_impl(NativeSearchContext *context, Position root, int start_depth,
                                      int max_depth, uint32_t lazy_worker_index,
                                      MakhosSearchResult *result) {
    context->line[0] = root;
    prepare_root_history_filter(context, &root);
#if MAKHOS_NMP_TAINT_VERIFY
    context->verify_nmp_min_ply = 0;
    context->verify_nmp_side = 0;
    context->verify_nmp_draw = false;
#endif
#if MAKHOS_NATIVE_LAZY_SMP && MAKHOS_LAZY_SMP_V3
    if (start_depth == 1) {
        context->smp_pre_zero_valid = false;
        context->smp_has_warmup_score = false;
    }
#endif
    if (!native_search_refresh_root(context, root)) return 2;
    MoveList *root_moves;
    if (!generate_search_moves(context, root, 0, &root_moves)) {
        return 2;
    }
    if (root_moves->count == 0) return 4;

    Move completed_move = root_moves->moves[0];
    context->line[1] = completed_move.next;
    if (!native_search_prepare_child(context, completed_move.next, 1)) return 2;
    int completed_score =
        -native_search_evaluate(context, completed_move.next, completed_move.next.turn, 1);
    NativePVMove completed_pv[MAKHOS_SEARCH_MAX_PLY];
    store_native_pv_move(&completed_pv[0], &completed_move);
    uint8_t completed_pv_length = 1;
    uint32_t completed_depth = 0;
    Move previous_best;
    memset(&previous_best, 0, sizeof(previous_best));
    bool has_previous_best = false;
    double best_frac_ema = 0.70;
    double instability = 0.0;
    int prev_completed_score = 0;
    bool has_prev_score = false;
    int prev2_completed_score = 0;
    bool has_prev2_score = false;
    uint64_t root_move_nodes[256];
    uint64_t iter_root_nodes[256];
    const bool track_root_nodes = root_moves->count <= 256U;
    bool has_root_move_nodes = false;
    memset(root_move_nodes, 0, sizeof(root_move_nodes));
    uint64_t root_key = SEARCH_KEY_FOR(search_clock_off(context), root);
    if (start_depth > 1 && context->has_cached_root_best && context->cached_root_key == root_key) {
        previous_best = context->cached_root_best;
        completed_move = previous_best;
        has_previous_best = true;
    }
#if MAKHOS_NATIVE_LAZY_SMP && MAKHOS_LAZY_SMP_V3
    if (start_depth > 1 && context->smp_has_warmup_score) {
        completed_score = context->smp_warmup_score;
    }
#endif

    for (int depth = start_depth; depth <= max_depth; ++depth) {
#if MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH
        if (lazy_smp_helper_skips_depth(lazy_worker_index, depth)) continue;
#endif
        if (track_root_nodes && has_root_move_nodes && has_previous_best && root_moves->count > 1) {
            uint32_t best_idx = 0;
            bool found_best = false;
            for (uint32_t i = 0; i < root_moves->count; ++i) {
                if (same_move(&root_moves->moves[i], &previous_best)) {
                    best_idx = i;
                    found_best = true;
                    break;
                }
            }
            if (found_best && best_idx != 0) {
                Move tmp_m = root_moves->moves[0];
                root_moves->moves[0] = root_moves->moves[best_idx];
                root_moves->moves[best_idx] = tmp_m;
                uint64_t tmp_n = root_move_nodes[0];
                root_move_nodes[0] = root_move_nodes[best_idx];
                root_move_nodes[best_idx] = tmp_n;
            }
            uint32_t sort_start = found_best ? 1U : 0U;
            for (uint32_t i = sort_start + 1U; i < root_moves->count; ++i) {
                Move cur_m = root_moves->moves[i];
                uint64_t cur_n = root_move_nodes[i];
                uint32_t j = i;
                while (j > sort_start && root_move_nodes[j - 1] < cur_n) {
                    root_moves->moves[j] = root_moves->moves[j - 1];
                    root_move_nodes[j] = root_move_nodes[j - 1];
                    --j;
                }
                root_moves->moves[j] = cur_m;
                root_move_nodes[j] = cur_n;
            }
        } else {
            order_search_moves(context, root, root_moves->moves, root_moves->count,
                               has_previous_best ? &previous_best : NULL, 0);
        }
#if MAKHOS_NATIVE_LAZY_SMP && MAKHOS_LAZY_SMP_V3
        /* Lazy SMP v3 (0% 1T drift: worker 0 untouched):
         * Keep helpers aligned with Worker-0 through shallow pre-plateau depths
         * (no depth-1 rotation that pollutes TT with bad trap moves!). On deep
         * 0-cp draw plateaus (depth >= 18), lightly rotate odd helpers among
         * top-3 moves so helpers verify competing 0-cp moves independently. */
        if (lazy_worker_index != 0 && root_moves->count > 2 && depth >= 18 &&
            (lazy_worker_index & 1U) != 0U && has_previous_best && completed_score == 0) {
            uint32_t band = root_moves->count < 4U ? root_moves->count : 4U;
            uint32_t pick = 1U + ((lazy_worker_index / 2U + (uint32_t)depth) % (band - 1U));
            Move tmp_m = root_moves->moves[0];
            root_moves->moves[0] = root_moves->moves[pick];
            root_moves->moves[pick] = tmp_m;
            if (track_root_nodes) {
                uint64_t tmp_n = root_move_nodes[0];
                root_move_nodes[0] = root_move_nodes[pick];
                root_move_nodes[pick] = tmp_n;
            }
        }
#elif MAKHOS_NATIVE_LAZY_SMP && MAKHOS_NATIVE_LAZY_SMP_ROOT_ROTATION
        /* Worker zero retains the ordinary root order.  Helpers use a small,
         * deterministic rotation only at the root to diversify TT discovery
         * without sharing mutable history, PV, or move lists. */
        if (lazy_worker_index != 0 && root_moves->count > 1) {
            uint32_t rotation = lazy_worker_index % root_moves->count;
            while (rotation-- > 0) {
                Move first = root_moves->moves[0];
                memmove(&root_moves->moves[0], &root_moves->moves[1],
                        (size_t)(root_moves->count - 1) * sizeof(root_moves->moves[0]));
                root_moves->moves[root_moves->count - 1] = first;
            }
        }
#elif !MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH
        (void)lazy_worker_index;
#endif

        double iter_start_sec =
            (lazy_worker_index == 0 && context->soft_time_sec > 0.0) ? search_now_seconds() : 0.0;
#if MAKHOS_V4_ASP_WINDOW > 0
        bool have_asp_center = (completed_depth > 0U);
#if MAKHOS_NATIVE_LAZY_SMP && MAKHOS_LAZY_SMP_V3
        if (start_depth > 1 && context->smp_has_warmup_score) have_asp_center = true;
#endif
        int asp =
            (depth >= 5 && have_asp_center && completed_score > -300000 && completed_score < 300000)
                ? (int)(MAKHOS_V4_ASP_WINDOW)
                : 0;
        int window_low = asp ? completed_score - asp : -MAKHOS_SEARCH_INFINITY;
        int window_high = asp ? completed_score + asp : MAKHOS_SEARCH_INFINITY;
    v4_asp_retry:;
        int alpha = window_low;
#else
        int alpha = -MAKHOS_SEARCH_INFINITY;
#endif
        int iteration_score = -MAKHOS_SEARCH_INFINITY;
        Move iteration_move = root_moves->moves[0];
        NativePVMove iteration_pv[MAKHOS_SEARCH_MAX_PLY];
        uint8_t iteration_pv_length = 0;
        uint64_t pass_start_nodes = context->nodes;
        uint64_t iter_best_nodes = 0;
        for (uint32_t index = 0; index < root_moves->count; ++index) {
            Move *move = &root_moves->moves[index];
            context->line[1] = move->next;
            if (!native_search_prepare_child(context, move->next, 1)) return 2;
            uint64_t move_start_nodes = context->nodes;
            int score;
            if (index == 0) {
#if MAKHOS_V4_ASP_WINDOW > 0
                score =
                    -native_negamax(context, move->next, depth - 1, -window_high, -alpha, 1, true);
#else
                score = -native_negamax(context, move->next, depth - 1, -MAKHOS_SEARCH_INFINITY,
                                        -alpha, 1, true);
#endif
            } else {
                score =
                    -native_negamax(context, move->next, depth - 1, -alpha - 1, -alpha, 1, true);
                if (!context->stopped && score > alpha) {
                    SEARCH_TELEMETRY_INC(context, pvs_researches);
#if MAKHOS_V4_ASP_WINDOW > 0
                    score = -native_negamax(context, move->next, depth - 1, -window_high, -alpha, 1,
                                            true);
#else
                    score = -native_negamax(context, move->next, depth - 1, -MAKHOS_SEARCH_INFINITY,
                                            -alpha, 1, true);
#endif
                }
            }
            if (context->stopped) break;
#if MAKHOS_NMP_TAINT_VERIFY
            if (index == 0 || score > alpha) {
                score = verify_root_tainted_draw(context, root, root_key, move, depth, score);
                if (context->stopped) break;
            }
#endif
            if (track_root_nodes) {
                iter_root_nodes[index] = context->nodes - move_start_nodes;
            }
            if (score > iteration_score) {
                iteration_score = score;
                iteration_move = *move;
                iter_best_nodes = context->nodes - move_start_nodes;
                store_native_pv_move(&iteration_pv[0], move);
                uint8_t child_length = context->pv_length[1];
                if (child_length > MAKHOS_SEARCH_MAX_PLY - 1) {
                    child_length = MAKHOS_SEARCH_MAX_PLY - 1;
                }
                if (child_length > 0) {
                    memcpy(&iteration_pv[1], &context->pv[1][0],
                           (size_t)child_length * sizeof(NativePVMove));
                }
                iteration_pv_length = (uint8_t)(child_length + 1);
            }
            if (score > alpha) alpha = score;
#if MAKHOS_V4_ASP_WINDOW > 0
            if (score >= window_high) break;
#endif
        }
        if (context->stopped) break;
#if MAKHOS_V4_ASP_WINDOW > 0
        if (asp && (iteration_score >= window_high || iteration_score <= window_low)) {
            asp *= 4;
            if (iteration_score >= window_high) {
                /* Keep fail-high move/PV as stop fallback, but keep exact completed_score
                 * for 12T frontier voting and last_root_score! */
                completed_move = iteration_move;
                completed_pv_length = iteration_pv_length;
                memcpy(completed_pv, iteration_pv,
                       (size_t)iteration_pv_length * sizeof(NativePVMove));
                window_high = asp < 2000 ? iteration_score + asp : MAKHOS_SEARCH_INFINITY;
                for (uint32_t ridx = 1; ridx < root_moves->count; ++ridx) {
                    if (same_move(&root_moves->moves[ridx], &iteration_move)) {
                        Move first = root_moves->moves[ridx];
                        for (uint32_t j = ridx; j > 0; --j) {
                            root_moves->moves[j] = root_moves->moves[j - 1];
                        }
                        root_moves->moves[0] = first;
                        break;
                    }
                }
            } else {
                window_low = asp < 2000 ? iteration_score - asp : -MAKHOS_SEARCH_INFINITY;
            }
            goto v4_asp_retry;
        }
#endif
        if (track_root_nodes) {
            memcpy(root_move_nodes, iter_root_nodes, (size_t)root_moves->count * sizeof(uint64_t));
            has_root_move_nodes = true;
        }

        completed_move = iteration_move;
        completed_score = iteration_score;
        completed_pv_length = iteration_pv_length;
        memcpy(completed_pv, iteration_pv, (size_t)iteration_pv_length * sizeof(NativePVMove));
        completed_depth = (uint32_t)depth;
#if MAKHOS_NATIVE_LAZY_SMP && MAKHOS_LAZY_SMP_V3
        if ((context->lazy_smp_control != NULL || context->smp_warmup_active) && depth >= 8 &&
            depth <= 16 && completed_score != 0 && completed_score > -300000 &&
            completed_score < 300000) {
            pack_move(&context->smp_pre_zero_move, &completed_move);
            context->smp_pre_zero_valid = true;
        }
#endif
        bool best_changed = has_previous_best && !same_move(&iteration_move, &previous_best);
        previous_best = iteration_move;
        has_previous_best = true;
        context->cached_root_key = root_key;
        context->cached_root_best = iteration_move;
        context->has_cached_root_best = true;
        if (lazy_worker_index == 0 && context->info_callback != NULL) {
            context->info_callback((int)completed_depth, completed_score, context->nodes,
                                   search_elapsed_ms(context), completed_pv, completed_pv_length,
                                   context->info_user_data);
        }
        if (atomic_load_explicit(&context->external_stop, memory_order_relaxed)) {
            context->stopped = true;
            break;
        }
        if (lazy_worker_index == 0 && context->soft_time_sec > 0.0) {
            double elapsed = search_now_seconds() - context->start;
            double max_sec = context->has_deadline ? (context->deadline - context->start)
                                                   : context->soft_time_sec;
            int abs_score = completed_score >= 0 ? completed_score : -completed_score;
            /* 1. Proven TB win/loss or forced mate: bank remaining clock quickly */
            if (depth >= 8 && abs_score >= 400000 && elapsed >= context->soft_time_sec * 0.08) {
                break;
            }
            /* 2. Root best-move instability & falling-eval extension */
            if (depth >= 6) {
                if (best_changed) {
                    instability = instability * 0.70 + 0.30;
                    if (instability > 0.90) instability = 0.90;
                } else {
                    instability *= 0.72;
                }
            }
            double falling = 1.0;
            if (depth >= 6 && abs_score < 300000) {
                int drop = 0;
                if (has_prev_score && prev_completed_score > -300000 &&
                    prev_completed_score < 300000) {
                    int d1 = prev_completed_score - completed_score;
                    if (d1 > drop) drop = d1;
                }
                if (has_prev2_score && prev2_completed_score > -300000 &&
                    prev2_completed_score < 300000) {
                    int d2 = prev2_completed_score - completed_score;
                    if (d2 > drop) drop = d2;
                }
                if (context->has_last_root_score && context->last_root_turn == root.turn &&
                    context->last_root_score > -300000 && context->last_root_score < 300000) {
                    int dt = context->last_root_score - completed_score;
                    if (dt > drop) drop = dt;
                }
                if (drop > 12) {
                    falling = 1.0 + (double)(drop - 12) / 75.0;
                    if (falling > 1.85) falling = 1.85;
                }
            }
            /* 3. nodeTM: scale soft deadline by dominant root-move node share */
            uint64_t iter_nodes = context->nodes - pass_start_nodes;
            if (depth >= 8 && iter_nodes > 0) {
                double cur_frac = (double)iter_best_nodes / (double)iter_nodes;
                best_frac_ema = 0.50 * best_frac_ema + 0.50 * cur_frac;
            }
            double nodetm = depth >= 10 ? (1.42 - 0.85 * best_frac_ema) : 1.0;
            if (nodetm < 0.55) nodetm = 0.55;
            if (nodetm > 1.35) nodetm = 1.35;
            double scale = nodetm * falling * (1.0 + instability);
            if (scale < 0.45) scale = 0.45;
            if (scale > 2.35) scale = 2.35;
            double eff_soft = context->soft_time_sec * scale;
            if (eff_soft > max_sec) eff_soft = max_sec;
            if (has_prev_score) {
                prev2_completed_score = prev_completed_score;
                has_prev2_score = true;
            }
            prev_completed_score = completed_score;
            has_prev_score = true;
            if (depth >= 12 && best_frac_ema > 0.90 && instability < 0.05 && falling <= 1.0 &&
                elapsed >= eff_soft * 0.78) {
                break;
            }
            if (depth >= 8 && iter_start_sec > 0.0) {
                double iter_elapsed = (context->start + elapsed) - iter_start_sec;
                if (iter_elapsed > 0.0 && elapsed + iter_elapsed * 0.55 >= max_sec) {
                    break;
                }
            }
            if (depth >= 6 && elapsed >= eff_soft) {
                break;
            }
        }
    }

    if (context->allocation_failed) {
        return 2;
    }
    if (lazy_worker_index == 0 && completed_depth >= 6 && completed_score > -300000 &&
        completed_score < 300000) {
        context->last_root_score = completed_score;
        context->last_root_turn = root.turn;
        context->has_last_root_score = true;
    }

    result->score = completed_score;
    result->depth = completed_depth;
    result->nodes = context->nodes;
    result->elapsed_ms = search_elapsed_ms(context);
    result->pv_len = completed_pv_length;
    pack_move(&result->best_move, &completed_move);
    for (uint8_t index = 0; index < completed_pv_length; ++index) {
        pack_native_pv_move(&result->pv[index], &completed_pv[index]);
    }
    return 0;
}

static int execute_native_search(NativeSearchContext *context, Position root, int start_depth,
                                 int max_depth, uint32_t lazy_worker_index,
                                 MakhosSearchResult *result) {
    return execute_native_search_impl(context, root, start_depth, max_depth, lazy_worker_index,
                                      result);
}

#if MAKHOS_NATIVE_LAZY_SMP
struct NativeLazySmpJob {
#if MAKHOS_PERSISTENT_SMP_POOL
    NativeLazySmpHandle *owner;
#endif
    NativeSearchContext *context;
    Position root;
    int max_depth;
    uint32_t worker_index;
    MakhosOsEvent *start_event;
    MakhosSearchResult result;
    int status;
};

#if MAKHOS_PERSISTENT_SMP_POOL
static MAKHOS_OS_THREAD_RET run_persistent_lazy_smp_helper(void *argument) {
    NativeLazySmpJob *job = argument;
    NativeLazySmpHandle *lazy = job->owner;
    uint64_t seen_epoch = 0U;
    for (;;) {
        makhos_os_mutex_lock(&lazy->pool_lock);
        while (lazy->pool_epoch == seen_epoch && !lazy->pool_shutdown) {
            makhos_os_cond_wait(&lazy->pool_wake_cv, &lazy->pool_lock);
        }
        if (lazy->pool_shutdown) {
            makhos_os_mutex_unlock(&lazy->pool_lock);
            MAKHOS_OS_THREAD_RETURN_ZERO;
        }
        seen_epoch = lazy->pool_epoch;
        Position root = lazy->pool_root;
#if MAKHOS_LAZY_SMP_V3
        int helper_start_depth = lazy->pool_start_depth > 0 ? lazy->pool_start_depth : 1;
#endif
        int max_depth = lazy->pool_max_depth;
        int no_progress_plies = lazy->pool_no_progress_plies;
        int repetition_limit = lazy->pool_repetition_limit;
        const MakhosHistoryEntry *history = lazy->pool_history;
        uint32_t history_count = lazy->pool_history_count;
        double common_start = lazy->pool_common_start;
        uint8_t common_gen = lazy->pool_generation;
        makhos_os_mutex_unlock(&lazy->pool_lock);

        NativeSearchContext *context = job->context;
        prepare_native_search(context, no_progress_plies, repetition_limit, 0, history,
                              history_count);
        context->start = common_start;
        context->has_deadline = lazy->control.has_deadline;
        context->deadline = lazy->control.deadline;
        context->deadline_ticks = lazy->control.deadline_ticks;
        context->lazy_smp_control = &lazy->control;
        context->lazy_worker_index = job->worker_index;
        context->soft_time_sec = 0.0;
#if MAKHOS_LOCKLESS_TT
        context->generation = common_gen;
#else
        (void)common_gen;
#endif
        memset(&job->result, 0, sizeof(job->result));
        if (atomic_load_explicit(&lazy->control.stop, memory_order_relaxed)) {
            job->status = 0;
        } else {
#if MAKHOS_LAZY_SMP_V3
            job->status = execute_native_search(context, root, helper_start_depth, max_depth,
                                                job->worker_index, &job->result);
#else
            job->status =
                execute_native_search(context, root, 1, max_depth, job->worker_index, &job->result);
#endif
            if (job->status == 2) {
                atomic_store_explicit(&lazy->control.stop, true, memory_order_release);
            }
        }

        makhos_os_mutex_lock(&lazy->pool_lock);
        if (--lazy->pool_active_helpers == 0U) {
            makhos_os_cond_signal(&lazy->pool_done_cv);
        }
        makhos_os_mutex_unlock(&lazy->pool_lock);
    }
}
#else
static MAKHOS_OS_THREAD_RET run_native_lazy_smp_worker(void *argument) {
    NativeLazySmpJob *job = argument;
    for (;;) {
        int start_wait = makhos_os_event_wait_ms(job->start_event, 25U);
        if (start_wait == 1) break;
        if (start_wait == 0) {
            if (atomic_load_explicit(&job->context->lazy_smp_control->stop, memory_order_acquire)) {
                job->status = 0;
                MAKHOS_OS_THREAD_RETURN_ZERO;
            }
            continue;
        }
        job->status = 2;
        atomic_store_explicit(&job->context->lazy_smp_control->stop, true, memory_order_release);
        MAKHOS_OS_THREAD_RETURN_ZERO;
    }
    if (atomic_load_explicit(&job->context->lazy_smp_control->stop, memory_order_acquire)) {
        job->status = 0;
        MAKHOS_OS_THREAD_RETURN_ZERO;
    }
    job->status = execute_native_search(job->context, job->root, 1, job->max_depth,
                                        job->worker_index, &job->result);
    /* Only worker zero's result is returned, so its end ends the search. */
    if (job->status == 2 || job->worker_index == 0) {
        atomic_store_explicit(&job->context->lazy_smp_control->stop, true, memory_order_release);
    }
    MAKHOS_OS_THREAD_RETURN_ZERO;
}
#endif
#endif

#if MAKHOS_ITERATIVE_SESSION
/* A session advances the ordinary iterative root loop one completed depth at a
 * time without rebuilding earlier layers.  It is candidate-only: the public
 * one-shot search path above remains the production reference. */
static bool copy_session_history(NativeSearchContext *context, const MakhosHistoryEntry *history,
                                 uint32_t history_count) {
    if ((size_t)history_count > SIZE_MAX / sizeof(*context->session_history)) {
        return false;
    }
    if ((size_t)history_count > context->session_history_capacity) {
        MakhosHistoryEntry *resized =
            realloc(context->session_history, (size_t)history_count * sizeof(*resized));
        if (resized == NULL) return false;
        context->session_history = resized;
        context->session_history_capacity = history_count;
    }
    if (history_count > 0) {
        memcpy(context->session_history, history, (size_t)history_count * sizeof(*history));
    }
    context->session_history_count = history_count;
    return true;
}

static void write_native_session_result(const NativeSearchContext *context,
                                        MakhosSearchResult *result) {
    result->score = context->session_completed_score;
    result->depth = context->session_completed_depth;
    result->nodes = context->nodes;
    result->elapsed_ms = search_elapsed_ms(context);
    result->pv_len = context->session_completed_pv_length;
    pack_move(&result->best_move, &context->session_completed_move);
    for (uint8_t index = 0; index < context->session_completed_pv_length; ++index) {
        pack_native_pv_move(&result->pv[index], &context->session_completed_pv[index]);
    }
}

static int advance_native_search_session(NativeSearchContext *context, int max_depth,
                                         MakhosSearchResult *result) {
    if (result == NULL || !context->session_active || max_depth < 1 ||
        max_depth >= MAKHOS_SEARCH_MAX_PLY - 1) {
        return 1;
    }
    memset(result, 0, sizeof(*result));
    MoveList *root_moves = context->workspace[0];
    if (root_moves == NULL || root_moves->count == 0) return 4;
    context->line[0] = context->session_root;
    if (!native_search_refresh_root(context, context->session_root)) return 2;

    for (int depth = (int)context->session_completed_depth + 1; depth <= max_depth; ++depth) {
        order_search_moves(
            context, context->session_root, root_moves->moves, root_moves->count,
            context->session_has_previous_best ? &context->session_previous_best : NULL, 0);
        int alpha = -MAKHOS_SEARCH_INFINITY;
        int iteration_score = -MAKHOS_SEARCH_INFINITY;
        Move iteration_move = root_moves->moves[0];
        NativePVMove iteration_pv[MAKHOS_SEARCH_MAX_PLY];
        uint8_t iteration_pv_length = 0;
        for (uint32_t index = 0; index < root_moves->count; ++index) {
            Move *move = &root_moves->moves[index];
            context->line[1] = move->next;
            if (!native_search_prepare_child(context, move->next, 1)) return 2;
            int score;
            if (index == 0) {
                score = -native_negamax(context, move->next, depth - 1, -MAKHOS_SEARCH_INFINITY,
                                        -alpha, 1, true);
            } else {
                score =
                    -native_negamax(context, move->next, depth - 1, -alpha - 1, -alpha, 1, true);
                if (!context->stopped && score > alpha) {
                    SEARCH_TELEMETRY_INC(context, pvs_researches);
                    score = -native_negamax(context, move->next, depth - 1, -MAKHOS_SEARCH_INFINITY,
                                            -alpha, 1, true);
                }
            }
            if (context->stopped) break;
#if MAKHOS_NMP_TAINT_VERIFY
            if (index == 0 || score > alpha) {
                score = verify_root_tainted_draw(context, context->session_root,
                                                 context->session_root_key, move, depth, score);
                if (context->stopped) break;
            }
#endif
            if (score > iteration_score) {
                iteration_score = score;
                iteration_move = *move;
                store_native_pv_move(&iteration_pv[0], move);
                uint8_t child_length = context->pv_length[1];
                if (child_length > MAKHOS_SEARCH_MAX_PLY - 1) {
                    child_length = MAKHOS_SEARCH_MAX_PLY - 1;
                }
                if (child_length > 0) {
                    memcpy(&iteration_pv[1], &context->pv[1][0],
                           (size_t)child_length * sizeof(NativePVMove));
                }
                iteration_pv_length = (uint8_t)(child_length + 1);
            }
            if (score > alpha) alpha = score;
        }
        if (context->stopped) break;
        context->session_completed_move = iteration_move;
        context->session_completed_score = iteration_score;
        context->session_completed_pv_length = iteration_pv_length;
        memcpy(context->session_completed_pv, iteration_pv,
               (size_t)iteration_pv_length * sizeof(NativePVMove));
        context->session_completed_depth = (uint32_t)depth;
        context->session_previous_best = iteration_move;
        context->session_has_previous_best = true;
        context->cached_root_key = context->session_root_key;
        context->cached_root_best = iteration_move;
        context->has_cached_root_best = true;
    }

    if (context->allocation_failed) return 2;
    write_native_session_result(context, result);
    return 0;
}

static int begin_native_search_session(NativeSearchContext *context, Position root, int max_depth,
                                       int time_ms, int no_progress_plies, int repetition_limit,
                                       const MakhosHistoryEntry *history, uint32_t history_count,
                                       MakhosSearchResult *result) {
    if (!copy_session_history(context, history, history_count)) return 2;
    prepare_native_search(context, no_progress_plies, repetition_limit, time_ms,
                          history_count > 0 ? context->session_history : NULL, history_count);
    context->session_active = false;
    context->session_root = root;
    context->session_root_key = SEARCH_KEY_FOR(search_clock_off(context), root);
    context->line[0] = root;
    prepare_root_history_filter(context, &root);
#if MAKHOS_NMP_TAINT_VERIFY
    context->verify_nmp_min_ply = 0;
    context->verify_nmp_side = 0;
    context->verify_nmp_draw = false;
#endif
    if (!native_search_refresh_root(context, root)) return 2;
    MoveList *root_moves;
    if (!generate_search_moves(context, root, 0, &root_moves)) return 2;
    if (root_moves->count == 0) return 4;
    context->session_completed_move = root_moves->moves[0];
    context->line[1] = context->session_completed_move.next;
    if (!native_search_prepare_child(context, context->session_completed_move.next, 1)) return 2;
    context->session_completed_score =
        -native_search_evaluate(context, context->session_completed_move.next,
                                context->session_completed_move.next.turn, 1);
    store_native_pv_move(&context->session_completed_pv[0], &context->session_completed_move);
    context->session_completed_pv_length = 1;
    context->session_completed_depth = 0;
    memset(&context->session_previous_best, 0, sizeof(context->session_previous_best));
    context->session_has_previous_best = false;
    context->session_active = true;
    return advance_native_search_session(context, max_depth, result);
}

/* Attach after an ordinary completed iterative search on the same persistent
 * context.  That preserves its warmed TT/killer/history state and uses the
 * cached completed root move only as the next iteration's ordering hint. */
static int attach_native_search_session(NativeSearchContext *context, Position root,
                                        int completed_depth, int max_depth, int time_ms,
                                        int no_progress_plies, int repetition_limit,
                                        const MakhosHistoryEntry *history, uint32_t history_count,
                                        MakhosSearchResult *result) {
    if (completed_depth < 1 || completed_depth >= max_depth) return 1;
    uint64_t root_key = SEARCH_KEY_FOR(no_progress_plies == MAKHOS_NO_PROGRESS_OFF, root);
    bool has_cached_best = context->has_cached_root_best && context->cached_root_key == root_key;
    Move cached_best;
    if (has_cached_best) cached_best = context->cached_root_best;
    if (!copy_session_history(context, history, history_count)) return 2;
    prepare_native_search(context, no_progress_plies, repetition_limit, time_ms,
                          history_count > 0 ? context->session_history : NULL, history_count);
    context->session_active = false;
    context->session_root = root;
    context->session_root_key = root_key;
    context->line[0] = root;
    prepare_root_history_filter(context, &root);
#if MAKHOS_NMP_TAINT_VERIFY
    context->verify_nmp_min_ply = 0;
    context->verify_nmp_side = 0;
    context->verify_nmp_draw = false;
#endif
    if (!native_search_refresh_root(context, root)) return 2;
    MoveList *root_moves;
    if (!generate_search_moves(context, root, 0, &root_moves)) return 2;
    if (root_moves->count == 0) return 4;
    context->session_completed_move = has_cached_best ? cached_best : root_moves->moves[0];
    context->line[1] = context->session_completed_move.next;
    if (!native_search_prepare_child(context, context->session_completed_move.next, 1)) return 2;
    context->session_completed_score =
        -native_search_evaluate(context, context->session_completed_move.next,
                                context->session_completed_move.next.turn, 1);
    store_native_pv_move(&context->session_completed_pv[0], &context->session_completed_move);
    context->session_completed_pv_length = 1;
    context->session_completed_depth = (uint32_t)completed_depth;
    context->session_previous_best = context->session_completed_move;
    context->session_has_previous_best = has_cached_best;
    context->session_active = true;
    return advance_native_search_session(context, max_depth, result);
}

static void end_native_search_session(NativeSearchContext *context) {
    context->session_active = false;
    context->session_history_count = 0;
    context->initial_history = NULL;
    context->initial_history_count = 0;
    context->history_lookup_ready = false;
    context->filtered_history_ready = false;
    context->filtered_history_count = 0U;
    context->has_sub_root_history = false;
}
#endif

static int execute_native_window_search(NativeSearchContext *context, Position root, int depth,
                                        int alpha, int beta, MakhosSearchResult *result) {
    context->line[0] = root;
    prepare_root_history_filter(context, &root);
#if MAKHOS_NMP_TAINT_VERIFY
    context->verify_nmp_min_ply = 0;
    context->verify_nmp_side = 0;
    context->verify_nmp_draw = false;
#endif
    if (!native_search_refresh_root(context, root)) return 2;
    int score = native_negamax(context, root, depth, alpha, beta, 0, true);
    if (context->allocation_failed) return 2;
    if (context->stopped) return 5;

    uint8_t pv_length = context->pv_length[0];
    if (pv_length == 0) {
        MoveList *root_moves;
        if (!generate_search_moves(context, root, 0, &root_moves)) return 2;
        if (root_moves->count == 0) return 4;
        pack_move(&result->best_move, &root_moves->moves[0]);
        result->pv_len = 1;
        result->pv[0] = result->best_move;
    } else {
        result->pv_len = pv_length;
        pack_native_pv_move(&result->best_move, &context->pv[0][0]);
        for (uint8_t index = 0; index < pv_length; ++index) {
            pack_native_pv_move(&result->pv[index], &context->pv[0][index]);
        }
    }
    result->score = score;
    result->depth = (uint32_t)depth;
    result->nodes = context->nodes;
    result->elapsed_ms = search_elapsed_ms(context);
    return 0;
}
