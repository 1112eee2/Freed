/* NNUE feature indices, pair edges and dual-perspective deltas. */

enum {
    MAKHOS_NNUE_INPUT_DIMENSIONS = 921,
    MAKHOS_NNUE_MAX_ACTIVE = 48,
    MAKHOS_NNUE_CLOCK_OFFSET = 128,
    MAKHOS_NNUE_PAIR_OFFSET = 137,
    MAKHOS_NNUE_CP_CLIP = 2000
};

static const uint8_t U3_PAIR_A[49] = {0,  0,  1,  1,  2,  2,  3,  4,  5,  5,  6,  6,  7,
                                      7,  8,  8,  9,  9,  10, 10, 11, 12, 13, 13, 14, 14,
                                      15, 15, 16, 16, 17, 17, 18, 18, 19, 20, 21, 21, 22,
                                      22, 23, 23, 24, 24, 25, 25, 26, 26, 27};
static const uint8_t U3_PAIR_B[49] = {4,  5,  5,  6,  6,  7,  7,  8,  8,  9,  9,  10, 10,
                                      11, 12, 13, 13, 14, 14, 15, 15, 16, 16, 17, 17, 18,
                                      18, 19, 20, 21, 21, 22, 22, 23, 23, 24, 24, 25, 25,
                                      26, 26, 27, 28, 29, 29, 30, 30, 31, 31};
static const uint8_t U3_CSQ_EDGE_COUNT[32] = {2, 2, 2, 1, 2, 4, 4, 4, 4, 4, 4, 2, 2, 4, 4, 4,
                                              4, 4, 4, 2, 2, 4, 4, 4, 4, 4, 4, 2, 1, 2, 2, 2};
static const uint8_t U3_CSQ_EDGES[32][4] = {
    {0, 1, 0, 0},     {2, 3, 0, 0},     {4, 5, 0, 0},     {6, 0, 0, 0},     {0, 7, 0, 0},
    {1, 2, 8, 9},     {3, 4, 10, 11},   {5, 6, 12, 13},   {7, 8, 14, 15},   {9, 10, 16, 17},
    {11, 12, 18, 19}, {13, 20, 0, 0},   {14, 21, 0, 0},   {15, 16, 22, 23}, {17, 18, 24, 25},
    {19, 20, 26, 27}, {21, 22, 28, 29}, {23, 24, 30, 31}, {25, 26, 32, 33}, {27, 34, 0, 0},
    {28, 35, 0, 0},   {29, 30, 36, 37}, {31, 32, 38, 39}, {33, 34, 40, 41}, {35, 36, 42, 43},
    {37, 38, 44, 45}, {39, 40, 46, 47}, {41, 48, 0, 0},   {42, 0, 0, 0},    {43, 44, 0, 0},
    {45, 46, 0, 0},   {47, 48, 0, 0}};

static const uint64_t U3_SQ_EDGE_MASK[32] = {
    UINT64_C(0x0000000000003), UINT64_C(0x000000000000C), UINT64_C(0x0000000000030),
    UINT64_C(0x0000000000040), UINT64_C(0x0000000000081), UINT64_C(0x0000000000306),
    UINT64_C(0x0000000000C18), UINT64_C(0x0000000003060), UINT64_C(0x000000000C180),
    UINT64_C(0x0000000030600), UINT64_C(0x00000000C1800), UINT64_C(0x0000000102000),
    UINT64_C(0x0000000204000), UINT64_C(0x0000000C18000), UINT64_C(0x0000003060000),
    UINT64_C(0x000000C180000), UINT64_C(0x0000030600000), UINT64_C(0x00000C1800000),
    UINT64_C(0x0000306000000), UINT64_C(0x0000408000000), UINT64_C(0x0000810000000),
    UINT64_C(0x0003060000000), UINT64_C(0x000C180000000), UINT64_C(0x0030600000000),
    UINT64_C(0x00C1800000000), UINT64_C(0x0306000000000), UINT64_C(0x0C18000000000),
    UINT64_C(0x1020000000000), UINT64_C(0x0040000000000), UINT64_C(0x0180000000000),
    UINT64_C(0x0600000000000), UINT64_C(0x1800000000000)};

static inline uint16_t u3_black_cat(Position position, int square) {
    uint32_t bit = UINT32_C(1) << square;
    uint16_t is_red = (position.red & bit) != 0U ? 2U : 0U;
    uint16_t is_king = (position.kings & bit) != 0U ? 1U : 0U;
    return (uint16_t)(is_red | is_king);
}

static const uint8_t U3_CLK_BUCKET[80] = {
    0U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U,
    3U, 3U, 3U, 3U, 3U, 3U, 3U, 3U, 3U, 3U, 4U, 4U, 4U, 4U, 4U, 4U, 4U, 4U, 4U, 4U,
    5U, 5U, 5U, 5U, 5U, 5U, 5U, 5U, 5U, 5U, 6U, 6U, 6U, 6U, 6U, 6U, 6U, 6U, 6U, 6U,
    7U, 7U, 7U, 7U, 7U, 7U, 7U, 7U, 7U, 7U, 8U, 8U, 8U, 8U, 8U, 8U, 8U, 8U, 8U, 8U};

static const uint8_t U3_EDGE_IDX_4[28] = {0U,  2U,  4U,  6U,  7U,  9U,  11U, 13U, 14U, 16U,
                                          18U, 20U, 21U, 23U, 25U, 27U, 28U, 30U, 32U, 34U,
                                          35U, 37U, 39U, 41U, 42U, 44U, 46U, 48U};
static const uint8_t U3_EDGE_IDX_5[28] = {1U,   3U,   5U,   255U, 255U, 255U, 255U, 255U, 15U, 17U,
                                          19U,  255U, 255U, 255U, 255U, 255U, 29U,  31U,  33U, 255U,
                                          255U, 255U, 255U, 255U, 43U,  45U,  47U,  255U};
static const uint8_t U3_EDGE_IDX_3[24] = {255U, 255U, 255U, 255U, 255U, 8U,  10U, 12U,
                                          255U, 255U, 255U, 255U, 255U, 22U, 24U, 26U,
                                          255U, 255U, 255U, 255U, 255U, 36U, 38U, 40U};

static inline uint16_t u3_black_cat_ptr(const Position *position, int square) {
    uint32_t bit = UINT32_C(1) << square;
    uint16_t is_red = (position->red & bit) != 0U ? 2U : 0U;
    uint16_t is_king = (position->kings & bit) != 0U ? 1U : 0U;
    return (uint16_t)(is_red | is_king);
}

#if defined(MAKHOS_SPEEDPACK_V4_NNUE) && MAKHOS_SPEEDPACK_V4_NNUE
typedef struct {
    uint16_t rem_r[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t rem_b[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t add_r[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t add_b[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t rc_base;
    uint32_t rc;
    uint32_t ac_base;
    uint32_t ac;
    uint32_t child_occ;
} U3DualDelta;

static MAKHOS_COLD MAKHOS_NOINLINE void
u3_emit_both_v4(uint32_t both_m, uint32_t p_red, uint32_t p_kings, uint32_t c_red, uint32_t c_kings,
                int shift, const uint8_t *etable, U3DualDelta *MAKHOS_RESTRICT d,
                uint32_t *MAKHOS_RESTRICT rc_io, uint32_t *MAKHOS_RESTRICT ac_io) {
    uint32_t rc = *rc_io;
    uint32_t ac = *ac_io;
    do {
        const int pa = pop_lsb(&both_m);
        const int pb = pa + shift;
        const uint16_t oca = (uint16_t)((((p_red >> pa) & 1U) << 1U) | ((p_kings >> pa) & 1U));
        const uint16_t ocb = (uint16_t)((((p_red >> pb) & 1U) << 1U) | ((p_kings >> pb) & 1U));
        const uint16_t nca = (uint16_t)((((c_red >> pa) & 1U) << 1U) | ((c_kings >> pa) & 1U));
        const uint16_t ncb = (uint16_t)((((c_red >> pb) & 1U) << 1U) | ((c_kings >> pb) & 1U));
        if (oca != nca || ocb != ncb) {
            const uint32_t e = (uint32_t)etable[pa];
            const uint32_t b_base = MAKHOS_NNUE_PAIR_OFFSET + e * 16U;
            const uint32_t r_base = MAKHOS_NNUE_PAIR_OFFSET + (48U - e) * 16U;
            d->rem_b[rc] = (uint16_t)(b_base + oca * 4U + ocb);
            d->rem_r[rc] = (uint16_t)(r_base + (ocb ^ 2U) * 4U + (oca ^ 2U));
            ++rc;
            d->add_b[ac] = (uint16_t)(b_base + nca * 4U + ncb);
            d->add_r[ac] = (uint16_t)(r_base + (ncb ^ 2U) * 4U + (nca ^ 2U));
            ++ac;
        }
    } while (both_m != 0U);
    *rc_io = rc;
    *ac_io = ac;
}

#if defined(__clang__) || defined(__GNUC__)
static __attribute__((always_inline)) inline void
#else
static inline void
#endif
u3_emit_dir_v4(uint32_t parent_occ, uint32_t child_occ, uint32_t changed, uint32_t p_red,
               uint32_t p_kings, uint32_t c_red, uint32_t c_kings, int shift, uint32_t mask,
               const uint8_t *etable, U3DualDelta *MAKHOS_RESTRICT d,
               uint32_t *MAKHOS_RESTRICT rc_io, uint32_t *MAKHOS_RESTRICT ac_io) {
    const uint32_t pp = (parent_occ & (parent_occ >> shift)) & mask;
    const uint32_t cp = (child_occ & (child_occ >> shift)) & mask;
    uint32_t rc = *rc_io;
    uint32_t ac = *ac_io;
    uint32_t rem_m = pp & ~cp;
    while (rem_m != 0U) {
        const int pa = pop_lsb(&rem_m);
        const int pb = pa + shift;
        const uint32_t e = (uint32_t)etable[pa];
        const uint16_t oca = (uint16_t)((((p_red >> pa) & 1U) << 1U) | ((p_kings >> pa) & 1U));
        const uint16_t ocb = (uint16_t)((((p_red >> pb) & 1U) << 1U) | ((p_kings >> pb) & 1U));
        d->rem_b[rc] = (uint16_t)(MAKHOS_NNUE_PAIR_OFFSET + e * 16U + oca * 4U + ocb);
        d->rem_r[rc] =
            (uint16_t)(MAKHOS_NNUE_PAIR_OFFSET + (48U - e) * 16U + (ocb ^ 2U) * 4U + (oca ^ 2U));
        ++rc;
    }
    uint32_t add_m = cp & ~pp;
    while (add_m != 0U) {
        const int pa = pop_lsb(&add_m);
        const int pb = pa + shift;
        const uint32_t e = (uint32_t)etable[pa];
        const uint16_t nca = (uint16_t)((((c_red >> pa) & 1U) << 1U) | ((c_kings >> pa) & 1U));
        const uint16_t ncb = (uint16_t)((((c_red >> pb) & 1U) << 1U) | ((c_kings >> pb) & 1U));
        d->add_b[ac] = (uint16_t)(MAKHOS_NNUE_PAIR_OFFSET + e * 16U + nca * 4U + ncb);
        d->add_r[ac] =
            (uint16_t)(MAKHOS_NNUE_PAIR_OFFSET + (48U - e) * 16U + (ncb ^ 2U) * 4U + (nca ^ 2U));
        ++ac;
    }
    const uint32_t both_m = (pp & cp) & (changed | (changed >> shift));
    if (MAKHOS_UNLIKELY(both_m != 0U)) {
        u3_emit_both_v4(both_m, p_red, p_kings, c_red, c_kings, shift, etable, d, &rc, &ac);
    }
    *rc_io = rc;
    *ac_io = ac;
}

static void u3_compute_dual_delta_v4(const Position *MAKHOS_RESTRICT parent,
                                     const Position *MAKHOS_RESTRICT child,
                                     U3DualDelta *MAKHOS_RESTRICT d, bool pin_clock_zero) {
    const uint32_t p_red = parent->red;
    const uint32_t p_kings = parent->kings;
    const uint32_t c_red = child->red;
    const uint32_t c_kings = child->kings;
    const uint32_t parent_occ = p_red | parent->black;
    const uint32_t child_occ = c_red | child->black;
    d->child_occ = child_occ;
    const uint32_t changed = (p_red ^ c_red) | (parent->black ^ child->black) | (p_kings ^ c_kings);
    uint32_t rc = 0U;
    uint32_t ac = 0U;
    uint32_t ch = changed;
    while (ch != 0U) {
        const int sq = pop_lsb(&ch);
        const uint32_t bit = UINT32_C(1) << sq;
        if ((parent_occ & bit) != 0U) {
            const uint16_t bc = (uint16_t)((((p_red >> sq) & 1U) << 1U) | ((p_kings >> sq) & 1U));
            d->rem_b[rc] = (uint16_t)(bc * 32U + (uint16_t)sq);
            d->rem_r[rc] = (uint16_t)((bc ^ 2U) * 32U + (uint16_t)(31 - sq));
            ++rc;
        }
        if ((child_occ & bit) != 0U) {
            const uint16_t bc = (uint16_t)((((c_red >> sq) & 1U) << 1U) | ((c_kings >> sq) & 1U));
            d->add_b[ac] = (uint16_t)(bc * 32U + (uint16_t)sq);
            d->add_r[ac] = (uint16_t)((bc ^ 2U) * 32U + (uint16_t)(31 - sq));
            ++ac;
        }
    }
    if (!pin_clock_zero) {
        const uint16_t parent_bucket = U3_CLK_BUCKET[parent->reversible_plies];
        const uint16_t child_bucket = U3_CLK_BUCKET[child->reversible_plies];
        if (parent_bucket != child_bucket) {
            const uint16_t rclk = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + parent_bucket);
            const uint16_t aclk = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + child_bucket);
            d->rem_b[rc] = rclk;
            d->rem_r[rc] = rclk;
            ++rc;
            d->add_b[ac] = aclk;
            d->add_r[ac] = aclk;
            ++ac;
        }
    }
    d->rc_base = rc;
    d->ac_base = ac;
    if (changed != 0U) {
        u3_emit_dir_v4(parent_occ, child_occ, changed, p_red, p_kings, c_red, c_kings, 4,
                       UINT32_C(0x0FFFFFFF), U3_EDGE_IDX_4, d, &rc, &ac);
        u3_emit_dir_v4(parent_occ, child_occ, changed, p_red, p_kings, c_red, c_kings, 5,
                       UINT32_C(0x07070707), U3_EDGE_IDX_5, d, &rc, &ac);
        u3_emit_dir_v4(parent_occ, child_occ, changed, p_red, p_kings, c_red, c_kings, 3,
                       UINT32_C(0x00E0E0E0), U3_EDGE_IDX_3, d, &rc, &ac);
    }
    d->rc = rc;
    d->ac = ac;
}
#endif

static inline void
u3_emit_edge_delta(const Position *MAKHOS_RESTRICT parent, const Position *MAKHOS_RESTRICT child,
                   uint32_t parent_occ, uint32_t child_occ, int pa, int pb, uint32_t e,
                   uint16_t *MAKHOS_RESTRICT rem_r, uint16_t *MAKHOS_RESTRICT rem_b,
                   uint32_t *MAKHOS_RESTRICT rc_io, uint16_t *MAKHOS_RESTRICT add_r,
                   uint16_t *MAKHOS_RESTRICT add_b, uint32_t *MAKHOS_RESTRICT ac_io) {
    uint32_t ba = UINT32_C(1) << pa;
    uint32_t bb = UINT32_C(1) << pb;
    bool had_old = ((parent_occ & ba) != 0U) && ((parent_occ & bb) != 0U);
    bool has_new = ((child_occ & ba) != 0U) && ((child_occ & bb) != 0U);
    uint16_t oca = 0U, ocb = 0U, nca = 0U, ncb = 0U;
    if (had_old) {
        oca = u3_black_cat_ptr(parent, pa);
        ocb = u3_black_cat_ptr(parent, pb);
    }
    if (has_new) {
        nca = u3_black_cat_ptr(child, pa);
        ncb = u3_black_cat_ptr(child, pb);
    }
    if (had_old && has_new && oca == nca && ocb == ncb) return;
    uint32_t b_base = MAKHOS_NNUE_PAIR_OFFSET + e * 16U;
    uint32_t r_base = MAKHOS_NNUE_PAIR_OFFSET + (48U - e) * 16U;
    if (had_old) {
        uint32_t rc = *rc_io;
        rem_b[rc] = (uint16_t)(b_base + oca * 4U + ocb);
        rem_r[rc] = (uint16_t)(r_base + (ocb ^ 2U) * 4U + (oca ^ 2U));
        *rc_io = rc + 1U;
    }
    if (has_new) {
        uint32_t ac = *ac_io;
        add_b[ac] = (uint16_t)(b_base + nca * 4U + ncb);
        add_r[ac] = (uint16_t)(r_base + (ncb ^ 2U) * 4U + (nca ^ 2U));
        *ac_io = ac + 1U;
    }
}

static inline void
u3_compute_dual_delta(const Position *MAKHOS_RESTRICT parent, const Position *MAKHOS_RESTRICT child,
                      uint16_t rem_r[MAKHOS_NNUE_MAX_ACTIVE],
                      uint16_t rem_b[MAKHOS_NNUE_MAX_ACTIVE], uint32_t *MAKHOS_RESTRICT rc_out,
                      uint16_t add_r[MAKHOS_NNUE_MAX_ACTIVE],
                      uint16_t add_b[MAKHOS_NNUE_MAX_ACTIVE], uint32_t *MAKHOS_RESTRICT ac_out,
                      uint32_t *MAKHOS_RESTRICT child_occ_out, bool pin_clock_zero) {
    uint32_t parent_occ = parent->red | parent->black;
    uint32_t child_occ = child->red | child->black;
    *child_occ_out = child_occ;
    uint32_t changed = (parent->red ^ child->red) | (parent->black ^ child->black) |
                       (parent->kings ^ child->kings);
    uint32_t rc = 0U;
    uint32_t ac = 0U;
    uint32_t ch = changed;
    while (ch != 0U) {
        int sq = pop_lsb(&ch);
        uint32_t bit = UINT32_C(1) << sq;
        if ((parent_occ & bit) != 0U) {
            uint16_t bc = u3_black_cat_ptr(parent, sq);
            rem_b[rc] = (uint16_t)(bc * 32U + (uint16_t)sq);
            rem_r[rc] = (uint16_t)((bc ^ 2U) * 32U + (uint16_t)(31 - sq));
            ++rc;
        }
        if ((child_occ & bit) != 0U) {
            uint16_t bc = u3_black_cat_ptr(child, sq);
            add_b[ac] = (uint16_t)(bc * 32U + (uint16_t)sq);
            add_r[ac] = (uint16_t)((bc ^ 2U) * 32U + (uint16_t)(31 - sq));
            ++ac;
        }
    }
    if (!pin_clock_zero) {
        uint16_t parent_bucket = U3_CLK_BUCKET[parent->reversible_plies];
        uint16_t child_bucket = U3_CLK_BUCKET[child->reversible_plies];
        if (parent_bucket != child_bucket) {
            uint16_t rclk = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + parent_bucket);
            uint16_t aclk = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + child_bucket);
            rem_b[rc] = rclk;
            rem_r[rc] = rclk;
            ++rc;
            add_b[ac] = aclk;
            add_r[ac] = aclk;
            ++ac;
        }
    }
    if (changed != 0U) {
        uint32_t m4 = (changed | (changed >> 4)) & UINT32_C(0x0FFFFFFF) &
                      ((parent_occ & (parent_occ >> 4)) | (child_occ & (child_occ >> 4)));
        while (m4 != 0U) {
            int pa = pop_lsb(&m4);
            u3_emit_edge_delta(parent, child, parent_occ, child_occ, pa, pa + 4,
                               (uint32_t)U3_EDGE_IDX_4[pa], rem_r, rem_b, &rc, add_r, add_b, &ac);
        }
        uint32_t m5 = (changed | (changed >> 5)) & UINT32_C(0x07070707) &
                      ((parent_occ & (parent_occ >> 5)) | (child_occ & (child_occ >> 5)));
        while (m5 != 0U) {
            int pa = pop_lsb(&m5);
            u3_emit_edge_delta(parent, child, parent_occ, child_occ, pa, pa + 5,
                               (uint32_t)U3_EDGE_IDX_5[pa], rem_r, rem_b, &rc, add_r, add_b, &ac);
        }
        uint32_t m3 = (changed | (changed >> 3)) & UINT32_C(0x00E0E0E0) &
                      ((parent_occ & (parent_occ >> 3)) | (child_occ & (child_occ >> 3)));
        while (m3 != 0U) {
            int pa = pop_lsb(&m3);
            u3_emit_edge_delta(parent, child, parent_occ, child_occ, pa, pa + 3,
                               (uint32_t)U3_EDGE_IDX_3[pa], rem_r, rem_b, &rc, add_r, add_b, &ac);
        }
    }
    *rc_out = rc;
    *ac_out = ac;
}

static inline uint32_t u3_pop_lsb64(uint64_t *mask) {
    uint32_t bit = (uint32_t)__builtin_ctzll(*mask);
    *mask &= *mask - UINT64_C(1);
    return bit;
}

static inline uint16_t native_nnue_piece_category(Position position, int square,
                                                  uint8_t perspective) {
    uint32_t bit = UINT32_C(1) << square;
    bool red_piece = (position.red & bit) != 0U;
    bool own_piece = perspective == RED ? red_piece : !red_piece;
    bool king = (position.kings & bit) != 0U;
    if (own_piece) {
        return king ? 1U : 0U;
    }
    return king ? 3U : 2U;
}

static uint16_t native_nnue_piece_feature(Position position, int square, uint8_t perspective) {
    uint32_t bit = UINT32_C(1) << square;
    bool red_piece = (position.red & bit) != 0U;
    bool own_piece = perspective == RED ? red_piece : !red_piece;
    bool king = (position.kings & bit) != 0U;
    uint16_t category;
    if (own_piece) {
        category = king ? 1U : 0U;
    } else {
        category = king ? 3U : 2U;
    }
    uint16_t canonical = perspective == BLACK ? (uint16_t)square : (uint16_t)(31 - square);
    return (uint16_t)(category * 32U + canonical);
}

static inline bool search_clock_off(const NativeSearchContext *context);

static bool native_nnue_features(Position position, uint8_t perspective,
                                 uint16_t output[MAKHOS_NNUE_MAX_ACTIVE], uint32_t *count,
                                 bool pin_clock_zero) {
    if (output == NULL || count == NULL || (perspective != RED && perspective != BLACK) ||
        (!pin_clock_zero && position.reversible_plies >= 80)) {
        set_error("NNUE position cannot be encoded");
        return false;
    }
    uint32_t occupied_bits = position.red | position.black;
    uint32_t used = 0U;
    uint8_t ccat[32];
    memset(ccat, 0, sizeof(ccat));
    for (int square = 0; square < 32; ++square) {
        if ((occupied_bits & (UINT32_C(1) << square)) == 0U) continue;
        if (used >= 16U) {
            set_error("NNUE active feature count exceeds u3 contract");
            return false;
        }
        uint16_t feat = native_nnue_piece_feature(position, square, perspective);
        output[used++] = feat;
        ccat[feat & 31U] = (uint8_t)((feat >> 5U) + 1U);
    }
    uint16_t bucket = pin_clock_zero ? 0U
                                     : (position.reversible_plies == 0
                                            ? 0U
                                            : (uint16_t)(1U + position.reversible_plies / 10U));
    output[used++] = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + bucket);
    for (uint32_t e = 0U; e < 49U; ++e) {
        uint8_t ca = ccat[U3_PAIR_A[e]];
        uint8_t cb = ccat[U3_PAIR_B[e]];
        if (ca != 0U && cb != 0U) {
            if (used >= MAKHOS_NNUE_MAX_ACTIVE) {
                set_error("NNUE active pair count exceeds u3 contract");
                return false;
            }
            output[used++] = (uint16_t)(MAKHOS_NNUE_PAIR_OFFSET + e * 16U +
                                        (uint32_t)(ca - 1U) * 4U + (uint32_t)(cb - 1U));
        }
    }
    *count = used;
    return true;
}
