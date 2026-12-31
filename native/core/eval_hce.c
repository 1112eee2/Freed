static const int16_t search_red_man_score[32] = {
    111, 111, 111, 111, 101, 107, 107, 107, 114, 118, 118, 108, 118, 128, 128, 124,
    137, 141, 141, 131, 151, 161, 161, 157, 182, 182, 182, 176, 96,  96,  96,  96};
static const int16_t search_black_man_score[32] = {
    96,  96,  96,  96,  176, 182, 182, 182, 157, 161, 161, 151, 131, 141, 141, 137,
    124, 128, 128, 118, 108, 118, 118, 114, 107, 107, 107, 101, 111, 111, 111, 111};
/* Includes the PST edge penalty and the king-activity edge penalty. */
static const int16_t search_king_score[32] = {310, 310, 310, 322, 310, 330, 330, 342, 330, 350, 362,
                                              310, 310, 350, 362, 330, 330, 362, 350, 310, 310, 362,
                                              350, 330, 342, 330, 330, 310, 322, 310, 310, 310};
static const uint32_t search_red_support[32] = {0,
                                                0,
                                                0,
                                                0,
                                                UINT32_C(0x00000001),
                                                UINT32_C(0x00000003),
                                                UINT32_C(0x00000006),
                                                UINT32_C(0x0000000c),
                                                UINT32_C(0x00000030),
                                                UINT32_C(0x00000060),
                                                UINT32_C(0x000000c0),
                                                UINT32_C(0x00000080),
                                                UINT32_C(0x00000100),
                                                UINT32_C(0x00000300),
                                                UINT32_C(0x00000600),
                                                UINT32_C(0x00000c00),
                                                UINT32_C(0x00003000),
                                                UINT32_C(0x00006000),
                                                UINT32_C(0x0000c000),
                                                UINT32_C(0x00008000),
                                                UINT32_C(0x00010000),
                                                UINT32_C(0x00030000),
                                                UINT32_C(0x00060000),
                                                UINT32_C(0x000c0000),
                                                UINT32_C(0x00300000),
                                                UINT32_C(0x00600000),
                                                UINT32_C(0x00c00000),
                                                UINT32_C(0x00800000),
                                                UINT32_C(0x01000000),
                                                UINT32_C(0x03000000),
                                                UINT32_C(0x06000000),
                                                UINT32_C(0x0c000000)};
static const uint32_t search_black_support[32] = {UINT32_C(0x00000030),
                                                  UINT32_C(0x00000060),
                                                  UINT32_C(0x000000c0),
                                                  UINT32_C(0x00000080),
                                                  UINT32_C(0x00000100),
                                                  UINT32_C(0x00000300),
                                                  UINT32_C(0x00000600),
                                                  UINT32_C(0x00000c00),
                                                  UINT32_C(0x00003000),
                                                  UINT32_C(0x00006000),
                                                  UINT32_C(0x0000c000),
                                                  UINT32_C(0x00008000),
                                                  UINT32_C(0x00010000),
                                                  UINT32_C(0x00030000),
                                                  UINT32_C(0x00060000),
                                                  UINT32_C(0x000c0000),
                                                  UINT32_C(0x00300000),
                                                  UINT32_C(0x00600000),
                                                  UINT32_C(0x00c00000),
                                                  UINT32_C(0x00800000),
                                                  UINT32_C(0x01000000),
                                                  UINT32_C(0x03000000),
                                                  UINT32_C(0x06000000),
                                                  UINT32_C(0x0c000000),
                                                  UINT32_C(0x30000000),
                                                  UINT32_C(0x60000000),
                                                  UINT32_C(0xc0000000),
                                                  UINT32_C(0x80000000),
                                                  0,
                                                  0,
                                                  0,
                                                  0};
static const uint32_t search_red_passed_cone[32] = {UINT32_C(0x08844230),
                                                    UINT32_C(0x00089560),
                                                    UINT32_C(0x00112ac0),
                                                    UINT32_C(0x11224480),
                                                    UINT32_C(0x84422100),
                                                    UINT32_C(0x08845300),
                                                    UINT32_C(0x0019a600),
                                                    UINT32_C(0x11224c00),
                                                    UINT32_C(0x84423000),
                                                    UINT32_C(0x08956000),
                                                    UINT32_C(0x112ac000),
                                                    UINT32_C(0x22448000),
                                                    UINT32_C(0x42210000),
                                                    UINT32_C(0x84530000),
                                                    UINT32_C(0x19a60000),
                                                    UINT32_C(0x224c0000),
                                                    UINT32_C(0x42300000),
                                                    UINT32_C(0x95600000),
                                                    UINT32_C(0x2ac00000),
                                                    UINT32_C(0x44800000),
                                                    UINT32_C(0x21000000),
                                                    UINT32_C(0x53000000),
                                                    UINT32_C(0xa6000000),
                                                    UINT32_C(0x4c000000),
                                                    UINT32_C(0x30000000),
                                                    UINT32_C(0x60000000),
                                                    UINT32_C(0xc0000000),
                                                    UINT32_C(0x80000000),
                                                    0,
                                                    0,
                                                    0,
                                                    0};
static const uint32_t search_black_passed_cone[32] = {0,
                                                      0,
                                                      0,
                                                      0,
                                                      UINT32_C(0x00000001),
                                                      UINT32_C(0x00000003),
                                                      UINT32_C(0x00000006),
                                                      UINT32_C(0x0000000c),
                                                      UINT32_C(0x00000032),
                                                      UINT32_C(0x00000065),
                                                      UINT32_C(0x000000ca),
                                                      UINT32_C(0x00000084),
                                                      UINT32_C(0x00000122),
                                                      UINT32_C(0x00000354),
                                                      UINT32_C(0x000006a9),
                                                      UINT32_C(0x00000c42),
                                                      UINT32_C(0x00003244),
                                                      UINT32_C(0x00006598),
                                                      UINT32_C(0x0000ca21),
                                                      UINT32_C(0x00008442),
                                                      UINT32_C(0x00012244),
                                                      UINT32_C(0x00035488),
                                                      UINT32_C(0x0006a910),
                                                      UINT32_C(0x000c4221),
                                                      UINT32_C(0x00324488),
                                                      UINT32_C(0x00659800),
                                                      UINT32_C(0x00ca2110),
                                                      UINT32_C(0x00844221),
                                                      UINT32_C(0x01224488),
                                                      UINT32_C(0x03548800),
                                                      UINT32_C(0x06a91000),
                                                      UINT32_C(0x0c422110)};
static const uint32_t search_diagonal_neighbors[32] = {
    UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000c0), UINT32_C(0x00000080),
    UINT32_C(0x00000101), UINT32_C(0x00000303), UINT32_C(0x00000606), UINT32_C(0x00000c0c),
    UINT32_C(0x00003030), UINT32_C(0x00006060), UINT32_C(0x0000c0c0), UINT32_C(0x00008080),
    UINT32_C(0x00010100), UINT32_C(0x00030300), UINT32_C(0x00060600), UINT32_C(0x000c0c00),
    UINT32_C(0x00303000), UINT32_C(0x00606000), UINT32_C(0x00c0c000), UINT32_C(0x00808000),
    UINT32_C(0x01010000), UINT32_C(0x03030000), UINT32_C(0x06060000), UINT32_C(0x0c0c0000),
    UINT32_C(0x30300000), UINT32_C(0x60600000), UINT32_C(0xc0c00000), UINT32_C(0x80800000),
    UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0c000000)};
static const int16_t search_red_passed_bonus[32] = {0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
                                                    0,  0,  0,  0,  0,  30, 30, 30, 30, 50, 50,
                                                    50, 50, 70, 70, 70, 70, 90, 90, 90, 90};
static const int16_t search_black_passed_bonus[32] = {90, 90, 90, 90, 70, 70, 70, 70, 50, 50, 50,
                                                      50, 30, 30, 30, 30, 0,  0,  0,  0,  0,  0,
                                                      0,  0,  0,  0,  0,  0,  0,  0,  0,  0};

static int native_evaluate(Position position, uint8_t perspective) {
    uint32_t red_men = position.red & ~position.kings;
    uint32_t black_men = position.black & ~position.kings;
    uint32_t red_kings = position.red & position.kings;
    uint32_t black_kings = position.black & position.kings;
    int red_man_count = native_count_bits(red_men);
    int black_man_count = native_count_bits(black_men);
    int red_king_count = native_count_bits(red_kings);
    int black_king_count = native_count_bits(black_kings);
    int red_total = red_man_count + red_king_count;
    int black_total = black_man_count + black_king_count;
    if (red_total == 0) return perspective == RED ? -999999 : 999999;
    if (black_total == 0) return perspective == RED ? 999999 : -999999;

    int red_score = 0;
    int black_score = 0;
    uint32_t remaining = red_men;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        red_score += search_red_man_score[square];
        if ((position.red & search_red_support[square]) != 0) {
            red_score += 8;
        }
        if (search_red_passed_bonus[square] != 0 &&
            (position.black & search_red_passed_cone[square]) == 0) {
            red_score += search_red_passed_bonus[square];
        }
    }
    remaining = black_men;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        black_score += search_black_man_score[square];
        if ((position.black & search_black_support[square]) != 0) {
            black_score += 8;
        }
        if (search_black_passed_bonus[square] != 0 &&
            (position.red & search_black_passed_cone[square]) == 0) {
            black_score += search_black_passed_bonus[square];
        }
    }

    if (black_man_count > 0) {
        int back_count = native_count_bits(red_men & UINT32_C(0x0000000f));
        if (back_count >= 2) red_score += 15;
    }
    if (red_man_count > 0) {
        int back_count = native_count_bits(black_men & UINT32_C(0xf0000000));
        if (back_count >= 2) black_score += 15;
    }

    int material_difference =
        red_man_count * 100 + red_king_count * 330 - black_man_count * 100 - black_king_count * 330;
    int total_pieces = red_total + black_total;
    if (total_pieces <= 8 && material_difference != 0) {
        int simplification = (16 - total_pieces) * 6;
        if (material_difference > 0)
            red_score += simplification;
        else
            black_score += simplification;
    }

    uint32_t empty = ~occupied(position);
    remaining = red_kings;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        red_score += search_king_score[square];
        red_score += native_count_bits(search_diagonal_neighbors[square] & empty) * 4;
    }
    remaining = black_kings;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        black_score += search_king_score[square];
        black_score += native_count_bits(search_diagonal_neighbors[square] & empty) * 4;
    }

#if MAKHOS_ENDGAME_KING_VALUE != 330 || MAKHOS_ENDGAME_KING_EDGE != -12
    /*
     * Exact 4/5/6-piece WDL labels support different Thai-king endgame terms.
     * Apply them fully through seven pieces and taper back to the accepted
     * middlegame values by thirteen pieces.  Compile-time switches keep each
     * strength experiment isolated from the production-default evaluator.
     */
    if (total_pieces <= 12) {
        int blend = total_pieces <= 7 ? 6 : 13 - total_pieces;
#if MAKHOS_ENDGAME_KING_VALUE != 330
        int correction = (MAKHOS_ENDGAME_KING_VALUE - 330) * blend / 6;
        red_score += red_king_count * correction;
        black_score += black_king_count * correction;
#endif
#if MAKHOS_ENDGAME_KING_EDGE != -12
        int edge_correction = (MAKHOS_ENDGAME_KING_EDGE + 12) * blend / 6;
        red_score += native_count_bits(red_kings & UINT32_C(0xf818181f)) * edge_correction;
        black_score += native_count_bits(black_kings & UINT32_C(0xf818181f)) * edge_correction;
#endif
    }
#endif

    int score = red_score - black_score;
    return perspective == RED ? score : -score;
}

#if MAKHOS_NNUE_SEARCH_CANDIDATE && MAKHOS_NNUE_U3 && (MAKHOS_V4_S1_MEMO_BITS > 0)
static inline int native_search_nnue_cached(NativeSearchContext *context, const Position *p,
                                            uint8_t perspective, int ply, bool leaf) {
    _Static_assert(MAKHOS_NNUE_CP_CLIP <= INT16_MAX, "NNUE memo score would truncate");
    if (MAKHOS_UNLIKELY(context == NULL || (unsigned)ply > MAKHOS_SEARCH_MAX_PLY ||
                        (perspective != RED && perspective != BLACK) ||
                        p->reversible_plies >= 80)) {
        return leaf ? native_nnue_evaluate_leaf_ptr(context, p, perspective, ply)
                    : native_nnue_evaluate(context, *p, perspective, ply);
    }
    const uint16_t clock = search_clock_off(context) ? 0U : U3_CLK_BUCKET[p->reversible_plies];
    const uint16_t view = (uint16_t)((clock << 8) | perspective);
    const uint64_t board = ((uint64_t)p->black << 32) | p->red;
    const uint32_t hash = p->red * UINT32_C(0x9e3779b1) + p->black * UINT32_C(0x85ebca77) +
                          p->kings * UINT32_C(0xc2b2ae3d) + view * UINT32_C(0x27d4eb2f);
    NativeNnueMemo *entry = &context->nnue_memo[hash >> (32 - MAKHOS_V4_S1_MEMO_BITS)];
    const bool hit =
        ((entry->board ^ board) | (entry->kings ^ p->kings) | (unsigned)(entry->view ^ view)) == 0U;
    if (hit && !MAKHOS_NNUE_PARITY_GUARD) return entry->score;
    const int score = leaf ? native_nnue_evaluate_leaf_ptr(context, p, perspective, ply)
                           : native_nnue_evaluate(context, *p, perspective, ply);
    if (MAKHOS_UNLIKELY(context->allocation_failed)) return score;
#if MAKHOS_NNUE_PARITY_GUARD
    if (hit && entry->score != score) {
        set_error("NNUE memo differs from uncached evaluation");
        context->allocation_failed = true;
        context->stopped = true;
        return 0;
    }
#endif
    *entry = (NativeNnueMemo){board, p->kings, view, (int16_t)score};
    return score;
}
#endif

static int native_search_evaluate(NativeSearchContext *context, Position position,
                                  uint8_t perspective, int ply) {
#if MAKHOS_NNUE_SEARCH_CANDIDATE
#if MAKHOS_NNUE_U3 && (MAKHOS_V4_S1_MEMO_BITS > 0)
    return native_search_nnue_cached(context, &position, perspective, ply, false);
#else
    int raw = native_nnue_evaluate(context, position, perspective, ply);
    return raw;
#endif
#else
    (void)context;
    (void)ply;
    return native_evaluate(position, perspective);
#endif
}

static inline int native_search_evaluate_ptr(NativeSearchContext *context, const Position *position,
                                             uint8_t perspective, int ply) {
    return native_search_evaluate(context, *position, perspective, ply);
}

static inline int native_search_evaluate_leaf_ptr(NativeSearchContext *context,
                                                  const Position *position, uint8_t perspective,
                                                  int ply) {
#if MAKHOS_NNUE_SEARCH_CANDIDATE
#if MAKHOS_NNUE_U3 && (MAKHOS_V4_S1_MEMO_BITS > 0)
    return native_search_nnue_cached(context, position, perspective, ply, true);
#else
    int raw = native_nnue_evaluate_leaf_ptr(context, position, perspective, ply);
    return raw;
#endif
#else
    (void)context;
    (void)ply;
    return native_evaluate(*position, perspective);
#endif
}

static bool native_search_prepare_child(NativeSearchContext *context, Position child,
                                        int child_ply) {
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    return native_nnue_prepare_child(context, child, child_ply);
#else
    (void)context;
    (void)child;
    (void)child_ply;
    return true;
#endif
}

static bool native_search_refresh_root(NativeSearchContext *context, Position root) {
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    return native_nnue_refresh_root(context, root);
#else
    (void)context;
    (void)root;
    return true;
#endif
}
