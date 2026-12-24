static int move_order_weight(NativeSearchContext *context, Position position, const Move *move,
                             const Move *tt_move, int ply) {
    if (tt_move != NULL && same_move(move, tt_move)) return 10000000;
    if (move->capture_count > 0) {
        int king_captures = 0;
        for (uint8_t index = 0; index < move->capture_count; ++index) {
            if ((position.kings & bit_at(move->captured[index])) != 0) {
                ++king_captures;
            }
        }
        return 1000000 + move->capture_count * 10000 + king_captures * 100;
    }
    if (move->promotes) return 500000;
    if (ply < MAKHOS_SEARCH_MAX_PLY) {
        for (uint8_t index = 0; index < context->killer_count[ply]; ++index) {
            if (same_packed_killer(move, &context->killers[ply][index])) {
                return index == 0 ? 100000 : 50000;
            }
        }
    }
    int32_t score = context->history[position.turn][move->path[0]][move->path[move->path_len - 1]];
    return score;
}

static void order_search_moves(NativeSearchContext *context, Position position, Move *moves,
                               uint32_t move_count, const Move *tt_move, int ply) {
    SEARCH_TELEMETRY_INC(context, ordering_calls);
    SEARCH_TELEMETRY_ADD(context, moves_ordered, move_count);
    for (uint32_t index = 0; index < move_count; ++index) {
        context->order_scores[index] =
            move_order_weight(context, position, &moves[index], tt_move, ply);
    }
    for (uint32_t index = 1; index < move_count; ++index) {
        Move candidate = moves[index];
        int32_t candidate_weight = context->order_scores[index];
        uint32_t cursor = index;
        while (cursor > 0 && context->order_scores[cursor - 1] < candidate_weight) {
            moves[cursor] = moves[cursor - 1];
            context->order_scores[cursor] = context->order_scores[cursor - 1];
            --cursor;
        }
        moves[cursor] = candidate;
        context->order_scores[cursor] = candidate_weight;
    }
}

static void record_search_cutoff(NativeSearchContext *context, Position position, const Move *move,
                                 int depth, int ply) {
    if (move->capture_count > 0 || ply >= MAKHOS_SEARCH_MAX_PLY) return;
    if (context->killer_count[ply] == 0 || !same_packed_killer(move, &context->killers[ply][0])) {
        if (context->killer_count[ply] > 0) {
            context->killers[ply][1] = context->killers[ply][0];
        }
        pack_move(&context->killers[ply][0], move);
        if (context->killer_count[ply] < 2) ++context->killer_count[ply];
    }
    int32_t *history =
        &context->history[position.turn][move->path[0]][move->path[move->path_len - 1]];
#if MAKHOS_HISTORY_GRAVITY
    int bonus = depth * depth * HISTORY_BONUS_SCALE;
    if (bonus > MAKHOS_HISTORY_GRAVITY_MAX) {
        bonus = MAKHOS_HISTORY_GRAVITY_MAX;
    }
    *history += bonus - (*history * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
#else
    int bonus = depth * depth;
    *history = *history > 1000000 - bonus ? 1000000 : *history + bonus;
#endif
}

#if MAKHOS_HISTORY_MALUS
/*
 * After a quiet cutoff, lower the history of the quiet moves searched before
 * it by the same bounded gravity step, so history tracks how often a move
 * cuts off when tried rather than how often it ever did.
 */
static void apply_history_malus(NativeSearchContext *context, Position position, const Move *moves,
                                uint32_t tried, int depth) {
    int bonus = depth * depth * HISTORY_BONUS_SCALE;
    if (bonus > MAKHOS_HISTORY_GRAVITY_MAX) {
        bonus = MAKHOS_HISTORY_GRAVITY_MAX;
    }
    for (uint32_t index = 0; index < tried; ++index) {
        const Move *move = &moves[index];
        if (move->capture_count > 0 || move->promotes) continue;
        int32_t *history =
            &context->history[position.turn][move->path[0]][move->path[move->path_len - 1]];
        *history += -bonus - (*history * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
    }
}
#endif

static inline uint64_t v3b_pack_order_key(int32_t weight, uint32_t orig_idx) {
    /* Catch #3a: bias weight into unsigned range before left shift (zero UB). */
    return (((uint64_t)(uint32_t)(weight + 0x40000000)) << 12) | (uint64_t)(4095U - orig_idx);
}

static inline uint32_t v3b_unpack_order_idx(uint64_t key) {
    return 4095U - (uint32_t)(key & UINT64_C(4095));
}

static inline int32_t move_order_weight_no_tt_ptr(const NativeSearchContext *context,
                                                  const Position *position, const Move *move,
                                                  int ply) {
    if (move->capture_count > 0) {
        int king_captures = 0;
        for (uint8_t index = 0; index < move->capture_count; ++index) {
            if ((position->kings & bit_at(move->captured[index])) != 0U) {
                ++king_captures;
            }
        }
#if MAKHOS_CAP_PROMO_ORDER
        return 1000000 + move->capture_count * 10000 + (move->promotes ? 5000 : 0) +
               king_captures * 100;
#else
        return 1000000 + move->capture_count * 10000 + king_captures * 100;
#endif
    }
    if (move->promotes) return 500000;
    if (ply < MAKHOS_SEARCH_MAX_PLY) {
        for (uint8_t index = 0; index < context->killer_count[ply]; ++index) {
            if (same_packed_killer(move, &context->killers[ply][index])) {
                return index == 0 ? 100000 : 50000;
            }
        }
    }
    return context->history[position->turn][move->path[0]][move->path[move->path_len - 1]];
}

static inline uint64_t *v3b_order_keys_buf(NativeSearchContext *context, uint32_t move_count,
                                           uint64_t local_keys[64]) {
    if (MAKHOS_LIKELY(move_count <= 64U)) return local_keys;
    if (context->order_keys_overflow == NULL) {
        context->order_keys_overflow = malloc(MAX_MOVES * sizeof(uint64_t));
        if (context->order_keys_overflow == NULL) {
            context->allocation_failed = true;
            context->stopped = true;
            return NULL;
        }
    }
    return context->order_keys_overflow;
}

static inline uint32_t v3b_pick_best_move_idx(uint64_t *keys, uint32_t index, uint32_t move_count) {
    uint32_t best = index;
    uint64_t best_key = keys[index];
    for (uint32_t j = index + 1U; j < move_count; ++j) {
        uint64_t k = keys[j];
        if (k > best_key) {
            best_key = k;
            best = j;
        }
    }
    if (best != index) {
        keys[best] = keys[index];
        keys[index] = best_key;
    }
    return v3b_unpack_order_idx(best_key);
}

static inline void record_search_cutoff_ptr(NativeSearchContext *context, const Position *position,
                                            const Move *move, int depth, int ply) {
    if (move->capture_count > 0 || ply >= MAKHOS_SEARCH_MAX_PLY) return;
    if (context->killer_count[ply] == 0 || !same_packed_killer(move, &context->killers[ply][0])) {
        if (context->killer_count[ply] > 0) {
            context->killers[ply][1] = context->killers[ply][0];
        }
        pack_move(&context->killers[ply][0], move);
        if (context->killer_count[ply] < 2) ++context->killer_count[ply];
    }
    int32_t *history =
        &context->history[position->turn][move->path[0]][move->path[move->path_len - 1]];
#if MAKHOS_HISTORY_GRAVITY
    int bonus = depth * depth * HISTORY_BONUS_SCALE;
    if (bonus > MAKHOS_HISTORY_GRAVITY_MAX) {
        bonus = MAKHOS_HISTORY_GRAVITY_MAX;
    }
    *history += bonus - (*history * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
#else
    int bonus = depth * depth;
    *history = *history > 1000000 - bonus ? 1000000 : *history + bonus;
#endif
}

#if MAKHOS_HISTORY_MALUS
static inline void apply_history_malus_keys_ptr(NativeSearchContext *context,
                                                const Position *position, const Move *moves,
                                                const uint64_t *keys, uint32_t tried, int depth) {
    int bonus = depth * depth * HISTORY_BONUS_SCALE;
    if (bonus > MAKHOS_HISTORY_GRAVITY_MAX) {
        bonus = MAKHOS_HISTORY_GRAVITY_MAX;
    }
    for (uint32_t index = 0U; index < tried; ++index) {
        const Move *move = &moves[v3b_unpack_order_idx(keys[index])];
        if (move->capture_count > 0 || move->promotes) continue;
        int32_t *history =
            &context->history[position->turn][move->path[0]][move->path[move->path_len - 1]];
        *history += -bonus - (*history * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
    }
}
#endif

/* Clockless tablebase scores count plies from the root (see
 * MAKHOS_SEARCH_TB_CLOCKLESS); false whenever those tables are not attached,
 * so every other search stores scores exactly as before. */
static inline bool search_tb_ply_scores(const NativeSearchContext *context) {
#if MAKHOS_SEARCH_TB_WDL || MAKHOS_SEARCH_TB_CLOCKLESS
    return context->tb_probe != NULL;
#else
    (void)context;
    return false;
#endif
}

static inline bool score_in_tb_band(int score) {
    return score <= MAKHOS_SEARCH_TB_BAND &&
           score >= MAKHOS_SEARCH_TB_BAND - MAKHOS_SEARCH_TB_PLY_WINDOW;
}

static int score_from_tt_band(int score, int ply, bool tb_plies) {
    if (score >= MAKHOS_SEARCH_MATE - 1000) return score - ply;
    if (score <= -MAKHOS_SEARCH_MATE + 1000) return score + ply;
    if (tb_plies) {
        if (score_in_tb_band(score)) return score - ply;
        if (score_in_tb_band(-score)) return score + ply;
    }
    return score;
}

static int score_to_tt_band(int score, int ply, bool tb_plies) {
    if (score >= MAKHOS_SEARCH_MATE - 1000) return score + ply;
    if (score <= -MAKHOS_SEARCH_MATE + 1000) return score - ply;
    if (tb_plies) {
        if (score_in_tb_band(score)) return score + ply;
        if (score_in_tb_band(-score)) return score - ply;
    }
    return score;
}

#define score_from_tt(score, ply) score_from_tt_band((score), (ply), search_tb_ply_scores(context))
#define score_to_tt(score, ply) score_to_tt_band((score), (ply), search_tb_ply_scores(context))

#if MAKHOS_TT_CLUSTER16
static inline int16_t pack_tt16_score(int score) {
    if (score >= MAKHOS_SEARCH_MATE - 1000) {
        int v = 31000 + (score - (MAKHOS_SEARCH_MATE - 1000));
        return (int16_t)(v > 32000 ? 32000 : v);
    }
    if (score <= -MAKHOS_SEARCH_MATE + 1000) {
        int v = -31000 + (score + (MAKHOS_SEARCH_MATE - 1000));
        return (int16_t)(v < -32000 ? -32000 : v);
    }
    if (score >= MAKHOS_SEARCH_TB_BAND - MAKHOS_SEARCH_TB_PLY_WINDOW) {
        int v = 28000 + (score - (MAKHOS_SEARCH_TB_BAND - MAKHOS_SEARCH_TB_PLY_WINDOW));
        return (int16_t)(v > 30500 ? 30500 : v);
    }
    if (score <= -MAKHOS_SEARCH_TB_BAND + MAKHOS_SEARCH_TB_PLY_WINDOW) {
        int v = -28000 + (score + (MAKHOS_SEARCH_TB_BAND - MAKHOS_SEARCH_TB_PLY_WINDOW));
        return (int16_t)(v < -30500 ? -30500 : v);
    }
    if (score > 27999) score = 27999;
    if (score < -27999) score = -27999;
    return (int16_t)score;
}

static inline int unpack_tt16_score(int16_t packed) {
    int p = (int)packed;
    if (p >= 31000) return (MAKHOS_SEARCH_MATE - 1000) + (p - 31000);
    if (p <= -31000) return -(MAKHOS_SEARCH_MATE - 1000) + (p + 31000);
    if (p >= 28000) return (MAKHOS_SEARCH_TB_BAND - MAKHOS_SEARCH_TB_PLY_WINDOW) + (p - 28000);
    if (p <= -28000) return -(MAKHOS_SEARCH_TB_BAND - MAKHOS_SEARCH_TB_PLY_WINDOW) + (p + 28000);
    return p;
}
#endif

#if MAKHOS_LOCKLESS_TT && MAKHOS_TT_CLUSTER16
static int store_native_tt_entry(NativeSearchContext *context, size_t tt_base, uint64_t key,
                                 int score, int depth, uint8_t flag, const Move *best_move, int ply,
                                 int16_t static_eval
#if MAKHOS_NMP_TAINT_VERIFY
                                 ,
                                 bool tainted
#endif
) {
#if MAKHOS_NMP_TAINT_VERIFY
    uint8_t cur_gen = context->generation & 31U;
#else
    uint8_t cur_gen = context->generation & 63U;
#endif
    int clamped_depth = depth < -128 ? -128 : (depth > 127 ? 127 : depth);
    int16_t out_score = pack_tt16_score(score_to_tt(score, ply));
    int16_t out_eval = static_eval;
#if MAKHOS_NMP_TAINT_VERIFY
    uint8_t out_flag_gen = (uint8_t)((cur_gen << 3) | (tainted ? 4U : 0U) | (flag & 3U));
#else
    uint8_t out_flag_gen = (uint8_t)((cur_gen << 2) | (flag & 3U));
#endif
    /* Never clobber a prior move with an LMR-noisy fail-low UPPER move. */
    uint16_t sig = (flag == SEARCH_TT_UPPER) ? 0U : encode_tt16_move(best_move);
    size_t replace_way = 0;
    int worst_val = 1000000;
    bool collision = false;
    for (size_t way = 0; way < 4; ++way) {
        NativeTTEntry slot;
        load_native_tt_entry(context, tt_base + way, &slot);
        uint8_t sflag = slot.flag_gen & 3U;
        if (sflag == SEARCH_TT_EMPTY) {
            replace_way = way;
            collision = false;
            break;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        uint8_t sgen = slot.flag_gen >> 3;
        bool slot_tainted = (slot.flag_gen & 4U) != 0U;
#else
        uint8_t sgen = slot.flag_gen >> 2;
#endif
        if (slot.key == key) {
#if MAKHOS_NMP_TAINT_VERIFY
            bool cure_tainted = context->verify_nmp_draw && !tainted && slot_tainted &&
                                (score < -MAKHOS_TAINT_DRAW_BAND || score > MAKHOS_TAINT_DRAW_BAND);
            if (!cure_tainted && flag != SEARCH_TT_EXACT && sgen == cur_gen &&
                depth < (int)slot.depth - 2) {
                return 0;
            }
#else
            if (flag != SEARCH_TT_EXACT && sgen == cur_gen && depth < (int)slot.depth - 2) {
                return 0;
            }
#endif
            if (sig == 0U) sig = slot.move_sig;
            if (out_eval == MAKHOS_TT_EVAL_NONE) out_eval = slot.static_eval;
#if !MAKHOS_SEARCH_TELEMETRY
            /* Skip byte-identical overwrites to avoid MESI RFO cache-line ping-pong on 12T. */
            if (slot.score == out_score && slot.static_eval == out_eval && slot.move_sig == sig &&
                slot.depth == (int8_t)clamped_depth && slot.flag_gen == out_flag_gen) {
                return 0;
            }
#endif
            replace_way = way;
            collision = false;
            break;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        int age = (int)((cur_gen - sgen) & 31U);
#else
        int age = (int)((cur_gen - sgen) & 63U);
#endif
        int val = (int)slot.depth + (sflag == SEARCH_TT_EXACT ? 2 : 0) - 8 * age;
        if (val < worst_val) {
            worst_val = val;
            replace_way = way;
            collision = true;
        }
    }
    NativeTTEntry out;
    out.key = key;
    out.score = out_score;
    out.static_eval = out_eval;
    out.move_sig = sig;
    out.depth = (int8_t)clamped_depth;
    out.flag_gen = out_flag_gen;
    publish_native_tt_entry(context, tt_base + replace_way, &out);
    return collision ? 2 : 1;
}
#elif MAKHOS_LOCKLESS_TT
/* Same replacement rule as the private TT, applied to a fresh snapshot, so one
 * thread replays the private-TT search node for node. */
static int store_native_tt_entry(NativeSearchContext *context, size_t index, uint64_t key,
                                 int score, int depth, uint8_t flag, const Move *best_move,
                                 int ply) {
    NativeTTEntry entry;
    load_native_tt_entry(context, index, &entry);
    bool replace =
        entry.key != key || entry.generation != context->generation || depth >= entry.depth;
    if (!replace) return 0;
    bool collision = entry.flag != SEARCH_TT_EMPTY && entry.key != key;
    entry.key = key;
    entry.score = score_to_tt(score, ply);
    entry.depth = (int16_t)depth;
    entry.flag = flag;
    entry.generation = context->generation;
    if (best_move != NULL) {
        compact_tt_move(&entry.best_move, best_move);
    } else {
        memset(&entry.best_move, 0, sizeof(entry.best_move));
    }
    publish_native_tt_entry(context, index, &entry);
    return collision ? 2 : 1;
}
#elif MAKHOS_SHARED_TT
static int store_native_tt_entry(NativeSearchContext *context, size_t index, uint64_t key,
                                 int score, int depth, uint8_t flag, const Move *best_move,
                                 int ply) {
    lock_native_tt(context, index);
    NativeTTEntry *entry = &context->tt[index];
    bool replace = entry->key != key || depth >= entry->depth;
    if (!replace) {
        unlock_native_tt(context, index);
        return 0;
    }
    bool collision = entry->flag != SEARCH_TT_EMPTY && entry->key != key;
    entry->key = key;
    entry->score = score_to_tt(score, ply);
    entry->depth = (int16_t)depth;
    entry->flag = flag;
    entry->generation = context->generation;
    if (best_move != NULL) {
        compact_tt_move(&entry->best_move, best_move);
    } else {
        memset(&entry->best_move, 0, sizeof(entry->best_move));
    }
    unlock_native_tt(context, index);
    return collision ? 2 : 1;
}
#endif

static int native_quiescence(NativeSearchContext *context, Position position, int alpha, int beta,
                             int ply);
static int native_quiescence_ptr(NativeSearchContext *context, const Position *position, int alpha,
                                 int beta, int ply);

#if MAKHOS_SEARCH_TB_DRAW
/*
 * An exact history-free tablebase DRAW stays a draw under threefold
 * repetition, which can only add draws.  WIN and LOSS are only bounds once
 * repetition applies, so they keep the ordinary search.  The root is never
 * probed because it must still return a move.
 */
static MAKHOS_NOINLINE bool search_tablebase_draw_slow(NativeSearchContext *context,
                                                       const Position *position, int ply,
                                                       int *score) {
    *score = 0;
    const bool clock_off = search_clock_off(context);
    MakhosEndgamePosition query = {position->red, position->black, position->kings, position->turn,
                                   clock_off ? 0U : position->reversible_plies};
    MakhosTBProbe probe = {sizeof(probe), MAKHOS_ENDGAME_API_V1, 0, 0, 0, 0};
    ++context->tb_probes;
    int32_t status = context->tb_probe(context->tb_set, &query, &probe);
    if (status == MK_EG_MISS) return false;
    if (status != MK_EG_OK) {
        ++context->tb_errors;
        return false;
    }
    if (probe.outcome != 0) {
#if MAKHOS_SEARCH_TB_WDL
        if (!clock_off && position->reversible_plies != 0) return false;
#if MAKHOS_SEARCH_TB_CLOCKLESS
        if (context->tb_no_progress_plies == MAKHOS_NO_PROGRESS_OFF) {
            if (probe.distance < 0 || probe.distance > 1000) {
                ++context->tb_errors;
                return false;
            }
            ++context->tb_decisive_cutoffs;
            *score = probe.outcome * (MAKHOS_SEARCH_TB_BAND - ply - (int)probe.distance);
            return true;
        }
#endif
        ++context->tb_decisive_cutoffs;
        *score = probe.outcome * (MAKHOS_SEARCH_TB_BAND - 100 * (int)probe.material_count - ply);
        return true;
#else
        return false;
#endif
    }
    ++context->tb_draw_cutoffs;
    return true;
}

static inline bool search_tablebase_draw_fast(NativeSearchContext *context,
                                              const Position *position, int ply, int *score) {
    if (MAKHOS_LIKELY(context->tb_probe == NULL || ply == 0 ||
                      (uint32_t)native_count_bits(position->red | position->black) >
                          context->tb_max_pieces ||
                      (!search_clock_off(context) &&
                       context->no_progress_plies != context->tb_no_progress_plies))) {
        return false;
    }
    return search_tablebase_draw_slow(context, position, ply, score);
}

static bool search_tablebase_draw(NativeSearchContext *context, Position position, int ply,
                                  int *score) {
    *score = 0;
    /* Clock off: the tables are read as if the clock were 0 whatever the line
     * clock is, and a WIN/LOSS is exact at every line clock. */
    const bool clock_off = search_clock_off(context);
    if (context->tb_probe == NULL || ply == 0 ||
        (!clock_off && context->no_progress_plies != context->tb_no_progress_plies) ||
        (uint32_t)native_count_bits(occupied(position)) > context->tb_max_pieces) {
        return false;
    }
    MakhosEndgamePosition query = {position.red, position.black, position.kings, position.turn,
                                   clock_off ? 0U : position.reversible_plies};
    MakhosTBProbe probe = {sizeof(probe), MAKHOS_ENDGAME_API_V1, 0, 0, 0, 0};
    ++context->tb_probes;
    int32_t status = context->tb_probe(context->tb_set, &query, &probe);
    if (status == MK_EG_MISS) return false;
    if (status != MK_EG_OK) {
        ++context->tb_errors;
        return false;
    }
    if (probe.outcome != 0) {
#if MAKHOS_SEARCH_TB_WDL
        if (!clock_off && position.reversible_plies != 0) return false;
#if MAKHOS_SEARCH_TB_CLOCKLESS
        if (context->tb_no_progress_plies == MAKHOS_NO_PROGRESS_OFF) {
            if (probe.distance < 0 || probe.distance > 1000) {
                ++context->tb_errors;
                return false;
            }
            ++context->tb_decisive_cutoffs;
            *score = probe.outcome * (MAKHOS_SEARCH_TB_BAND - ply - (int)probe.distance);
            return true;
        }
#endif
        ++context->tb_decisive_cutoffs;
        *score = probe.outcome * (MAKHOS_SEARCH_TB_BAND - 100 * (int)probe.material_count - ply);
        return true;
#else
        return false;
#endif
    }
    ++context->tb_draw_cutoffs;
    return true;
}
#endif

#if MAKHOS_REVERSE_FUTILITY || MAKHOS_RFP_CENSUS || MAKHOS_RAZORING
enum {
    RFP_ELIGIBLE = 0,
    RFP_REJECT_MATE_WINDOW = 1,
    RFP_REJECT_CAPTURE = 2,
    RFP_REJECT_PIECES = 3,
    RFP_REJECT_REPETITION = 4,
    RFP_REJECT_NO_PROGRESS = 5,
    RFP_REJECT_THREAT_CAPTURE = 6,
    RFP_REJECT_THREAT_PROMOTION = 7
};

/* A man of the side not to move that could promote with a quiet step. */
static inline bool opponent_can_promote_quietly(Position position) {
    uint8_t opponent = other(position.turn);
    uint32_t men = pieces_for(position, opponent) & ~position.kings;
    uint32_t promo_men = opponent == RED ? (men & 0x0F000000U) : (men & 0x000000F0U);
    if (MAKHOS_LIKELY(promo_men == 0U)) {
        return false;
    }
    uint32_t occupancy = occupied(position);
    int to_row = opponent == RED ? 7 : 0;
    while (promo_men != 0U) {
        int square = pop_lsb(&promo_men);
        int row;
        int col;
        index_to_coord(square, &row, &col);
        (void)row;
        for (int dc = -1; dc <= 1; dc += 2) {
            int landing = coord_to_index(to_row, col + dc);
            if (landing >= 0 && (occupancy & bit_at(landing)) == 0) {
                return true;
            }
        }
    }
    return false;
}

/*
 * Guards for a shallow null-window node whose static evaluation may stand in
 * for its search: no mate-range bound, a quiet position for both sides with
 * no promotion threat, a middlegame piece count, no earlier occurrence of the
 * position, and a no-progress clock well short of the draw limit.
 */
static int reverse_futility_guard(const NativeSearchContext *context, Position position,
                                  const MoveList *moves, int beta, int repetition_count) {
    if (beta <= -MAKHOS_SEARCH_MATE + MAKHOS_SEARCH_MAX_PLY ||
        beta >= MAKHOS_SEARCH_MATE - MAKHOS_SEARCH_MAX_PLY) {
        return RFP_REJECT_MATE_WINDOW;
    }
    if (moves->moves[0].capture_count != 0) return RFP_REJECT_CAPTURE;
    if (native_count_bits(occupied(position)) < MAKHOS_RFP_MIN_PIECES) {
        return RFP_REJECT_PIECES;
    }
    if (repetition_count > 1) return RFP_REJECT_REPETITION;
    if ((int)position.reversible_plies + MAKHOS_RFP_NO_PROGRESS_MARGIN >=
        (int)context->no_progress_plies) {
        return RFP_REJECT_NO_PROGRESS;
    }
    Position opponent_to_move = position;
    opponent_to_move.turn = other(position.turn);
    if (native_has_capture(opponent_to_move)) return RFP_REJECT_THREAT_CAPTURE;
    if (opponent_can_promote_quietly(position)) {
        return RFP_REJECT_THREAT_PROMOTION;
    }
    return RFP_ELIGIBLE;
}
#endif

#if MAKHOS_RFP_CENSUS
/* Returns the census slot (depth) of a guarded node, or 0. */
static int record_rfp_census_node(NativeSearchContext *context, Position position,
                                  const MoveList *moves, int depth, int alpha, int beta, int ply,
                                  int repetition_count, int *delta) {
    if (ply <= 0 || beta - alpha != 1 || depth > MAKHOS_RFP_CENSUS_DEPTHS) {
        return 0;
    }
    MakhosRfpCensusTelemetry *telemetry = &context->rfp_census_telemetry;
    int reason = reverse_futility_guard(context, position, moves, beta, repetition_count);
    ++telemetry->rejected[depth - 1][reason];
    if (reason != RFP_ELIGIBLE) return 0;
    *delta = native_search_evaluate(context, position, position.turn, ply) - beta;
    return depth;
}

static void record_rfp_census_outcome(NativeSearchContext *context, int slot, int delta,
                                      bool fail_high) {
    if (slot <= 0 || context->stopped) return;
    MakhosRfpCensusTelemetry *telemetry = &context->rfp_census_telemetry;
    if (delta < 0) {
        ++telemetry->below_beta[slot - 1][fail_high ? 1 : 0];
        return;
    }
    int bin = delta / MAKHOS_RFP_CENSUS_BIN_WIDTH;
    if (bin >= MAKHOS_RFP_CENSUS_BINS) bin = MAKHOS_RFP_CENSUS_BINS - 1;
    if (fail_high) {
        ++telemetry->fail_high[slot - 1][bin];
    } else {
        ++telemetry->fail_low[slot - 1][bin];
    }
}
#endif

#if !MAKHOS_SEARCH_TELEMETRY && !MAKHOS_IIR_CENSUS && !MAKHOS_RFP_CENSUS
static inline void v3b_prefetch_child_tt(const NativeSearchContext *context, const Position *child,
                                         int child_depth, uint64_t *out_key, size_t *out_tt_index,
                                         bool *out_has_key) {
    if (child_depth > 0) {
        uint64_t k = SEARCH_KEY_FOR(search_clock_off(context), *child);
        size_t idx = native_tt_index(context, k);
        __builtin_prefetch(&context->tt[idx], 0, 3);
        *out_key = k;
        *out_tt_index = idx;
        *out_has_key = true;
        return;
    }
    *out_key = 0U;
    *out_tt_index = 0U;
    *out_has_key = false;
}

static int native_negamax_ptr(NativeSearchContext *context, const Position *position, int depth,
                              int alpha, int beta, int ply, bool allow_null, uint64_t pre_key,
                              size_t pre_tt_index, bool has_pre_key) {
    const bool is_pv = (beta - alpha > 1);
    if (MAKHOS_UNLIKELY(ply >= MAKHOS_SEARCH_MAX_PLY - 1 ||
                        search_clock_horizon_ptr(context, position))) {
#if MAKHOS_NMP_TAINT_VERIFY
        context->nmp_tainted[ply] = 0;
#endif
        return native_search_evaluate_leaf_ptr(context, position, position->turn, ply);
    }
    context->repetition_dependent[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    context->nmp_tainted[ply] = 0;
#endif
    if (depth <= 0) {
        return native_quiescence_ptr(context, position, alpha, beta, ply);
    }
    uint64_t key;
    size_t tt_index;
    if (MAKHOS_LIKELY(has_pre_key)) {
        key = pre_key;
        tt_index = pre_tt_index;
    } else {
        key = SEARCH_KEY_FOR(search_clock_off(context), *position);
        tt_index = native_tt_index(context, key);
        __builtin_prefetch(&context->tt[tt_index], 0, 3);
    }
    context->pv_length[ply] = 0;
    ++context->nodes;
    if (MAKHOS_UNLIKELY(search_time_expired(context))) return 0;
    int repetition_count = context->repetition_limit > 0
                               ? search_repetition_count_ptr(context, position, ply
#if MAKHOS_REPETITION_CENSUS
                                                             ,
                                                             false
#endif
                                                             )
                               : 1;
    if (MAKHOS_UNLIKELY(context->repetition_limit > 0 &&
                        repetition_count >= context->repetition_limit)) {
        context->repetition_dependent[ply] = 1;
        context->pv_length[ply] = 0;
        return 0;
    }
    if (MAKHOS_UNLIKELY(search_rules_draw_ptr(context, position))) {
        context->pv_length[ply] = 0;
        return 0;
    }
#if MAKHOS_SEARCH_TB_DRAW
    {
        int tb_score;
        if (MAKHOS_UNLIKELY(search_tablebase_draw_fast(context, position, ply, &tb_score))) {
            context->pv_length[ply] = 0;
            return tb_score;
        }
    }
#endif

#if MAKHOS_TT_CLUSTER16
    NativeTTEntry entry_snapshot;
    bool tt_found = false;
    uint16_t tt_move_sig = 0U;
    for (size_t way = 0; way < 4; ++way) {
        NativeTTEntry slot;
        load_native_tt_entry(context, tt_index + way, &slot);
        if ((slot.flag_gen & 3U) != SEARCH_TT_EMPTY && slot.key == key) {
            entry_snapshot = slot;
            tt_found = true;
            break;
        }
    }
#if MAKHOS_SINGULAR
    int singular_tt_score = 0;
    int singular_tt_depth = -1;
    uint8_t singular_tt_flag = SEARCH_TT_EMPTY;
#endif
    int16_t node_static_eval = MAKHOS_TT_EVAL_NONE;
#if (MAKHOS_NULL_EVAL_GUARD || MAKHOS_REVERSE_FUTILITY || MAKHOS_RAZORING || MAKHOS_PROBCUT) &&    \
    MAKHOS_TT_CLUSTER16
    int tt_hit_score = 0;
    uint8_t tt_hit_flag = SEARCH_TT_EMPTY;
#endif
    if (tt_found) {
        uint8_t entry_flag = entry_snapshot.flag_gen & 3U;
#if MAKHOS_NMP_TAINT_VERIFY
        bool entry_tainted = (entry_snapshot.flag_gen & 4U) != 0U;
#endif
        int entry_depth = (int)entry_snapshot.depth;
        int tt_score = score_from_tt(unpack_tt16_score(entry_snapshot.score), ply);
        node_static_eval = entry_snapshot.static_eval;
#if (MAKHOS_NULL_EVAL_GUARD || MAKHOS_REVERSE_FUTILITY || MAKHOS_RAZORING || MAKHOS_PROBCUT) &&    \
    MAKHOS_TT_CLUSTER16
        tt_hit_score = tt_score;
        tt_hit_flag = entry_flag;
#endif
#if MAKHOS_SINGULAR
        singular_tt_score = tt_score;
        singular_tt_depth = entry_depth;
        singular_tt_flag = entry_flag;
#endif
        tt_move_sig = entry_snapshot.move_sig;
        if (entry_depth >= depth && repetition_count <= 1 &&
            position->reversible_plies + depth < context->no_progress_plies) {
            bool tt_cutoff = entry_flag == SEARCH_TT_EXACT ||
                             (entry_flag == SEARCH_TT_LOWER && tt_score >= beta) ||
                             (entry_flag == SEARCH_TT_UPPER && tt_score <= alpha);
#if MAKHOS_NMP_TAINT_VERIFY
            bool draw_tainted = entry_tainted && tt_score >= -MAKHOS_TAINT_DRAW_BAND &&
                                tt_score <= MAKHOS_TAINT_DRAW_BAND;
            if (tt_cutoff && draw_tainted && context->verify_nmp_draw) {
                tt_cutoff = false;
            }
#endif
            if (tt_cutoff) {
                if (MAKHOS_UNLIKELY(!fast_has_quiet_move_bitboard_ptr(position) &&
                                    !fast_has_capture_bitboard_ptr(position))) {
                    context->pv_length[ply] = 0;
                    return -MAKHOS_SEARCH_MATE + ply;
                }
#if MAKHOS_NMP_TAINT_VERIFY
                context->nmp_tainted[ply] = draw_tainted ? 1 : 0;
#endif
                context->pv_length[ply] = 0;
                return tt_score;
            }
        }
    }
#else
#if MAKHOS_SHARED_TT
    NativeTTEntry entry_snapshot;
    load_native_tt_entry(context, tt_index, &entry_snapshot);
    NativeTTEntry *entry = &entry_snapshot;
#else
    NativeTTEntry *entry = &context->tt[tt_index];
#endif
    Move *tt_move = NULL;
    Move tt_move_storage;
    NativeCompactMove tt_compact_snapshot;
    bool has_tt_compact_snapshot = false;
#if MAKHOS_SINGULAR
    int singular_tt_score = 0;
    int singular_tt_depth = -1;
    uint8_t singular_tt_flag = SEARCH_TT_EMPTY;
#endif
    if (entry->key == key && entry->flag != SEARCH_TT_EMPTY) {
#if MAKHOS_SINGULAR
        singular_tt_score = score_from_tt(entry->score, ply);
        singular_tt_depth = entry->depth;
        singular_tt_flag = entry->flag;
#endif
        tt_compact_snapshot = entry->best_move;
        has_tt_compact_snapshot = true;
        expand_compact_tt_move(&tt_move_storage, &tt_compact_snapshot);
        tt_move = &tt_move_storage;
        if (tt_move != NULL) {
            store_native_pv_move(&context->pv[ply][0], tt_move);
            context->pv_length[ply] = 1;
        }
        if (entry->depth >= depth && repetition_count <= 1 &&
            position->reversible_plies + depth < context->no_progress_plies) {
            int tt_score = score_from_tt(entry->score, ply);
            bool tt_cutoff = entry->flag == SEARCH_TT_EXACT ||
                             (entry->flag == SEARCH_TT_LOWER && tt_score >= beta) ||
                             (entry->flag == SEARCH_TT_UPPER && tt_score <= alpha);
            if (tt_cutoff) {
                if (MAKHOS_UNLIKELY(!fast_has_quiet_move_bitboard_ptr(position) &&
                                    !fast_has_capture_bitboard_ptr(position))) {
                    context->pv_length[ply] = 0;
                    return -MAKHOS_SEARCH_MATE + ply;
                }
                return tt_score;
            }
        }
    }
#endif

    /* T1.6: Defer full move generation until AFTER Null Move Pruning! */
    const bool has_cap = fast_has_capture_bitboard_ptr(position);
    if (MAKHOS_UNLIKELY(!has_cap && !fast_has_quiet_move_bitboard_ptr(position))) {
        context->pv_length[ply] = 0;
        return -MAKHOS_SEARCH_MATE + ply;
    }

#if MAKHOS_IIR && MAKHOS_TT_CLUSTER16
    if (ply > 0 && depth >= MAKHOS_IIR_MIN_DEPTH && tt_move_sig == 0U && !has_cap) {
        --depth;
    }
#endif

#if MAKHOS_REVERSE_FUTILITY
    if (ply > 0 && beta - alpha == 1 && depth <= MAKHOS_RFP_MAX_DEPTH && !has_cap &&
        beta > -MAKHOS_SEARCH_MATE + MAKHOS_SEARCH_MAX_PLY &&
        beta < MAKHOS_SEARCH_MATE - MAKHOS_SEARCH_MAX_PLY && repetition_count <= 1 &&
        native_count_bits(position->red | position->black) >= MAKHOS_RFP_MIN_PIECES &&
        (int)position->reversible_plies + MAKHOS_RFP_NO_PROGRESS_MARGIN <
            (int)context->no_progress_plies) {
        Position opp_pos = *position;
        opp_pos.turn = other(position->turn);
        if (!fast_has_capture_bitboard_ptr(&opp_pos) && !opponent_can_promote_quietly(*position)) {
#if MAKHOS_TT_CLUSTER16
            if (node_static_eval == MAKHOS_TT_EVAL_NONE) {
                int raw_eval = native_search_evaluate_ptr(context, position, position->turn, ply);
                if (raw_eval > 27999) raw_eval = 27999;
                if (raw_eval < -27999) raw_eval = -27999;
                node_static_eval = (int16_t)raw_eval;
            }
            int rfp_eval = (int)node_static_eval;
            if (tt_found && tt_hit_score > -300000 && tt_hit_score < 300000) {
                if (tt_hit_flag == SEARCH_TT_EXACT) {
                    rfp_eval = tt_hit_score;
                } else if (tt_hit_flag == SEARCH_TT_LOWER && tt_hit_score > rfp_eval) {
                    rfp_eval = tt_hit_score;
                } else if (tt_hit_flag == SEARCH_TT_UPPER && tt_hit_score < rfp_eval) {
                    rfp_eval = tt_hit_score;
                }
            }
#else
            int rfp_eval = native_search_evaluate_ptr(context, position, position->turn, ply);
#endif
            if (rfp_eval - RFP_MARGIN_VAL * depth >= beta) {
                if (context->stopped) return 0;
                context->pv_length[ply] = 0;
                return beta;
            }
        }
    }
#endif

#if MAKHOS_RAZORING
    if (ply > 0 && !is_pv && depth <= 2 && !has_cap &&
        alpha > -MAKHOS_SEARCH_MATE + MAKHOS_SEARCH_MAX_PLY &&
        alpha < MAKHOS_SEARCH_MATE - MAKHOS_SEARCH_MAX_PLY && repetition_count <= 1 &&
        native_count_bits(position->red | position->black) >= MAKHOS_RFP_MIN_PIECES &&
        (int)position->reversible_plies + MAKHOS_RFP_NO_PROGRESS_MARGIN <
            (int)context->no_progress_plies) {
        Position self_flip = *position;
        self_flip.turn = other(position->turn);
        if (!opponent_can_promote_quietly(self_flip)) {
#if MAKHOS_TT_CLUSTER16
            if (node_static_eval == MAKHOS_TT_EVAL_NONE) {
                int raw_eval = native_search_evaluate_ptr(context, position, position->turn, ply);
                if (raw_eval > 27999) raw_eval = 27999;
                if (raw_eval < -27999) raw_eval = -27999;
                node_static_eval = (int16_t)raw_eval;
            }
            int razor_eval = (int)node_static_eval;
            if (tt_found && tt_hit_score > -300000 && tt_hit_score < 300000) {
                if (tt_hit_flag == SEARCH_TT_EXACT) {
                    razor_eval = tt_hit_score;
                } else if (tt_hit_flag == SEARCH_TT_LOWER && tt_hit_score > razor_eval) {
                    razor_eval = tt_hit_score;
                } else if (tt_hit_flag == SEARCH_TT_UPPER && tt_hit_score < razor_eval) {
                    razor_eval = tt_hit_score;
                }
            }
#else
            int razor_eval = native_search_evaluate_ptr(context, position, position->turn, ply);
#endif
            if (razor_eval + RAZOR_MARGIN_VAL * depth <= alpha) {
                if (context->stopped) return 0;
                context->pv_length[ply] = 0;
                return alpha;
            }
        }
    }
#endif

    bool best_rep_dep = false;
    bool any_rep_dep = false;
    if (allow_null && depth >= 3 && ply > 0 &&
#if MAKHOS_NMP_TAINT_VERIFY
        (ply >= context->verify_nmp_min_ply || position->turn != context->verify_nmp_side) &&
        !(context->verify_nmp_draw && beta >= -MAKHOS_TAINT_DRAW_BAND &&
          beta <= MAKHOS_TAINT_DRAW_BAND) &&
#endif
        !has_cap && native_count_bits(position->red | position->black) > 6 && repetition_count <= 1
#if MAKHOS_NULL_EVAL_GUARD
        && beta - alpha == 1 && beta > -MAKHOS_SEARCH_MATE + 1000 &&
        beta < MAKHOS_SEARCH_MATE - 1000
#endif
    ) {
        bool nmp_eval_ok = true;
#if MAKHOS_NULL_EVAL_GUARD
#if MAKHOS_TT_CLUSTER16
        if (node_static_eval == MAKHOS_TT_EVAL_NONE) {
            int raw_eval = native_search_evaluate_ptr(context, position, position->turn, ply);
            if (raw_eval > 27999) raw_eval = 27999;
            if (raw_eval < -27999) raw_eval = -27999;
            node_static_eval = (int16_t)raw_eval;
        }
        int nmp_eval = (int)node_static_eval;
        if (tt_found && repetition_count <= 1 && tt_hit_score > -300000 && tt_hit_score < 300000) {
            if (tt_hit_flag == SEARCH_TT_EXACT) {
                nmp_eval = tt_hit_score;
            } else if (tt_hit_flag == SEARCH_TT_LOWER && tt_hit_score > nmp_eval) {
                nmp_eval = tt_hit_score;
            } else if (tt_hit_flag == SEARCH_TT_UPPER && tt_hit_score < nmp_eval) {
                nmp_eval = tt_hit_score;
            }
        }
        nmp_eval_ok = (nmp_eval >= beta);
#else
        nmp_eval_ok = (native_search_evaluate_ptr(context, position, position->turn, ply) >= beta);
#endif
#endif
        if (nmp_eval_ok) {
            int reduction = depth >= NULL_DEEP_DEPTH ? NULL_DEEP_REDUCTION : 2;
#if MAKHOS_DEEP_NMP_EVAL && MAKHOS_NULL_EVAL_GUARD && MAKHOS_TT_CLUSTER16
            if (nmp_eval > beta) {
                int extra_r = (nmp_eval - beta) / DEEP_NMP_DIV_VAL;
                if (extra_r > 2) extra_r = 2;
                reduction += extra_r;
            }
#endif
            Position null_position = *position;
            null_position.turn = other(position->turn);
            ++null_position.reversible_plies;
            int null_depth = depth - 1 - reduction;
            uint64_t null_key;
            size_t null_tt_index;
            bool null_has_key;
            v3b_prefetch_child_tt(context, &null_position, null_depth, &null_key, &null_tt_index,
                                  &null_has_key);
            context->line[ply + 1] = null_position;
            if (!native_search_prepare_child(context, null_position, ply + 1)) {
                return 0;
            }
            int null_score =
                -native_negamax_ptr(context, &null_position, null_depth, -beta, -beta + 1, ply + 1,
                                    false, null_key, null_tt_index, null_has_key);
            if (context->repetition_dependent[ply + 1]) {
                any_rep_dep = true;
            }
            if (context->stopped) {
                return 0;
            }
#if MAKHOS_NULL_VERIFY
            if (null_score >= beta && depth >= MAKHOS_NULL_VERIFY_MIN_DEPTH) {
                bool saved_any_rep = any_rep_dep;
                int vdepth = depth - 1 - reduction;
                int verified = native_negamax_ptr(context, position, vdepth, beta - 1, beta, ply,
                                                  false, key, tt_index, true);
                any_rep_dep = saved_any_rep || (context->repetition_dependent[ply] != 0);
                context->repetition_dependent[ply] = any_rep_dep ? 1 : 0;
                if (context->stopped) {
                    return 0;
                }
                if (verified < beta) null_score = verified;
            }
#endif
            if (null_score >= beta) {
                context->repetition_dependent[ply] = any_rep_dep ? 1 : 0;
#if MAKHOS_NMP_TAINT_VERIFY
                if (beta >= -MAKHOS_TAINT_DRAW_BAND && beta <= MAKHOS_TAINT_DRAW_BAND) {
                    context->nmp_tainted[ply] = 1;
                }
#endif
                return beta;
            }
        }
    }

    int original_alpha = alpha;
    int best_score = -MAKHOS_SEARCH_INFINITY;
    Move best_move;
    memset(&best_move, 0, sizeof(best_move));
    context->pv_length[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    bool best_tainted = false;
    bool any_tainted = false;
#endif
#if MAKHOS_SINGULAR
    int singular_extension = 0;
    const bool may_singular =
        ply > 0 && depth >= MAKHOS_SINGULAR_MIN_DEPTH &&
        (singular_tt_flag == SEARCH_TT_LOWER || singular_tt_flag == SEARCH_TT_EXACT) &&
        singular_tt_depth >= depth - 3 && repetition_count <= 1 &&
        singular_tt_score > -MAKHOS_SEARCH_MATE + 1000 &&
        singular_tt_score < MAKHOS_SEARCH_MATE - 1000;
#endif

    Move *moves = NULL;
    uint32_t move_count = 0U;
    uint64_t local_keys[64];
    uint64_t *keys = NULL;
    uint32_t start_index = 0U;
    uint32_t sorted_upto = 0U;
    uint32_t saved_arena_top = context->move_arena_top;

#if MAKHOS_TT_CLUSTER16
    /* Staged quiet TT-move fast-path is bounded to depth <= 2 to preserve 100%
     * bit-exact search trees vs unstaged move ordering: searching the TT move
     * at depth >= 3 can update context->history[turn] inside its subtree before
     * sibling weights are evaluated here, altering sibling tie-breaking/order.
     * At depth <= 2 the child subtree searches at depth <= 1 / qsearch and
     * never mutates history before remaining siblings are scored. Lifting this
     * bound to depth >= 3 is a future non-bit-exact SPRT candidate. */
    bool staged_tt_hit = false;
    Move staged_tt_move;
    if (depth <= 2 && !has_cap &&
#if MAKHOS_SINGULAR
        !may_singular &&
#endif
        tt_move_sig != 0U) {
        staged_tt_hit = v3b_decode_quiet_tt_move(position, tt_move_sig, &staged_tt_move);
    }
    if (staged_tt_hit) {
        uint64_t child_key;
        size_t child_tt_index;
        bool child_has_key;
        v3b_prefetch_child_tt(context, &staged_tt_move.next, depth - 1, &child_key, &child_tt_index,
                              &child_has_key);
        context->line[ply + 1] = staged_tt_move.next;
        if (!native_search_prepare_child(context, staged_tt_move.next, ply + 1)) {
            return 0;
        }
        int score = -native_negamax_ptr(context, &staged_tt_move.next, depth - 1, -beta, -alpha,
                                        ply + 1, true, child_key, child_tt_index, child_has_key);
        bool child_rep_dep = (context->repetition_dependent[ply + 1] != 0);
        if (child_rep_dep) {
            any_rep_dep = true;
        }
        if (context->stopped) {
            return 0;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        bool child_tainted = (context->nmp_tainted[ply + 1] != 0);
        if (child_tainted) any_tainted = true;
#endif
        if (score > best_score) {
            best_score = score;
            best_move = staged_tt_move;
            best_rep_dep = child_rep_dep;
#if MAKHOS_NMP_TAINT_VERIFY
            best_tainted = child_tainted;
#endif
            if (is_pv) {
                store_native_pv_move(&context->pv[ply][0], &staged_tt_move);
                uint8_t child_length = context->pv_length[ply + 1];
                if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                    child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
                }
                if (child_length > 0) {
                    memcpy(&context->pv[ply][1], &context->pv[ply + 1][0],
                           (size_t)child_length * sizeof(NativePVMove));
                }
                context->pv_length[ply] = (uint8_t)(child_length + 1);
            }
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            record_search_cutoff_ptr(context, position, &staged_tt_move, depth, ply);
            goto v3b_store_tt;
        }
        /* Staged quiet TT move did not cut off: generate remaining quiet moves
         * with staged_tt_move placed at moves[0] so malus covers index 0. */
        saved_arena_top = context->move_arena_top;
        uint32_t skip_ft =
            ((uint32_t)staged_tt_move.path[0] << 5) | (uint32_t)staged_tt_move.path[1];
        if (!v3b_generate_moves_arena(context, position, ply, false, &staged_tt_move, skip_ft,
                                      &moves, &move_count)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        if (move_count <= 1U) {
            context->move_arena_top = saved_arena_top;
            goto v3b_store_tt;
        }
        keys = v3b_order_keys_buf(context, move_count, local_keys);
        if (MAKHOS_UNLIKELY(keys == NULL)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        keys[0] = v3b_pack_order_key(10000000, 0U);
        for (uint32_t i = 1U; i < move_count; ++i) {
            int32_t w = move_order_weight_no_tt_ptr(context, position, &moves[i], ply);
            keys[i] = v3b_pack_order_key(w, i);
        }
        start_index = 1U;
        sorted_upto = 1U;
    } else
#endif
    {
        saved_arena_top = context->move_arena_top;
        if (!v3b_generate_moves_arena(context, position, ply, has_cap, NULL, UINT32_MAX, &moves,
                                      &move_count)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        if (MAKHOS_UNLIKELY(move_count == 0U)) {
            context->move_arena_top = saved_arena_top;
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
        keys = v3b_order_keys_buf(context, move_count, local_keys);
        if (MAKHOS_UNLIKELY(keys == NULL)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
#if MAKHOS_TT_CLUSTER16
        int32_t tt_move_idx = -1;
        for (uint32_t i = 0U; i < move_count; ++i) {
            int32_t w;
            if (tt_move_sig != 0U && tt_move_idx < 0 &&
                encode_tt16_move(&moves[i]) == tt_move_sig) {
                tt_move_idx = (int32_t)i;
                w = 10000000;
            } else {
                w = move_order_weight_no_tt_ptr(context, position, &moves[i], ply);
            }
            keys[i] = v3b_pack_order_key(w, i);
        }
#if MAKHOS_PROBCUT
        if (ply > 0 && !is_pv && depth >= 5 && has_cap && move_count >= 1U &&
            beta > -MAKHOS_SEARCH_MATE + MAKHOS_SEARCH_MAX_PLY &&
            beta < MAKHOS_SEARCH_MATE - MAKHOS_SEARCH_MAX_PLY && repetition_count <= 1) {
            int pc_beta = beta + PROBCUT_MARGIN_VAL;
            int pc_depth = depth - 4;
            bool skip_pc =
                (tt_found && (int)entry_snapshot.depth >= pc_depth && tt_hit_score < pc_beta &&
                 (tt_hit_flag == SEARCH_TT_UPPER || tt_hit_flag == SEARCH_TT_EXACT));
            if (!skip_pc) {
                for (uint32_t pidx = 0U; pidx < move_count; ++pidx) {
                    uint32_t mi = v3b_pick_best_move_idx(keys, pidx, move_count);
                    sorted_upto = pidx + 1U;
                    Move *move = &moves[mi];
                    context->line[ply + 1] = move->next;
                    if (!native_search_prepare_child(context, move->next, ply + 1)) {
                        context->move_arena_top = saved_arena_top;
                        return 0;
                    }
                    int qscore = -native_quiescence_ptr(context, &move->next, -pc_beta,
                                                        -pc_beta + 1, ply + 1);
                    if (context->stopped) {
                        context->move_arena_top = saved_arena_top;
                        return 0;
                    }
                    if (qscore >= pc_beta) {
                        uint64_t child_key;
                        size_t child_tt_index;
                        bool child_has_key;
                        v3b_prefetch_child_tt(context, &move->next, pc_depth, &child_key,
                                              &child_tt_index, &child_has_key);
                        int pc_score = -native_negamax_ptr(context, &move->next, pc_depth, -pc_beta,
                                                           -pc_beta + 1, ply + 1, true, child_key,
                                                           child_tt_index, child_has_key);
                        if (context->stopped) {
                            context->move_arena_top = saved_arena_top;
                            return 0;
                        }
                        if (pc_score >= pc_beta) {
                            bool pc_rep = (context->repetition_dependent[ply + 1] != 0);
                            context->repetition_dependent[ply] = pc_rep ? 1 : 0;
                            if (!pc_rep) {
                                (void)store_native_tt_entry(context, tt_index, key, pc_score,
                                                            pc_depth + 1, SEARCH_TT_LOWER, move,
                                                            ply, node_static_eval
#if MAKHOS_NMP_TAINT_VERIFY
                                                            ,
                                                            (context->nmp_tainted[ply + 1] != 0)
#endif
                                );
                            }
                            context->move_arena_top = saved_arena_top;
                            context->pv_length[ply] = 0;
                            return pc_score;
                        }
                    }
                }
            }
        }
#endif
#if MAKHOS_SINGULAR
        if (may_singular && tt_move_idx >= 0 && move_count > 1U) {
            (void)v3b_pick_best_move_idx(keys, 0U, move_count);
            sorted_upto = 1U;
            int singular_beta = singular_tt_score - SINGULAR_MARGIN_VAL * depth;
            int singular_depth = (depth - 1) / 2;
            bool singular = true;
            for (uint32_t sidx = 1U; sidx < move_count; ++sidx) {
                uint32_t mi = v3b_pick_best_move_idx(keys, sidx, move_count);
                sorted_upto = sidx + 1U;
                Move *move = &moves[mi];
                uint64_t child_key;
                size_t child_tt_index;
                bool child_has_key;
                v3b_prefetch_child_tt(context, &move->next, singular_depth, &child_key,
                                      &child_tt_index, &child_has_key);
                context->line[ply + 1] = move->next;
                if (!native_search_prepare_child(context, move->next, ply + 1)) {
                    context->move_arena_top = saved_arena_top;
                    return 0;
                }
                int score = -native_negamax_ptr(context, &move->next, singular_depth,
                                                -singular_beta, -singular_beta + 1, ply + 1, true,
                                                child_key, child_tt_index, child_has_key);
                if (context->repetition_dependent[ply + 1]) {
                    any_rep_dep = true;
                }
                if (context->stopped) {
                    context->move_arena_top = saved_arena_top;
                    return 0;
                }
                if (score >= singular_beta) {
                    singular = false;
#if MAKHOS_SINGULAR_MULTICUT_NEG
                    if (!is_pv && singular_beta >= beta &&
                        singular_beta > -MAKHOS_SEARCH_MATE + 1000 &&
                        singular_beta < MAKHOS_SEARCH_MATE - 1000 && !any_rep_dep) {
                        context->move_arena_top = saved_arena_top;
                        context->pv_length[ply] = 0;
                        return singular_beta;
                    }
#endif
                    break;
                }
            }
#if MAKHOS_SINGULAR_MULTICUT_NEG
            if (singular) {
                singular_extension = 1;
            } else if (!is_pv && singular_tt_score >= beta) {
                singular_extension = -1;
            }
#else
            singular_extension = singular ? 1 : 0;
#endif
        }
#endif
#else
        NativeCompactMove current_tt_move;
#if MAKHOS_SHARED_TT
        NativeTTEntry refreshed_entry;
        load_native_tt_entry(context, tt_index, &refreshed_entry);
        current_tt_move = refreshed_entry.best_move;
#else
        current_tt_move = entry->best_move;
#endif
        if (has_tt_compact_snapshot &&
            memcmp(&tt_compact_snapshot, &current_tt_move, sizeof(tt_compact_snapshot)) != 0) {
            tt_compact_snapshot = current_tt_move;
            expand_compact_tt_move(&tt_move_storage, &tt_compact_snapshot);
            tt_move = &tt_move_storage;
        }
        int32_t tt_move_idx = -1;
        for (uint32_t i = 0U; i < move_count; ++i) {
            int32_t w;
            if (tt_move != NULL && tt_move_idx < 0 && same_move(&moves[i], tt_move)) {
                tt_move_idx = (int32_t)i;
                w = 10000000;
            } else {
                w = move_order_weight_no_tt_ptr(context, position, &moves[i], ply);
            }
            keys[i] = v3b_pack_order_key(w, i);
        }
#if MAKHOS_SINGULAR
        if (may_singular && tt_move != NULL && tt_move_idx >= 0 && move_count > 1U) {
            (void)v3b_pick_best_move_idx(keys, 0U, move_count);
            sorted_upto = 1U;
            int singular_beta = singular_tt_score - SINGULAR_MARGIN_VAL * depth;
            int singular_depth = (depth - 1) / 2;
            bool singular = true;
            for (uint32_t sidx = 1U; sidx < move_count; ++sidx) {
                uint32_t mi = v3b_pick_best_move_idx(keys, sidx, move_count);
                sorted_upto = sidx + 1U;
                Move *move = &moves[mi];
                uint64_t child_key;
                size_t child_tt_index;
                bool child_has_key;
                v3b_prefetch_child_tt(context, &move->next, singular_depth, &child_key,
                                      &child_tt_index, &child_has_key);
                context->line[ply + 1] = move->next;
                if (!native_search_prepare_child(context, move->next, ply + 1)) {
                    context->move_arena_top = saved_arena_top;
                    return 0;
                }
                int score = -native_negamax_ptr(context, &move->next, singular_depth,
                                                -singular_beta, -singular_beta + 1, ply + 1, true,
                                                child_key, child_tt_index, child_has_key);
                if (context->repetition_dependent[ply + 1]) {
                    any_rep_dep = true;
                }
                if (context->stopped) {
                    context->move_arena_top = saved_arena_top;
                    return 0;
                }
                if (score >= singular_beta) {
                    singular = false;
                    break;
                }
            }
            singular_extension = singular ? 1 : 0;
        }
#endif
#endif
    }

    for (uint32_t index = start_index; index < move_count; ++index) {
        uint32_t mi = (index < sorted_upto) ? v3b_unpack_order_idx(keys[index])
                                            : v3b_pick_best_move_idx(keys, index, move_count);
        Move *move = &moves[mi];
        int score;
        if (index == 0U) {
            int ext = 0;
#if MAKHOS_SINGULAR
            ext = singular_extension;
#endif
            int first_depth = depth - 1 + ext;
            uint64_t child_key;
            size_t child_tt_index;
            bool child_has_key;
            v3b_prefetch_child_tt(context, &move->next, first_depth, &child_key, &child_tt_index,
                                  &child_has_key);
            context->line[ply + 1] = move->next;
            if (!native_search_prepare_child(context, move->next, ply + 1)) {
                context->move_arena_top = saved_arena_top;
                return 0;
            }
            score = -native_negamax_ptr(context, &move->next, first_depth, -beta, -alpha, ply + 1,
                                        true, child_key, child_tt_index, child_has_key);
        } else {
            bool quiet = move->capture_count == 0 && !move->promotes;
#if MAKHOS_LMR_LOG
            int reduction = 0;
            if (quiet && index >= 2U && depth >= 3) {
                reduction = LMR_TABLE[depth < 64 ? depth : 63][index + 1U < 32U ? index + 1U : 31U];
                if (beta - alpha > 1 && reduction > 0) --reduction;
#if MAKHOS_HIST_LMR
                {
                    int32_t qstat = context->history[position->turn][move->path[0]]
                                                    [move->path[move->path_len - 1]];
                    int hadj = qstat / 10240;
                    if (hadj > 1) hadj = 1;
                    if (hadj < -1) hadj = -1;
                    reduction -= hadj;
                    if (reduction < 0) reduction = 0;
                }
#endif
                if (reduction > depth - 2) reduction = depth - 2;
            }
#else
            int reduction = quiet && index >= 3U && depth >= 3 ? 1 + (index >= 6U ? 1 : 0) : 0;
#endif
            int child_depth = depth - 1 - reduction;
            uint64_t child_key;
            size_t child_tt_index;
            bool child_has_key;
            v3b_prefetch_child_tt(context, &move->next, child_depth, &child_key, &child_tt_index,
                                  &child_has_key);
            context->line[ply + 1] = move->next;
            if (!native_search_prepare_child(context, move->next, ply + 1)) {
                context->move_arena_top = saved_arena_top;
                return 0;
            }
            score = -native_negamax_ptr(context, &move->next, child_depth, -alpha - 1, -alpha,
                                        ply + 1, true, child_key, child_tt_index, child_has_key);
#if MAKHOS_PVS_LMR_FIX
            if (!context->stopped && reduction > 0 && score > alpha) {
                if (!child_has_key) {
                    v3b_prefetch_child_tt(context, &move->next, depth - 1, &child_key,
                                          &child_tt_index, &child_has_key);
                } else if (depth - 1 > 0) {
                    __builtin_prefetch(&context->tt[child_tt_index], 0, 3);
                }
                score =
                    -native_negamax_ptr(context, &move->next, depth - 1, -alpha - 1, -alpha,
                                        ply + 1, true, child_key, child_tt_index, child_has_key);
            }
            if (!context->stopped && is_pv && score > alpha && score < beta) {
                if (!child_has_key) {
                    v3b_prefetch_child_tt(context, &move->next, depth - 1, &child_key,
                                          &child_tt_index, &child_has_key);
                } else if (depth - 1 > 0) {
                    __builtin_prefetch(&context->tt[child_tt_index], 0, 3);
                }
                score = -native_negamax_ptr(context, &move->next, depth - 1, -beta, -alpha, ply + 1,
                                            true, child_key, child_tt_index, child_has_key);
            }
#else
            if (!context->stopped && score > alpha) {
                if (!child_has_key) {
                    v3b_prefetch_child_tt(context, &move->next, depth - 1, &child_key,
                                          &child_tt_index, &child_has_key);
                } else if (depth - 1 > 0) {
                    __builtin_prefetch(&context->tt[child_tt_index], 0, 3);
                }
                score = -native_negamax_ptr(context, &move->next, depth - 1, -beta, -alpha, ply + 1,
                                            true, child_key, child_tt_index, child_has_key);
            }
#endif
        }
        bool child_rep_dep = (context->repetition_dependent[ply + 1] != 0);
        if (child_rep_dep) {
            any_rep_dep = true;
        }
        if (context->stopped) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        bool child_tainted = (context->nmp_tainted[ply + 1] != 0);
        if (child_tainted) any_tainted = true;
#endif
        if (score > best_score) {
            best_score = score;
            best_move = *move;
            best_rep_dep = child_rep_dep;
#if MAKHOS_NMP_TAINT_VERIFY
            best_tainted = child_tainted;
#endif
            if (is_pv) {
                store_native_pv_move(&context->pv[ply][0], move);
                uint8_t child_length = context->pv_length[ply + 1];
                if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                    child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
                }
                if (child_length > 0) {
                    memcpy(&context->pv[ply][1], &context->pv[ply + 1][0],
                           (size_t)child_length * sizeof(NativePVMove));
                }
                context->pv_length[ply] = (uint8_t)(child_length + 1);
            }
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            record_search_cutoff_ptr(context, position, move, depth, ply);
#if MAKHOS_HISTORY_MALUS
            if (move->capture_count == 0 && ply < MAKHOS_SEARCH_MAX_PLY) {
                apply_history_malus_keys_ptr(context, position, moves, keys, index, depth);
            }
#endif
            break;
        }
    }
    context->move_arena_top = saved_arena_top;

#if MAKHOS_TT_CLUSTER16
v3b_store_tt:
#endif
{
    uint8_t flag = best_score >= beta
                       ? SEARCH_TT_LOWER
                       : (best_score > original_alpha ? SEARCH_TT_EXACT : SEARCH_TT_UPPER);
#if MAKHOS_NMP_TAINT_VERIFY
    bool node_tainted = best_score >= -MAKHOS_TAINT_DRAW_BAND &&
                        best_score <= MAKHOS_TAINT_DRAW_BAND &&
                        (flag == SEARCH_TT_LOWER ? best_tainted : any_tainted);
    context->nmp_tainted[ply] = node_tainted ? 1 : 0;
#endif
    bool node_rep_dep = (flag == SEARCH_TT_LOWER) ? best_rep_dep : any_rep_dep;
    context->repetition_dependent[ply] = node_rep_dep ? 1 : 0;
    if (!node_rep_dep) {
#if MAKHOS_SHARED_TT
#if MAKHOS_TT_CLUSTER16
        const Move *store_mv = (flag == SEARCH_TT_UPPER) ? NULL : &best_move;
#else
        const Move *store_mv = &best_move;
#endif
        (void)store_native_tt_entry(context, tt_index, key, best_score, depth, flag, store_mv, ply
#if MAKHOS_TT_CLUSTER16
                                    ,
                                    node_static_eval
#endif
#if MAKHOS_NMP_TAINT_VERIFY
                                    ,
                                    node_tainted
#endif
        );
#else
            if (entry->key != key || entry->generation != context->generation ||
                depth >= entry->depth) {
                entry->key = key;
                entry->score = score_to_tt(best_score, ply);
                entry->depth = (int16_t)depth;
                entry->flag = flag;
                entry->generation = context->generation;
                compact_tt_move(&entry->best_move, &best_move);
            }
#endif
    }
}
    return best_score;
}

static int native_negamax(NativeSearchContext *context, Position position, int depth, int alpha,
                          int beta, int ply, bool allow_null) {
    uint64_t k = 0U;
    size_t idx = 0U;
    bool has_k = false;
    v3b_prefetch_child_tt(context, &position, depth, &k, &idx, &has_k);
    return native_negamax_ptr(context, &position, depth, alpha, beta, ply, allow_null, k, idx,
                              has_k);
}
#else
static int native_negamax(NativeSearchContext *context, Position position, int depth, int alpha,
                          int beta, int ply, bool allow_null) {
    const bool is_pv = (beta - alpha > 1);
    if (ply >= MAKHOS_SEARCH_MAX_PLY - 1 || search_clock_horizon(context, position)) {
#if MAKHOS_NMP_TAINT_VERIFY
        context->nmp_tainted[ply] = 0;
#endif
        return native_search_evaluate(context, position, position.turn, ply);
    }
    context->repetition_dependent[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    context->nmp_tainted[ply] = 0;
#endif
    if (depth <= 0) {
        return native_quiescence(context, position, alpha, beta, ply);
    }
    uint64_t key = SEARCH_KEY_FOR(search_clock_off(context), position);
    size_t tt_index = native_tt_index(context, key);
    __builtin_prefetch(&context->tt[tt_index], 0, 3);
    context->pv_length[ply] = 0;
    ++context->nodes;
    if (search_time_expired(context)) return 0;
    int repetition_count = context->repetition_limit > 0
                               ? search_repetition_count(context, position, ply
#if MAKHOS_REPETITION_CENSUS
                                                         ,
                                                         false
#endif
                                                         )
                               : 1;
    if (context->repetition_limit > 0 && repetition_count >= context->repetition_limit) {
        context->repetition_dependent[ply] = 1;
        context->pv_length[ply] = 0;
        return 0;
    }
    if (search_rules_draw(context, position)) {
        context->pv_length[ply] = 0;
        return 0;
    }
#if MAKHOS_SEARCH_TB_DRAW
    {
        int tb_score;
        if (search_tablebase_draw(context, position, ply, &tb_score)) {
            context->pv_length[ply] = 0;
            return tb_score;
        }
    }
#endif

    MoveList *moves;

#if MAKHOS_TT_CLUSTER16
    NativeTTEntry entry_snapshot;
    bool tt_found = false;
    uint16_t tt_move_sig = 0U;
    for (size_t way = 0; way < 4; ++way) {
        NativeTTEntry slot;
        load_native_tt_entry(context, tt_index + way, &slot);
        if ((slot.flag_gen & 3U) != SEARCH_TT_EMPTY && slot.key == key) {
            entry_snapshot = slot;
            tt_found = true;
            break;
        }
    }
    SEARCH_TELEMETRY_INC(context, tt_probes);
    Move *tt_move = NULL;
    Move tt_move_storage;
#if MAKHOS_SINGULAR
    int singular_tt_score = 0;
    int singular_tt_depth = -1;
    uint8_t singular_tt_flag = SEARCH_TT_EMPTY;
#endif
    if (tt_found) {
        uint8_t entry_flag = entry_snapshot.flag_gen & 3U;
#if MAKHOS_NMP_TAINT_VERIFY
        bool entry_tainted = (entry_snapshot.flag_gen & 4U) != 0U;
#endif
        int entry_depth = (int)entry_snapshot.depth;
        SEARCH_TELEMETRY_INC(context, tt_hits);
#if MAKHOS_SINGULAR
        singular_tt_score = score_from_tt(unpack_tt16_score(entry_snapshot.score), ply);
        singular_tt_depth = entry_depth;
        singular_tt_flag = entry_flag;
#endif
        tt_move_sig = entry_snapshot.move_sig;
        if (entry_depth >= depth && repetition_count <= 1 &&
            position.reversible_plies + depth < context->no_progress_plies) {
            int tt_score = score_from_tt(unpack_tt16_score(entry_snapshot.score), ply);
            bool tt_cutoff = entry_flag == SEARCH_TT_EXACT ||
                             (entry_flag == SEARCH_TT_LOWER && tt_score >= beta) ||
                             (entry_flag == SEARCH_TT_UPPER && tt_score <= alpha);
#if MAKHOS_NMP_TAINT_VERIFY
            bool draw_tainted = entry_tainted && tt_score >= -MAKHOS_TAINT_DRAW_BAND &&
                                tt_score <= MAKHOS_TAINT_DRAW_BAND;
            if (tt_cutoff && draw_tainted && context->verify_nmp_draw) {
                tt_cutoff = false;
            }
#endif
            if (tt_cutoff) {
                if (!native_has_legal_move(position)) {
                    context->pv_length[ply] = 0;
                    return -MAKHOS_SEARCH_MATE + ply;
                }
#if MAKHOS_NMP_TAINT_VERIFY
                context->nmp_tainted[ply] = draw_tainted ? 1 : 0;
#endif
                context->pv_length[ply] = 0;
                SEARCH_TELEMETRY_INC(context, tt_cutoffs);
                return tt_score;
            }
        }
    }
#else
#if MAKHOS_SHARED_TT
    NativeTTEntry entry_snapshot;
    load_native_tt_entry(context, tt_index, &entry_snapshot);
    NativeTTEntry *entry = &entry_snapshot;
#else
    NativeTTEntry *entry = &context->tt[tt_index];
#endif
    SEARCH_TELEMETRY_INC(context, tt_probes);
    if (entry->flag != SEARCH_TT_EMPTY && entry->key != key) {
        SEARCH_TELEMETRY_INC(context, tt_collisions);
    }
    Move *tt_move = NULL;
    Move tt_move_storage;
    NativeCompactMove tt_compact_snapshot;
    bool has_tt_compact_snapshot = false;
#if MAKHOS_SINGULAR
    int singular_tt_score = 0;
    int singular_tt_depth = -1;
    uint8_t singular_tt_flag = SEARCH_TT_EMPTY;
#endif
    if (entry->key == key && entry->flag != SEARCH_TT_EMPTY) {
        SEARCH_TELEMETRY_INC(context, tt_hits);
#if MAKHOS_SINGULAR
        singular_tt_score = score_from_tt(entry->score, ply);
        singular_tt_depth = entry->depth;
        singular_tt_flag = entry->flag;
#endif
        tt_compact_snapshot = entry->best_move;
        has_tt_compact_snapshot = true;
        expand_compact_tt_move(&tt_move_storage, &tt_compact_snapshot);
        tt_move = &tt_move_storage;
        if (tt_move != NULL) {
            store_native_pv_move(&context->pv[ply][0], tt_move);
            context->pv_length[ply] = 1;
        }
        if (entry->depth >= depth && repetition_count <= 1 &&
            position.reversible_plies + depth < context->no_progress_plies) {
            int tt_score = score_from_tt(entry->score, ply);
            bool tt_cutoff = entry->flag == SEARCH_TT_EXACT ||
                             (entry->flag == SEARCH_TT_LOWER && tt_score >= beta) ||
                             (entry->flag == SEARCH_TT_UPPER && tt_score <= alpha);
            if (tt_cutoff) {
                /*
                 * The accepted ordering checks terminality before trusting a
                 * 64-bit TT key.  Preserve that collision-safe precedence,
                 * but pay for the lightweight check only on an actual cutoff.
                 */
                if (!native_has_legal_move(position)) {
                    context->pv_length[ply] = 0;
                    return -MAKHOS_SEARCH_MATE + ply;
                }
                SEARCH_TELEMETRY_INC(context, tt_cutoffs);
                return tt_score;
            }
        }
    }
#endif

    if (!generate_search_moves(context, position, ply, &moves)) {
        return 0;
    }
    if (moves->count == 0) {
        /* Defensive agreement check with native_has_legal_move(). */
        context->pv_length[ply] = 0;
        return -MAKHOS_SEARCH_MATE + ply;
    }

#if MAKHOS_IIR_CENSUS
    record_iir_census(context, depth, alpha, beta, ply, tt_move,
                      moves->moves[0].capture_count != 0);
#endif

#if MAKHOS_RFP_CENSUS
    int rfp_census_delta = 0;
    int rfp_census_slot = record_rfp_census_node(context, position, moves, depth, alpha, beta, ply,
                                                 repetition_count, &rfp_census_delta);
#endif

#if MAKHOS_REVERSE_FUTILITY
    /*
     * Reverse futility: at a guarded shallow null-window node, a static
     * evaluation this far above beta stands in for the search.  Return the
     * bound only, and store nothing in the TT.
     */
    if (ply > 0 && beta - alpha == 1 && depth <= MAKHOS_RFP_MAX_DEPTH &&
        reverse_futility_guard(context, position, moves, beta, repetition_count) == RFP_ELIGIBLE &&
        native_search_evaluate(context, position, position.turn, ply) - MAKHOS_RFP_MARGIN * depth >=
            beta) {
        if (context->stopped) return 0;
        context->pv_length[ply] = 0;
        return beta;
    }
#endif

    bool best_rep_dep = false;
    bool any_rep_dep = false;
    if (allow_null && depth >= 3 && ply > 0 &&
#if MAKHOS_NMP_TAINT_VERIFY
        (ply >= context->verify_nmp_min_ply || position.turn != context->verify_nmp_side) &&
        !(context->verify_nmp_draw && beta >= -MAKHOS_TAINT_DRAW_BAND &&
          beta <= MAKHOS_TAINT_DRAW_BAND) &&
#endif
        moves->moves[0].capture_count == 0 && native_count_bits(occupied(position)) > 6 &&
        repetition_count <= 1
#if MAKHOS_NULL_EVAL_GUARD
        /*
         * Try null move only where a fail high is expected: a null-window
         * node, away from mate bounds, whose static evaluation already
         * reaches beta.  The evaluation comes last so the cheap guards
         * short-circuit it.
         */
        && beta - alpha == 1 && beta > -MAKHOS_SEARCH_MATE + 1000 &&
        beta < MAKHOS_SEARCH_MATE - 1000 &&
        native_search_evaluate(context, position, position.turn, ply) >= beta
#endif
    ) {
        SEARCH_TELEMETRY_INC(context, null_attempts);
        int reduction = depth >= NULL_DEEP_DEPTH ? NULL_DEEP_REDUCTION : 2;
        Position null_position = position;
        null_position.turn = other(position.turn);
        ++null_position.reversible_plies;
        context->line[ply + 1] = null_position;
        if (!native_search_prepare_child(context, null_position, ply + 1)) {
            return 0;
        }
        int null_score = -native_negamax(context, null_position, depth - 1 - reduction, -beta,
                                         -beta + 1, ply + 1, false);
        if (context->repetition_dependent[ply + 1]) {
            any_rep_dep = true;
        }
        if (context->stopped) {
            return 0;
        }
#if MAKHOS_NULL_VERIFY
        if (null_score >= beta && depth >= MAKHOS_NULL_VERIFY_MIN_DEPTH) {
            /*
             * Re-enter this node with the same position and ply: the move
             * workspace is regenerated identically (ordering comes later) and
             * the entry resets repetition_dependent[ply], so the flags set so
             * far are saved and OR-ed back.
             */
            bool saved_any_rep = any_rep_dep;
            int vdepth = depth - 1 - reduction;
            int verified = native_negamax(context, position, vdepth, beta - 1, beta, ply, false);
            any_rep_dep = saved_any_rep || (context->repetition_dependent[ply] != 0);
            context->repetition_dependent[ply] = any_rep_dep ? 1 : 0;
            if (context->stopped) {
                return 0;
            }
            if (verified < beta) null_score = verified;
        }
#endif
        if (null_score >= beta) {
            context->repetition_dependent[ply] = any_rep_dep ? 1 : 0;
            SEARCH_TELEMETRY_INC(context, null_cutoffs);
#if MAKHOS_RFP_CENSUS
            record_rfp_census_outcome(context, rfp_census_slot, rfp_census_delta, true);
#endif
#if MAKHOS_NMP_TAINT_VERIFY
            if (beta >= -MAKHOS_TAINT_DRAW_BAND && beta <= MAKHOS_TAINT_DRAW_BAND) {
                context->nmp_tainted[ply] = 1;
            }
#endif
            return beta;
        }
    }

#if MAKHOS_TT_CLUSTER16
    if (tt_move_sig != 0U) {
        for (uint32_t index = 0; index < moves->count; ++index) {
            if (encode_tt16_move(&moves->moves[index]) == tt_move_sig) {
                tt_move_storage = moves->moves[index];
                tt_move = &tt_move_storage;
                break;
            }
        }
    }
#else
    /*
     * The accepted full-Move TT keeps tt_move as a pointer into the direct-map
     * entry. A null search can replace that entry before ordering, so refresh
     * only when the compact payload changed to preserve node-for-node behavior.
     * Stabilizing this pointer is a separate search experiment, not part of the
     * representation refactor.
     */
    NativeCompactMove current_tt_move;
#if MAKHOS_SHARED_TT
    NativeTTEntry refreshed_entry;
    load_native_tt_entry(context, tt_index, &refreshed_entry);
    current_tt_move = refreshed_entry.best_move;
#else
    current_tt_move = entry->best_move;
#endif
    if (has_tt_compact_snapshot &&
        memcmp(&tt_compact_snapshot, &current_tt_move, sizeof(tt_compact_snapshot)) != 0) {
        tt_compact_snapshot = current_tt_move;
        expand_compact_tt_move(&tt_move_storage, &tt_compact_snapshot);
        tt_move = &tt_move_storage;
    }
#endif

    order_search_moves(context, position, moves->moves, moves->count, tt_move, ply);
    int original_alpha = alpha;
#if MAKHOS_SINGULAR
    /*
     * Singular verification: the ordered TT move sits first.  Search every
     * other move at half depth against a null window just below the TT lower
     * bound; if none reaches it, the TT move is singular and gets one ply more.
     * Children have their own keys, so no excluded-move TT slot is needed.
     */
    int singular_extension = 0;
    if (ply > 0 && depth >= MAKHOS_SINGULAR_MIN_DEPTH && tt_move != NULL && moves->count > 1 &&
        same_move(&moves->moves[0], tt_move) &&
        (singular_tt_flag == SEARCH_TT_LOWER || singular_tt_flag == SEARCH_TT_EXACT) &&
        singular_tt_depth >= depth - 3 && repetition_count <= 1 &&
        singular_tt_score > -MAKHOS_SEARCH_MATE + 1000 &&
        singular_tt_score < MAKHOS_SEARCH_MATE - 1000) {
        int singular_beta = singular_tt_score - MAKHOS_SINGULAR_MARGIN * depth;
        int singular_depth = (depth - 1) / 2;
        bool singular = true;
        for (uint32_t index = 1; index < moves->count; ++index) {
            Move *move = &moves->moves[index];
            context->line[ply + 1] = move->next;
            if (!native_search_prepare_child(context, move->next, ply + 1)) {
                return 0;
            }
            int score = -native_negamax(context, move->next, singular_depth, -singular_beta,
                                        -singular_beta + 1, ply + 1, true);
            if (context->repetition_dependent[ply + 1]) {
                any_rep_dep = true;
            }
            if (context->stopped) return 0;
            if (score >= singular_beta) {
                singular = false;
                break;
            }
        }
        singular_extension = singular ? 1 : 0;
    }
#endif
    int best_score = -MAKHOS_SEARCH_INFINITY;
    Move best_move;
    memset(&best_move, 0, sizeof(best_move));
    context->pv_length[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    bool best_tainted = false;
    bool any_tainted = false;
#endif

    for (uint32_t index = 0; index < moves->count; ++index) {
        Move *move = &moves->moves[index];
        context->line[ply + 1] = move->next;
        if (!native_search_prepare_child(context, move->next, ply + 1)) {
            return 0;
        }
        int score;
        if (index == 0) {
#if MAKHOS_SINGULAR
            int first_depth = depth - 1 + singular_extension;
#else
            int first_depth = depth - 1;
#endif
            score = -native_negamax(context, move->next, first_depth, -beta, -alpha, ply + 1, true);
        } else {
            bool quiet = move->capture_count == 0 && !move->promotes;
#if MAKHOS_LMR_LOG
            /* Quiet moves from the third on; one ply less at PV nodes, and
             * always at least one ply of depth left. */
            int reduction = 0;
            if (quiet && index >= 2 && depth >= 3) {
                reduction = LMR_TABLE[depth < 64 ? depth : 63][index + 1 < 32 ? index + 1 : 31];
                if (beta - alpha > 1 && reduction > 0) --reduction;
                if (reduction > depth - 2) reduction = depth - 2;
            }
#else
            int reduction = quiet && index >= 3 && depth >= 3 ? 1 + (index >= 6 ? 1 : 0) : 0;
#endif
            score = -native_negamax(context, move->next, depth - 1 - reduction, -alpha - 1, -alpha,
                                    ply + 1, true);
            if (!context->stopped && score > alpha) {
                SEARCH_TELEMETRY_INC(context, pvs_researches);
                if (reduction > 0) {
                    SEARCH_TELEMETRY_INC(context, lmr_researches);
                }
                score =
                    -native_negamax(context, move->next, depth - 1, -beta, -alpha, ply + 1, true);
            }
        }
        bool child_rep_dep = (context->repetition_dependent[ply + 1] != 0);
        if (child_rep_dep) {
            any_rep_dep = true;
        }
        if (context->stopped) {
            return 0;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        bool child_tainted = (context->nmp_tainted[ply + 1] != 0);
        if (child_tainted) any_tainted = true;
#endif
        if (score > best_score) {
            best_score = score;
            best_move = *move;
            best_rep_dep = child_rep_dep;
#if MAKHOS_NMP_TAINT_VERIFY
            best_tainted = child_tainted;
#endif
            if (is_pv) {
                store_native_pv_move(&context->pv[ply][0], move);
                uint8_t child_length = context->pv_length[ply + 1];
                if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                    child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
                }
                if (child_length > 0) {
                    memcpy(&context->pv[ply][1], &context->pv[ply + 1][0],
                           (size_t)child_length * sizeof(NativePVMove));
                }
                context->pv_length[ply] = (uint8_t)(child_length + 1);
            }
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            SEARCH_TELEMETRY_INC(context, beta_cutoffs);
            SEARCH_TELEMETRY_ADD(context, beta_cutoff_index_sum, index);
            if (index == 0) {
                SEARCH_TELEMETRY_INC(context, beta_cutoff_first);
            }
            record_search_cutoff(context, position, move, depth, ply);
#if MAKHOS_HISTORY_MALUS
            if (move->capture_count == 0 && ply < MAKHOS_SEARCH_MAX_PLY) {
                apply_history_malus(context, position, moves->moves, index, depth);
            }
#endif
            break;
        }
    }

#if MAKHOS_RFP_CENSUS
    record_rfp_census_outcome(context, rfp_census_slot, rfp_census_delta, best_score >= beta);
#endif

    uint8_t flag = best_score >= beta
                       ? SEARCH_TT_LOWER
                       : (best_score > original_alpha ? SEARCH_TT_EXACT : SEARCH_TT_UPPER);
#if MAKHOS_NMP_TAINT_VERIFY
    bool node_tainted = best_score >= -MAKHOS_TAINT_DRAW_BAND &&
                        best_score <= MAKHOS_TAINT_DRAW_BAND &&
                        (flag == SEARCH_TT_LOWER ? best_tainted : any_tainted);
    context->nmp_tainted[ply] = node_tainted ? 1 : 0;
#endif
    bool node_rep_dep = (flag == SEARCH_TT_LOWER) ? best_rep_dep : any_rep_dep;
    context->repetition_dependent[ply] = node_rep_dep ? 1 : 0;
    if (!node_rep_dep) {
#if MAKHOS_SHARED_TT
#if MAKHOS_TT_CLUSTER16
        const Move *store_mv = (flag == SEARCH_TT_UPPER) ? NULL : &best_move;
#else
        const Move *store_mv = &best_move;
#endif
        int store_status =
            store_native_tt_entry(context, tt_index, key, best_score, depth, flag, store_mv, ply
#if MAKHOS_TT_CLUSTER16
                                  ,
                                  MAKHOS_TT_EVAL_NONE
#endif
#if MAKHOS_NMP_TAINT_VERIFY
                                  ,
                                  node_tainted
#endif
            );
        if (store_status != 0) {
            SEARCH_TELEMETRY_INC(context, tt_stores);
            if (store_status == 2) {
                SEARCH_TELEMETRY_INC(context, tt_replacements);
            }
        }
#else
        if (entry->key != key || entry->generation != context->generation ||
            depth >= entry->depth) {
            SEARCH_TELEMETRY_INC(context, tt_stores);
            if (entry->flag != SEARCH_TT_EMPTY && entry->key != key) {
                SEARCH_TELEMETRY_INC(context, tt_replacements);
            }
            entry->key = key;
            entry->score = score_to_tt(best_score, ply);
            entry->depth = (int16_t)depth;
            entry->flag = flag;
            entry->generation = context->generation;
            compact_tt_move(&entry->best_move, &best_move);
        }
#endif
    }
    return best_score;
}
#endif

#if !MAKHOS_SEARCH_TELEMETRY
static int native_quiescence_ptr(NativeSearchContext *context, const Position *position, int alpha,
                                 int beta, int ply) {
    const bool is_pv = (beta - alpha > 1);
    if (MAKHOS_UNLIKELY(ply >= MAKHOS_SEARCH_MAX_PLY - 1 ||
                        search_clock_horizon_ptr(context, position))) {
#if MAKHOS_NMP_TAINT_VERIFY
        context->nmp_tainted[ply] = 0;
#endif
        return native_search_evaluate_leaf_ptr(context, position, position->turn, ply);
    }
    context->repetition_dependent[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    context->nmp_tainted[ply] = 0;
#endif
    ++context->nodes;
    if (MAKHOS_UNLIKELY(search_time_expired(context))) return 0;
    if (MAKHOS_UNLIKELY(context->repetition_limit > 0 &&
                        search_repetition_count_ptr(context, position, ply
#if MAKHOS_REPETITION_CENSUS
                                                    ,
                                                    true
#endif
                                                    ) >= context->repetition_limit)) {
        context->repetition_dependent[ply] = 1;
        context->pv_length[ply] = 0;
        return 0;
    }
    if (MAKHOS_UNLIKELY(search_rules_draw_ptr(context, position))) {
        context->pv_length[ply] = 0;
        return 0;
    }
#if MAKHOS_SEARCH_TB_DRAW
    {
        int tb_score;
        if (MAKHOS_UNLIKELY(search_tablebase_draw_fast(context, position, ply, &tb_score))) {
            context->pv_length[ply] = 0;
            return tb_score;
        }
    }
#endif
    if (MAKHOS_LIKELY(!fast_has_capture_bitboard_ptr(position))) {
        if (MAKHOS_UNLIKELY(!fast_has_quiet_move_bitboard_ptr(position))) {
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
        context->pv_length[ply] = 0;
        return native_search_evaluate_leaf_ptr(context, position, position->turn, ply);
    }

    uint32_t saved_arena_top = context->move_arena_top;
    Move *moves = NULL;
    uint32_t move_count = 0U;
    if (!v3b_generate_moves_arena(context, position, ply, true, NULL, UINT32_MAX, &moves,
                                  &move_count)) {
        context->move_arena_top = saved_arena_top;
        return 0;
    }
    if (MAKHOS_UNLIKELY(move_count == 0U)) {
        context->move_arena_top = saved_arena_top;
        if (!fast_has_quiet_move_bitboard_ptr(position)) {
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
        context->pv_length[ply] = 0;
        return native_search_evaluate_leaf_ptr(context, position, position->turn, ply);
    }

    uint64_t local_keys[64];
    uint64_t *keys = NULL;
    if (move_count > 1U) {
        keys = v3b_order_keys_buf(context, move_count, local_keys);
        if (MAKHOS_UNLIKELY(keys == NULL)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        uint32_t kings_mask = position->kings;
        for (uint32_t i = 0U; i < move_count; ++i) {
            const Move *m = &moves[i];
            int king_captures = 0;
            for (uint8_t c = 0; c < m->capture_count; ++c) {
                if ((kings_mask & bit_at(m->captured[c])) != 0U) {
                    ++king_captures;
                }
            }
            int32_t w = 1000000 + (int32_t)m->capture_count * 10000 + king_captures * 100;
            keys[i] = v3b_pack_order_key(w, i);
        }
    }

    int best_score = -MAKHOS_SEARCH_INFINITY;
    context->pv_length[ply] = 0;
    for (uint32_t index = 0U; index < move_count; ++index) {
        uint32_t mi = (move_count > 1U) ? v3b_pick_best_move_idx(keys, index, move_count) : 0U;
        Move *move = &moves[mi];
        context->line[ply + 1] = move->next;
        if (!native_search_prepare_child(context, move->next, ply + 1)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        int score;
        score = -native_quiescence_ptr(context, &move->next, -beta, -alpha, ply + 1);
        if (context->repetition_dependent[ply + 1]) {
            context->repetition_dependent[ply] = 1;
        }
        if (context->stopped) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        if (score > best_score) {
            best_score = score;
            if (is_pv) {
                store_native_pv_move(&context->pv[ply][0], move);
                uint8_t child_length = context->pv_length[ply + 1];
                if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                    child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
                }
                if (child_length > 0) {
                    memcpy(&context->pv[ply][1], &context->pv[ply + 1][0],
                           (size_t)child_length * sizeof(NativePVMove));
                }
                context->pv_length[ply] = (uint8_t)(child_length + 1);
            }
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            break;
        }
    }
    context->move_arena_top = saved_arena_top;
    return best_score;
}

static int native_quiescence(NativeSearchContext *context, Position position, int alpha, int beta,
                             int ply) {
    return native_quiescence_ptr(context, &position, alpha, beta, ply);
}
#else
static int native_quiescence_ptr(NativeSearchContext *context, const Position *position, int alpha,
                                 int beta, int ply) {
    return native_quiescence(context, *position, alpha, beta, ply);
}
static int native_quiescence(NativeSearchContext *context, Position position, int alpha, int beta,
                             int ply) {
    const bool is_pv = (beta - alpha > 1);
    if (ply >= MAKHOS_SEARCH_MAX_PLY - 1 || search_clock_horizon(context, position)) {
#if MAKHOS_NMP_TAINT_VERIFY
        context->nmp_tainted[ply] = 0;
#endif
        return native_search_evaluate(context, position, position.turn, ply);
    }
    context->repetition_dependent[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    context->nmp_tainted[ply] = 0;
#endif
    ++context->nodes;
    SEARCH_TELEMETRY_INC(context, qnodes);
    if (search_time_expired(context)) return 0;
    if (context->repetition_limit > 0 && search_repetition_count(context, position, ply
#if MAKHOS_REPETITION_CENSUS
                                                                 ,
                                                                 true
#endif
                                                                 ) >= context->repetition_limit) {
        context->repetition_dependent[ply] = 1;
        context->pv_length[ply] = 0;
        return 0;
    }
    if (search_rules_draw(context, position)) {
        context->pv_length[ply] = 0;
        return 0;
    }
#if MAKHOS_SEARCH_TB_DRAW
    {
        int tb_score;
        if (search_tablebase_draw(context, position, ply, &tb_score)) {
            context->pv_length[ply] = 0;
            return tb_score;
        }
    }
#endif
    /* Most qnodes have no mandatory capture.  Prove that cheaply before
     * allocating or filling a full MoveList; if a capture exists, keep the
     * authoritative qsearch generator and ordering path unchanged. */
    if (!fast_has_capture_bitboard(position)) {
        if (!native_has_quiet_move(position)) {
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
        context->pv_length[ply] = 0;
        return native_search_evaluate(context, position, position.turn, ply);
    }
    MoveList *moves;
    if (context->workspace[ply] == NULL) {
        context->workspace[ply] = malloc(sizeof(*context->workspace[ply]));
        if (context->workspace[ply] == NULL) {
            context->allocation_failed = true;
            context->stopped = true;
            return 0;
        }
        ++context->workspace_count;
    }
    if (!generate_capture_moves(position, context->workspace[ply])) {
        context->allocation_failed = true;
        context->stopped = true;
        return 0;
    }
    SEARCH_TELEMETRY_INC(context, movegen_calls);
    SEARCH_TELEMETRY_ADD(context, moves_generated, context->workspace[ply]->count);
    moves = context->workspace[ply];
    if (moves->count == 0) {
        if (!native_has_quiet_move(position)) {
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
        context->pv_length[ply] = 0;
        return native_search_evaluate(context, position, position.turn, ply);
    }

    if (moves->count > 1) {
        order_search_moves(context, position, moves->moves, moves->count, NULL, ply);
    }
    int best_score = -MAKHOS_SEARCH_INFINITY;
    context->pv_length[ply] = 0;
    for (uint32_t index = 0; index < moves->count; ++index) {
        Move *move = &moves->moves[index];
        context->line[ply + 1] = move->next;
        if (!native_search_prepare_child(context, move->next, ply + 1)) {
            return 0;
        }
        int score;
        score = -native_quiescence(context, move->next, -beta, -alpha, ply + 1);
        if (context->repetition_dependent[ply + 1]) {
            context->repetition_dependent[ply] = 1;
        }
        if (context->stopped) {
            return 0;
        }
        if (score > best_score) {
            best_score = score;
            if (is_pv) {
                store_native_pv_move(&context->pv[ply][0], move);
                uint8_t child_length = context->pv_length[ply + 1];
                if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                    child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
                }
                if (child_length > 0) {
                    memcpy(&context->pv[ply][1], &context->pv[ply + 1][0],
                           (size_t)child_length * sizeof(NativePVMove));
                }
                context->pv_length[ply] = (uint8_t)(child_length + 1);
            }
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            SEARCH_TELEMETRY_INC(context, q_beta_cutoffs);
            break;
        }
    }
    return best_score;
}
#endif
