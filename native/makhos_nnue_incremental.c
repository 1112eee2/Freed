#include <stdatomic.h>

#include "makhos_nnue_scalar.c"

#if MAKHOS_SPEEDPACK_V3
#include <stddef.h>
#if defined(_WIN32)
#include <malloc.h>
#endif
static void *makhos_nnue_alloc_aligned64(size_t size) {
#if defined(_WIN32)
    return _aligned_malloc(size, 64U);
#elif defined(__APPLE__) || (defined(_POSIX_C_SOURCE) && (_POSIX_C_SOURCE >= 200112L))
    void *ptr = NULL;
    if (posix_memalign(&ptr, 64U, size) != 0) return NULL;
    return ptr;
#else
    size_t aligned_size = (size + 63U) & ~(size_t)63U;
    if (aligned_size == 0U) aligned_size = 64U;
    return aligned_alloc(64U, aligned_size);
#endif
}

static void makhos_nnue_free_aligned64(void *ptr) {
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    free(ptr);
#endif
}
#endif

enum { RED_PERSPECTIVE = 1, BLACK_PERSPECTIVE = 2, ACTIVE_WORDS = (INPUT_DIMENSIONS + 63) / 64 };

#ifndef MAKHOS_SPEEDPACK_V4_NNUE
#if MAKHOS_NNUE_V9 && MAKHOS_SPEEDPACK_V3B && MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2
#define MAKHOS_SPEEDPACK_V4_NNUE 1
#else
#define MAKHOS_SPEEDPACK_V4_NNUE 0
#endif
#endif

static const uint64_t INCREMENTAL_MODEL_MAGIC = UINT64_C(0x4D4B4E4E5545494D);
static const uint64_t INCREMENTAL_ACCUMULATOR_MAGIC = UINT64_C(0x4D4B4E4E55454143);
static atomic_uint_fast64_t next_model_instance = 1;

#if MAKHOS_SPEEDPACK_V4_NNUE
static inline uint32_t v4_scan_base_end(const uint16_t *idx, uint32_t count) {
    uint32_t end = 0U;
    while (end < count && idx[end] < PSQT_DIMS)
        ++end;
    return end;
}

/* Compact L2-resident SpeedPackV4-NNUE model (zero duplicated cold weights, zero LUT indirection).
 * B=8: 508.0 KB total (fits 100% inside 512 KB L2); B=12: 563.3 KB total. */
typedef struct {
    _Alignas(64) int16_t base_weights[PSQT_DIMS][FEATURE_WIDTH];
    _Alignas(64) int8_t pair_weights[INPUT_DIMENSIONS - PSQT_DIMS][FEATURE_WIDTH];
    _Alignas(64) int16_t feature_bias[FEATURE_WIDTH];
    _Alignas(64) int32_t psqt_weights[PSQT_DIMS][OUTPUT_BUCKETS];
    _Alignas(64) int8_t hidden_weights_t[OUTPUT_BUCKETS][HIDDEN_INPUT_WIDTH / 4U][HIDDEN_WIDTH][4U];
    _Alignas(64) int32_t hidden_bias[OUTPUT_BUCKETS][HIDDEN_WIDTH];
    _Alignas(64) int8_t l2_weights_t[OUTPUT_BUCKETS][HIDDEN1_DUAL_WIDTH / 4U][HIDDEN2_WIDTH][4U];
    _Alignas(64) int32_t l2_bias[OUTPUT_BUCKETS][HIDDEN2_WIDTH];
    _Alignas(64) int8_t output_weights_perm[OUTPUT_BUCKETS][OUTPUT_INPUT_WIDTH];
    _Alignas(64) int32_t output_bias[OUTPUT_BUCKETS];
    uint64_t magic;
    uint64_t instance;
    MakhosNnueScalar *cold_scalar;
} MakhosNnueIncrementalModel;

#define MAKHOS_INC_SCALAR(m) ((m)->cold_scalar)

_Static_assert(FEATURE_WIDTH == MAKHOS_NNUE_FEATURE_WIDTH,
               "FEATURE_WIDTH must match MAKHOS_NNUE_FEATURE_WIDTH");
_Static_assert(offsetof(MakhosNnueIncrementalModel, base_weights) % 64U == 0U,
               "base_weights must be 64B aligned");
_Static_assert(offsetof(MakhosNnueIncrementalModel, pair_weights) % 64U == 0U,
               "pair_weights must be 64B aligned");
_Static_assert(offsetof(MakhosNnueIncrementalModel, hidden_weights_t) % 64U == 0U,
               "hidden_weights_t must be 64B aligned");
_Static_assert(offsetof(MakhosNnueIncrementalModel, l2_weights_t) % 64U == 0U,
               "l2_weights_t must be 64B aligned");
_Static_assert(offsetof(MakhosNnueIncrementalModel, output_weights_perm) % 64U == 0U,
               "output_weights_perm must be 64B aligned");
_Static_assert(FEATURE_WIDTH != 384 || OUTPUT_BUCKETS != 8 ||
                   sizeof(MakhosNnueIncrementalModel) <= 524288U,
               "SpeedPackV4-NNUE B=8 model struct must fit <= 512 KB L2");
_Static_assert(FEATURE_WIDTH != 384 || OUTPUT_BUCKETS != 12 ||
                   sizeof(MakhosNnueIncrementalModel) <= 581632U,
               "SpeedPackV4-NNUE B=12 model struct must strip dead cold duplicates");
#else
typedef struct {
    uint64_t magic;
    uint64_t instance;
#if MAKHOS_SPEEDPACK_V3
    _Alignas(64) MakhosNnueScalar scalar;
#if MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2
    _Alignas(64) int8_t hidden_weights_t[OUTPUT_BUCKETS][HIDDEN_INPUT_WIDTH / 4U][HIDDEN_WIDTH][4U];
#if MAKHOS_SPEEDPACK_V3B
#if MAKHOS_NNUE_V5
    _Alignas(64) int8_t l2_weights_perm[OUTPUT_BUCKETS][HIDDEN2_WIDTH][HIDDEN1_DUAL_WIDTH];
#endif
    _Alignas(64) int8_t output_weights_perm[OUTPUT_BUCKETS][OUTPUT_INPUT_WIDTH];
#endif
#endif
#else
    MakhosNnueScalar scalar;
#if MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2
    int8_t hidden_weights_t[OUTPUT_BUCKETS][HIDDEN_INPUT_WIDTH / 4U][HIDDEN_WIDTH][4U];
#endif
#endif
} MakhosNnueIncrementalModel;

#define MAKHOS_INC_SCALAR(m) (&(m)->scalar)

#if MAKHOS_SPEEDPACK_V3
_Static_assert(FEATURE_WIDTH == MAKHOS_NNUE_FEATURE_WIDTH,
               "FEATURE_WIDTH must match MAKHOS_NNUE_FEATURE_WIDTH");
_Static_assert(offsetof(MakhosNnueIncrementalModel, scalar) % 64U == 0U,
               "scalar weights must be 64B aligned");
#if MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2
_Static_assert(offsetof(MakhosNnueIncrementalModel, hidden_weights_t) % 64U == 0U,
               "hidden_weights_t must be 64B aligned");
#if MAKHOS_SPEEDPACK_V3B
#if MAKHOS_NNUE_V5
_Static_assert(offsetof(MakhosNnueIncrementalModel, l2_weights_perm) % 64U == 0U,
               "l2_weights_perm must be 64B aligned");
#endif
_Static_assert(offsetof(MakhosNnueIncrementalModel, output_weights_perm) % 64U == 0U,
               "output_weights_perm must be 64B aligned");
#endif
#endif
#endif
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */

#if MAKHOS_SPEEDPACK_V3B && MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2 &&                             \
    (MAKHOS_NNUE_FEATURE_WIDTH >= 256) && (MAKHOS_NNUE_FEATURE_WIDTH <= 512) &&                    \
    ((MAKHOS_NNUE_FEATURE_WIDTH % 64) == 0)
static inline uint64_t makhos_nnue_xorshift64(uint64_t *state) {
    uint64_t x = *state;
    x ^= x << 13U;
    x ^= x >> 7U;
    x ^= x << 17U;
    *state = x;
    return x;
}

static uint32_t makhos_nnue_probe_features(uint32_t red, uint32_t black, uint32_t kings,
                                           uint32_t rev_plies, int perspective,
                                           uint16_t out[MAX_ACTIVE_FEATURES]) {
    uint32_t occ = red | black;
    uint32_t used = 0U;
#if MAKHOS_NNUE_U3
    static const uint8_t PAIR_A[49] = {0,  0,  1,  1,  2,  2,  3,  4,  5,  5,  6,  6,  7,
                                       7,  8,  8,  9,  9,  10, 10, 11, 12, 13, 13, 14, 14,
                                       15, 15, 16, 16, 17, 17, 18, 18, 19, 20, 21, 21, 22,
                                       22, 23, 23, 24, 24, 25, 25, 26, 26, 27};
    static const uint8_t PAIR_B[49] = {4,  5,  5,  6,  6,  7,  7,  8,  8,  9,  9,  10, 10,
                                       11, 12, 13, 13, 14, 14, 15, 15, 16, 16, 17, 17, 18,
                                       18, 19, 20, 21, 21, 22, 22, 23, 23, 24, 24, 25, 25,
                                       26, 26, 27, 28, 29, 29, 30, 30, 31, 31};
    uint8_t ccat[32];
    memset(ccat, 0, sizeof(ccat));
#endif
    for (uint32_t sq = 0U; sq < 32U; ++sq) {
        uint32_t bit = UINT32_C(1) << sq;
        if ((occ & bit) == 0U) continue;
        uint32_t is_red = (red & bit) != 0U ? 1U : 0U;
        uint32_t own = perspective == RED_PERSPECTIVE ? is_red : (is_red ^ 1U);
        uint32_t king = (kings & bit) != 0U ? 1U : 0U;
        uint32_t cat = own ? king : (2U | king);
        uint32_t csq = perspective == BLACK_PERSPECTIVE ? sq : (31U - sq);
        out[used++] = (uint16_t)(cat * 32U + csq);
#if MAKHOS_NNUE_U3
        ccat[csq] = (uint8_t)(cat + 1U);
#endif
    }
    uint32_t clk = rev_plies == 0U ? 0U : (1U + rev_plies / 10U);
    out[used++] = (uint16_t)(128U + clk);
#if MAKHOS_NNUE_U3
    for (uint32_t e = 0U; e < 49U; ++e) {
        uint8_t ca = ccat[PAIR_A[e]];
        uint8_t cb = ccat[PAIR_B[e]];
        if (ca != 0U && cb != 0U && used < MAX_ACTIVE_FEATURES) {
            out[used++] =
                (uint16_t)(137U + e * 16U + (uint32_t)(ca - 1U) * 4U + (uint32_t)(cb - 1U));
        }
    }
#endif
    return used;
}

static void makhos_nnue_permute_coact_u2(MakhosNnueScalar *scalar) {
    enum { PROBE_SAMPLES = 1024, PROBE_WORDS = PROBE_SAMPLES / 64 };
    static const int8_t DR[4] = {1, 1, -1, -1};
    static const int8_t DC[4] = {-1, 1, -1, 1};
    int8_t step_sq[32][4];
    for (int sq = 0; sq < 32; ++sq) {
        int row = sq >> 2;
        int col = (sq & 3) * 2 + ((row & 1) == 0 ? 1 : 0);
        for (int d = 0; d < 4; ++d) {
            int nr = row + DR[d];
            int nc = col + DC[d];
            if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && ((nr + nc) & 1) == 1) {
                step_sq[sq][d] = (int8_t)((nr << 2) | (nc >> 1));
            } else {
                step_sq[sq][d] = -1;
            }
        }
    }

    uint64_t act_bits[PAIR_WIDTH][PROBE_WORDS];
    memset(act_bits, 0, sizeof(act_bits));
    uint64_t rng = UINT64_C(0x9E3779B97F4A7C15);
    uint32_t sample_idx = 0U;

    for (uint32_t game = 0U; game < 80U && sample_idx < PROBE_SAMPLES; ++game) {
        uint32_t red = UINT32_C(0x000000FF);
        uint32_t black = UINT32_C(0xFF000000);
        uint32_t kings = 0U;
        uint32_t turn = BLACK_PERSPECTIVE;
        uint32_t rev = 0U;
        for (uint32_t ply = 0U; ply < 48U && sample_idx < PROBE_SAMPLES; ++ply) {
            uint32_t occ = red | black;
            uint32_t own = turn == RED_PERSPECTIVE ? red : black;
            uint32_t opp = turn == RED_PERSPECTIVE ? black : red;
            uint8_t cap_fr[64], cap_to[64], cap_sq[64];
            uint8_t q_fr[128], q_to[128];
            uint32_t n_cap = 0U, n_q = 0U;
            int d_lo = turn == RED_PERSPECTIVE ? 0 : 2;
            int d_hi = turn == RED_PERSPECTIVE ? 2 : 4;
            for (int sq = 0; sq < 32; ++sq) {
                uint32_t bit = UINT32_C(1) << sq;
                if ((own & bit) == 0U) continue;
                int is_k = (kings & bit) != 0U;
                int lo = is_k ? 0 : d_lo;
                int hi = is_k ? 4 : d_hi;
                for (int d = lo; d < hi; ++d) {
                    int cur = step_sq[sq][d];
                    if (!is_k) {
                        if (cur < 0) continue;
                        uint32_t cbit = UINT32_C(1) << cur;
                        if ((occ & cbit) == 0U) {
                            if (n_q < 128U) {
                                q_fr[n_q] = (uint8_t)sq;
                                q_to[n_q] = (uint8_t)cur;
                                ++n_q;
                            }
                        } else if ((opp & cbit) != 0U) {
                            int n2 = step_sq[cur][d];
                            if (n2 >= 0 && (occ & (UINT32_C(1) << n2)) == 0U && n_cap < 64U) {
                                cap_fr[n_cap] = (uint8_t)sq;
                                cap_to[n_cap] = (uint8_t)n2;
                                cap_sq[n_cap] = (uint8_t)cur;
                                ++n_cap;
                            }
                        }
                    } else {
                        while (cur >= 0 && (occ & (UINT32_C(1) << cur)) == 0U) {
                            if (n_q < 128U) {
                                q_fr[n_q] = (uint8_t)sq;
                                q_to[n_q] = (uint8_t)cur;
                                ++n_q;
                            }
                            cur = step_sq[cur][d];
                        }
                        if (cur >= 0 && (opp & (UINT32_C(1) << cur)) != 0U) {
                            int n2 = step_sq[cur][d];
                            if (n2 >= 0 && (occ & (UINT32_C(1) << n2)) == 0U && n_cap < 64U) {
                                cap_fr[n_cap] = (uint8_t)sq;
                                cap_to[n_cap] = (uint8_t)n2;
                                cap_sq[n_cap] = (uint8_t)cur;
                                ++n_cap;
                            }
                        }
                    }
                }
            }
            if (n_cap == 0U && n_q == 0U) break;
            uint32_t fr, to;
            int cap = -1;
            if (n_cap > 0U) {
                uint32_t pick = (uint32_t)(makhos_nnue_xorshift64(&rng) % n_cap);
                fr = cap_fr[pick];
                to = cap_to[pick];
                cap = (int)cap_sq[pick];
            } else {
                uint32_t pick = (uint32_t)(makhos_nnue_xorshift64(&rng) % n_q);
                fr = q_fr[pick];
                to = q_to[pick];
            }
            uint32_t fbit = UINT32_C(1) << fr;
            uint32_t tbit = UINT32_C(1) << to;
            int is_k = (kings & fbit) != 0U;
            own = (own ^ fbit) | tbit;
            kings &= ~fbit;
            if (cap >= 0) {
                uint32_t cbit = UINT32_C(1) << cap;
                opp &= ~cbit;
                kings &= ~cbit;
                rev = 0U;
            } else {
                rev = is_k ? (rev < 79U ? rev + 1U : 79U) : 0U;
            }
            if (is_k || (turn == RED_PERSPECTIVE && to >= 28U) ||
                (turn == BLACK_PERSPECTIVE && to < 4U)) {
                kings |= tbit;
            }
            if (turn == RED_PERSPECTIVE) {
                red = own;
                black = opp;
                turn = BLACK_PERSPECTIVE;
            } else {
                black = own;
                red = opp;
                turn = RED_PERSPECTIVE;
            }

            if (ply >= 1U && (ply % 3U) == 0U) {
                for (int persp = RED_PERSPECTIVE;
                     persp <= BLACK_PERSPECTIVE && sample_idx < PROBE_SAMPLES; ++persp) {
                    uint16_t feats[MAX_ACTIVE_FEATURES];
                    uint32_t nf = makhos_nnue_probe_features(red, black, kings, rev, persp, feats);
                    int32_t acc[FEATURE_WIDTH];
                    for (size_t j = 0U; j < FEATURE_WIDTH; ++j)
                        acc[j] = scalar->feature_bias[j];
                    for (uint32_t fi = 0U; fi < nf; ++fi) {
                        for (size_t j = 0U; j < FEATURE_WIDTH; ++j)
                            acc[j] += nnue_ft_weight_i16(scalar, feats[fi], j);
                    }
                    uint32_t widx = sample_idx >> 6U;
                    uint64_t wbit = UINT64_C(1) << (sample_idx & 63U);
                    for (size_t j = 0U; j < PAIR_WIDTH; ++j) {
                        int32_t a = acc[j] < 0
                                        ? 0
                                        : (acc[j] > FEATURE_SCALE - 1 ? FEATURE_SCALE - 1 : acc[j]);
                        int32_t b =
                            acc[j + PAIR_WIDTH] < 0
                                ? 0
                                : (acc[j + PAIR_WIDTH] > FEATURE_SCALE - 1 ? FEATURE_SCALE - 1
                                                                           : acc[j + PAIR_WIDTH]);
                        if (((a * b + 1024) >> 11) > 0) {
                            act_bits[j][widx] |= wbit;
                        }
                    }
                    ++sample_idx;
                }
            }
        }
    }

#if MAKHOS_SPEEDPACK_V4_NNUE
    /* Preserve offline 64K real-position co-activation clustering + descending chunk sort when
     * already baked into the model (top third of chunks >= 2.5x bottom third); only run load-time
     * fallback clustering for legacy unclustered model binaries. */
    {
        const size_t n_groups = PAIR_WIDTH / 4U;
        const size_t third = n_groups / 3U;
        uint32_t top_c = 0U, bot_c = 0U;
        for (size_t g = 0U; g < third; ++g) {
            for (size_t w = 0U; w < PROBE_WORDS; ++w) {
                top_c += makhos_nnue_popcnt64(act_bits[g * 4U + 0U][w] | act_bits[g * 4U + 1U][w] |
                                              act_bits[g * 4U + 2U][w] | act_bits[g * 4U + 3U][w]);
                const size_t bg = n_groups - third + g;
                bot_c +=
                    makhos_nnue_popcnt64(act_bits[bg * 4U + 0U][w] | act_bits[bg * 4U + 1U][w] |
                                         act_bits[bg * 4U + 2U][w] | act_bits[bg * 4U + 3U][w]);
            }
        }
        if (top_c >= 2U * bot_c + 256U) return;
    }
#endif

    uint32_t freq[PAIR_WIDTH];
    for (size_t j = 0U; j < PAIR_WIDTH; ++j) {
        uint32_t c = 0U;
        for (size_t w = 0U; w < PROBE_WORDS; ++w)
            c += makhos_nnue_popcnt64(act_bits[j][w]);
        freq[j] = c;
    }

    uint8_t used[PAIR_WIDTH];
    memset(used, 0, sizeof(used));
    uint16_t groups[PAIR_WIDTH / 4U][4U];
    for (size_t g = 0U; g < PAIR_WIDTH / 4U; ++g) {
        size_t seed = 0U;
        uint32_t best_f = 0U;
        int found = 0;
        for (size_t j = 0U; j < PAIR_WIDTH; ++j) {
            if (!used[j] && (!found || freq[j] > best_f)) {
                seed = j;
                best_f = freq[j];
                found = 1;
            }
        }
        used[seed] = 1U;
        groups[g][0] = (uint16_t)seed;
        uint64_t cur[PROBE_WORDS];
        memcpy(cur, act_bits[seed], sizeof(cur));
        for (size_t slot = 1U; slot < 4U; ++slot) {
            size_t best_j = 0U;
            int32_t best_score = INT32_MIN;
            for (size_t j = 0U; j < PAIR_WIDTH; ++j) {
                if (used[j]) continue;
                int32_t ov = 0, add_new = 0;
                for (size_t w = 0U; w < PROBE_WORDS; ++w) {
                    ov += (int32_t)makhos_nnue_popcnt64(cur[w] & act_bits[j][w]);
                    add_new += (int32_t)makhos_nnue_popcnt64((~cur[w]) & act_bits[j][w]);
                }
                int32_t sc = 2 * ov - add_new;
                if (sc > best_score) {
                    best_score = sc;
                    best_j = j;
                }
            }
            used[best_j] = 1U;
            groups[g][slot] = (uint16_t)best_j;
            for (size_t w = 0U; w < PROBE_WORDS; ++w)
                cur[w] |= act_bits[best_j][w];
        }
    }

    uint32_t g_cost[PAIR_WIDTH / 4U];
    for (size_t g = 0U; g < PAIR_WIDTH / 4U; ++g) {
        uint32_t c = 0U;
        for (size_t w = 0U; w < PROBE_WORDS; ++w) {
            uint64_t u = act_bits[groups[g][0]][w] | act_bits[groups[g][1]][w] |
                         act_bits[groups[g][2]][w] | act_bits[groups[g][3]][w];
            c += makhos_nnue_popcnt64(u);
        }
        g_cost[g] = c;
    }

    for (uint32_t pass = 0U; pass < 6U; ++pass) {
        int improved = 0;
        for (size_t g1 = 0U; g1 < PAIR_WIDTH / 4U; ++g1) {
            for (size_t g2 = g1 + 1U; g2 < PAIR_WIDTH / 4U; ++g2) {
                uint32_t base = g_cost[g1] + g_cost[g2];
                uint32_t best_gain = 0U;
                size_t bi1 = 0U, bi2 = 0U;
                for (size_t i1 = 0U; i1 < 4U; ++i1) {
                    uint64_t u1[PROBE_WORDS];
                    uint16_t a1 = groups[g1][(i1 + 1U) & 3U];
                    uint16_t b1 = groups[g1][(i1 + 2U) & 3U];
                    uint16_t c1 = groups[g1][(i1 + 3U) & 3U];
                    for (size_t w = 0U; w < PROBE_WORDS; ++w) {
                        u1[w] = act_bits[a1][w] | act_bits[b1][w] | act_bits[c1][w];
                    }
                    uint16_t n1 = groups[g1][i1];
                    for (size_t i2 = 0U; i2 < 4U; ++i2) {
                        uint16_t a2 = groups[g2][(i2 + 1U) & 3U];
                        uint16_t b2 = groups[g2][(i2 + 2U) & 3U];
                        uint16_t c2 = groups[g2][(i2 + 3U) & 3U];
                        uint16_t n2 = groups[g2][i2];
                        uint32_t nc = 0U;
                        for (size_t w = 0U; w < PROBE_WORDS; ++w) {
                            uint64_t u2 = act_bits[a2][w] | act_bits[b2][w] | act_bits[c2][w];
                            nc += makhos_nnue_popcnt64(u1[w] | act_bits[n2][w]) +
                                  makhos_nnue_popcnt64(u2 | act_bits[n1][w]);
                        }
                        if (nc < base && (base - nc) > best_gain) {
                            best_gain = base - nc;
                            bi1 = i1;
                            bi2 = i2;
                        }
                    }
                }
                if (best_gain > 0U) {
                    uint16_t t = groups[g1][bi1];
                    groups[g1][bi1] = groups[g2][bi2];
                    groups[g2][bi2] = t;
                    uint32_t c1 = 0U, c2 = 0U;
                    for (size_t w = 0U; w < PROBE_WORDS; ++w) {
                        c1 += makhos_nnue_popcnt64(
                            act_bits[groups[g1][0]][w] | act_bits[groups[g1][1]][w] |
                            act_bits[groups[g1][2]][w] | act_bits[groups[g1][3]][w]);
                        c2 += makhos_nnue_popcnt64(
                            act_bits[groups[g2][0]][w] | act_bits[groups[g2][1]][w] |
                            act_bits[groups[g2][2]][w] | act_bits[groups[g2][3]][w]);
                    }
                    g_cost[g1] = c1;
                    g_cost[g2] = c2;
                    improved = 1;
                }
            }
        }
        if (!improved) break;
    }

#if MAKHOS_SPEEDPACK_V4_NNUE
    /* Sort chunks descending by activation cost so hot chunks occupy contiguous low cache lines. */
    for (size_t i = 0U; i < PAIR_WIDTH / 4U; ++i) {
        size_t best = i;
        for (size_t j = i + 1U; j < PAIR_WIDTH / 4U; ++j) {
            if (g_cost[j] > g_cost[best]) best = j;
        }
        if (best != i) {
            uint32_t tc = g_cost[i];
            g_cost[i] = g_cost[best];
            g_cost[best] = tc;
            for (size_t s = 0U; s < 4U; ++s) {
                uint16_t tg = groups[i][s];
                groups[i][s] = groups[best][s];
                groups[best][s] = tg;
            }
        }
    }
#endif

    uint16_t perm[PAIR_WIDTH];
    for (size_t g = 0U; g < PAIR_WIDTH / 4U; ++g) {
        for (size_t s = 0U; s < 4U; ++s) {
            perm[g * 4U + s] = groups[g][s];
        }
    }

#if MAKHOS_NNUE_V9
    int16_t tmp_base[FEATURE_WIDTH];
    for (size_t f = 0U; f < PSQT_DIMS; ++f) {
        memcpy(tmp_base, scalar->base_weights[f], sizeof(tmp_base));
        for (size_t j = 0U; j < PAIR_WIDTH; ++j) {
            scalar->base_weights[f][j] = tmp_base[perm[j]];
            scalar->base_weights[f][PAIR_WIDTH + j] = tmp_base[PAIR_WIDTH + perm[j]];
        }
    }
    int8_t tmp_pair[FEATURE_WIDTH];
    for (size_t f = 0U; f < INPUT_DIMENSIONS - PSQT_DIMS; ++f) {
        memcpy(tmp_pair, scalar->pair_weights[f], sizeof(tmp_pair));
        for (size_t j = 0U; j < PAIR_WIDTH; ++j) {
            scalar->pair_weights[f][j] = tmp_pair[perm[j]];
            scalar->pair_weights[f][PAIR_WIDTH + j] = tmp_pair[PAIR_WIDTH + perm[j]];
        }
    }
#else
    int16_t tmp_ft[FEATURE_WIDTH];
    for (size_t f = 0U; f < INPUT_DIMENSIONS; ++f) {
        memcpy(tmp_ft, scalar->feature_weights[f], sizeof(tmp_ft));
        for (size_t j = 0U; j < PAIR_WIDTH; ++j) {
            scalar->feature_weights[f][j] = tmp_ft[perm[j]];
            scalar->feature_weights[f][PAIR_WIDTH + j] = tmp_ft[PAIR_WIDTH + perm[j]];
        }
    }
#endif
    int16_t tmp16[FEATURE_WIDTH];
    memcpy(tmp16, scalar->feature_bias, sizeof(tmp16));
    for (size_t j = 0U; j < PAIR_WIDTH; ++j) {
        scalar->feature_bias[j] = tmp16[perm[j]];
        scalar->feature_bias[PAIR_WIDTH + j] = tmp16[PAIR_WIDTH + perm[j]];
    }
    int8_t tmp8[HIDDEN_INPUT_WIDTH];
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
            memcpy(tmp8, scalar->hidden_weights[b][r], sizeof(tmp8));
            for (size_t j = 0U; j < PAIR_WIDTH; ++j) {
                scalar->hidden_weights[b][r][j] = tmp8[perm[j]];
                scalar->hidden_weights[b][r][PAIR_WIDTH + j] = tmp8[PAIR_WIDTH + perm[j]];
            }
        }
    }
}
#endif

typedef struct {
    uint64_t magic;
    uint64_t model_instance;
    int16_t sums[2][FEATURE_WIDTH];
#if MAKHOS_NNUE_U2
    int32_t psqt[2][OUTPUT_BUCKETS];
    uint8_t piece_count[2];
#if MAKHOS_NNUE_V4
    uint8_t king_count[2];
#endif
#endif
    uint64_t active[2][ACTIVE_WORDS];
    uint8_t valid;
} MakhosNnueAccumulator;

static int perspective_slot(int perspective) {
    if (perspective == RED_PERSPECTIVE) return 0;
    if (perspective == BLACK_PERSPECTIVE) return 1;
    set_error("incremental perspective is invalid");
    return -1;
}

static MakhosNnueIncrementalModel *checked_model(const void *opaque_model) {
    if (opaque_model == NULL) {
        set_error("incremental model is null");
        return NULL;
    }
    MakhosNnueIncrementalModel *model = (MakhosNnueIncrementalModel *)(uintptr_t)opaque_model;
    if (model->magic != INCREMENTAL_MODEL_MAGIC || model->instance == 0U) {
        set_error("incremental model identity is invalid");
        return NULL;
    }
    return model;
}

static MakhosNnueAccumulator *checked_accumulator(void *opaque_accumulator) {
    if (opaque_accumulator == NULL) {
        set_error("incremental accumulator is null");
        return NULL;
    }
    MakhosNnueAccumulator *accumulator = (MakhosNnueAccumulator *)opaque_accumulator;
    if (accumulator->magic != INCREMENTAL_ACCUMULATOR_MAGIC) {
        set_error("incremental accumulator identity is invalid");
        return NULL;
    }
    return accumulator;
}

static int active_contains(const MakhosNnueAccumulator *accumulator, int slot, uint16_t index) {
    uint64_t mask = UINT64_C(1) << (index % 64U);
    return (accumulator->active[slot][index / 64U] & mask) != 0U;
}

static void active_add(MakhosNnueAccumulator *accumulator, int slot, uint16_t index) {
    accumulator->active[slot][index / 64U] |= UINT64_C(1) << (index % 64U);
}

static void active_remove(MakhosNnueAccumulator *accumulator, int slot, uint16_t index) {
    accumulator->active[slot][index / 64U] &= ~(UINT64_C(1) << (index % 64U));
}

static int validate_delta_indices(const uint16_t *indices, uint32_t count) {
    if (count > MAX_ACTIVE_FEATURES || (count > 0U && indices == NULL)) {
        set_error("incremental delta feature count is invalid");
        return 0;
    }
    for (uint32_t index = 0U; index < count; ++index) {
        if (indices[index] >= INPUT_DIMENSIONS) {
            set_error("incremental delta feature index is out of range");
            return 0;
        }
        for (uint32_t previous = 0U; previous < index; ++previous) {
            if (indices[previous] == indices[index]) {
                set_error("incremental delta feature index is duplicated");
                return 0;
            }
        }
    }
    return 1;
}

static int refresh_raw(const MakhosNnueScalar *model, const uint16_t *indices, uint32_t count,
                       int16_t output[FEATURE_WIDTH]) {
    if (!validate_indices(indices, count)) return 0;
    for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
        int32_t sum = model->feature_bias[column];
        for (uint32_t index = 0U; index < count; ++index) {
            sum += nnue_ft_weight_i16(model, indices[index], column);
        }
        if (sum < INT16_MIN || sum > INT16_MAX) {
            set_error("incremental feature accumulator overflow");
            return 0;
        }
        output[column] = (int16_t)sum;
    }
    return 1;
}

static int evaluate_accumulator_sums(const MakhosNnueScalar *model,
                                     const int16_t first[FEATURE_WIDTH],
                                     const int16_t second[FEATURE_WIDTH],
#if MAKHOS_NNUE_U2
                                     size_t bucket, int32_t psqt_first, int32_t psqt_second,
#endif
                                     int32_t *output_sum) {
#if MAKHOS_NNUE_U2
    int8_t features[HIDDEN_INPUT_WIDTH];
    for (size_t column = 0; column < PAIR_WIDTH; ++column) {
        features[column] = u2_pairwise_act(first[column], first[column + PAIR_WIDTH]);
        features[PAIR_WIDTH + column] =
            u2_pairwise_act(second[column], second[column + PAIR_WIDTH]);
    }
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
        int64_t sum = model->hidden_bias[bucket][row];
        for (size_t column = 0; column < HIDDEN_INPUT_WIDTH; ++column) {
            sum += (int32_t)model->hidden_weights[bucket][row][column] * features[column];
        }
        if (sum < INT32_MIN || sum > INT32_MAX) {
            set_error("incremental hidden dense sum overflow");
            return 0;
        }
        hidden[row] = u2_crelu_l1((int32_t)sum);
    }
    int64_t sum = model->output_bias[bucket];
#if MAKHOS_NNUE_V5
    int8_t h1_dual[HIDDEN1_DUAL_WIDTH];
    for (size_t column = 0; column < HIDDEN_WIDTH; ++column) {
        h1_dual[column] = hidden[column];
        h1_dual[HIDDEN_WIDTH + column] = u4_screlu_from_crelu(hidden[column]);
    }
    int8_t h2[HIDDEN2_WIDTH];
    for (size_t row = 0; row < HIDDEN2_WIDTH; ++row) {
        int64_t l2_sum = model->l2_bias[bucket][row];
        for (size_t column = 0; column < HIDDEN1_DUAL_WIDTH; ++column) {
            l2_sum += (int32_t)model->l2_weights[bucket][row][column] * h1_dual[column];
        }
        if (l2_sum < INT32_MIN || l2_sum > INT32_MAX) {
            set_error("incremental l2 dense sum overflow");
            return 0;
        }
        h2[row] = u2_crelu_l1((int32_t)l2_sum);
    }
    for (size_t column = 0; column < HIDDEN2_WIDTH; ++column) {
        sum += (int32_t)model->output_weights[bucket][column] * h2[column];
    }
    for (size_t column = 0; column < HIDDEN1_DUAL_WIDTH; ++column) {
        sum += (int32_t)model->output_weights[bucket][HIDDEN2_WIDTH + column] * h1_dual[column];
    }
#else
    for (size_t column = 0; column < HIDDEN_WIDTH; ++column) {
        sum += (int32_t)model->output_weights[bucket][column] * hidden[column];
#if MAKHOS_NNUE_V4
        sum += (int32_t)model->output_weights[bucket][HIDDEN_WIDTH + column] *
               u4_screlu_from_crelu(hidden[column]);
#endif
    }
#endif
    sum += ((int64_t)psqt_first - (int64_t)psqt_second) / 2;
    if (sum < INT32_MIN || sum > INT32_MAX) {
        set_error("incremental output dense sum overflow");
        return 0;
    }
    *output_sum = (int32_t)sum;
    return 1;
#else
    int8_t features[FEATURE_WIDTH * 2U];
    for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
        features[column] = clipped_activation(first[column], FEATURE_SCALE);
        features[FEATURE_WIDTH + column] = clipped_activation(second[column], FEATURE_SCALE);
    }
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
        int64_t sum = model->hidden_bias[row];
        for (size_t column = 0; column < FEATURE_WIDTH * 2U; ++column) {
            sum += (int32_t)model->hidden_weights[row][column] * features[column];
        }
        if (sum < INT32_MIN || sum > INT32_MAX) {
            set_error("incremental hidden dense sum overflow");
            return 0;
        }
        hidden[row] = clipped_activation((int32_t)sum, ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE);
    }
    int64_t sum = model->output_bias;
    for (size_t column = 0; column < HIDDEN_WIDTH; ++column) {
        sum += (int32_t)model->output_weights[column] * hidden[column];
    }
    if (sum < INT32_MIN || sum > INT32_MAX) {
        set_error("incremental output dense sum overflow");
        return 0;
    }
    *output_sum = (int32_t)sum;
    return 1;
#endif
}

MAKHOS_API size_t makhos_nnue_incremental_model_bytes(void) {
    return sizeof(MakhosNnueIncrementalModel);
}

MAKHOS_API size_t makhos_nnue_incremental_accumulator_bytes(void) {
    return sizeof(MakhosNnueAccumulator);
}

static void *incremental_from_scalar(MakhosNnueScalar *scalar) {
    if (scalar == NULL) return NULL;
#if MAKHOS_SPEEDPACK_V3
    MakhosNnueIncrementalModel *model =
        (MakhosNnueIncrementalModel *)makhos_nnue_alloc_aligned64(sizeof(*model));
#else
    MakhosNnueIncrementalModel *model = (MakhosNnueIncrementalModel *)malloc(sizeof(*model));
#endif
    if (model == NULL) {
        makhos_nnue_scalar_free(scalar);
        set_error("incremental model allocation failed");
        return NULL;
    }
    uint64_t instance = atomic_fetch_add_explicit(&next_model_instance, 1U, memory_order_relaxed);
    if (instance == 0U) {
        makhos_nnue_scalar_free(scalar);
#if MAKHOS_SPEEDPACK_V3
        makhos_nnue_free_aligned64(model);
#else
        free(model);
#endif
        set_error("incremental model instance counter exhausted");
        return NULL;
    }
    model->magic = INCREMENTAL_MODEL_MAGIC;
    model->instance = instance;
#if MAKHOS_SPEEDPACK_V4_NNUE
#if (MAKHOS_NNUE_FEATURE_WIDTH >= 256) && (MAKHOS_NNUE_FEATURE_WIDTH <= 512) &&                    \
    ((MAKHOS_NNUE_FEATURE_WIDTH % 64) == 0)
    makhos_nnue_permute_coact_u2(scalar);
#endif
    model->cold_scalar = scalar;
    memcpy(model->base_weights, scalar->base_weights, sizeof(model->base_weights));
    memcpy(model->pair_weights, scalar->pair_weights, sizeof(model->pair_weights));
    memcpy(model->feature_bias, scalar->feature_bias, sizeof(model->feature_bias));
    memcpy(model->psqt_weights, scalar->psqt_weights, sizeof(model->psqt_weights));
#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI
    static const uint8_t PACK_CHUNK_SUB[16] = {0, 1, 8,  9,  2, 3, 10, 11,
                                               4, 5, 12, 13, 6, 7, 14, 15};
#elif MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
    static const uint8_t PACK_CHUNK_SUB[8] = {0, 1, 4, 5, 2, 3, 6, 7};
    static const uint8_t L1_OUT_PERM[32] = {0,  1,  2,  3,  8,  9,  10, 11, 16, 17, 18,
                                            19, 24, 25, 26, 27, 4,  5,  6,  7,  12, 13,
                                            14, 15, 20, 21, 22, 23, 28, 29, 30, 31};
    static const uint8_t H2_OUT_PERM[16] = {0, 1, 2, 3, 8, 9, 10, 11, 4, 5, 6, 7, 12, 13, 14, 15};
#endif
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        for (size_t k = 0U; k < HIDDEN_INPUT_WIDTH / 4U; ++k) {
#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI
            const size_t src_k = (k & ~(size_t)15U) | (size_t)PACK_CHUNK_SUB[k & 15U];
#elif MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_k = (k & ~(size_t)7U) | (size_t)PACK_CHUNK_SUB[k & 7U];
#else
            const size_t src_k = k;
#endif
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
                for (size_t c = 0U; c < 4U; ++c) {
                    model->hidden_weights_t[b][k][r][c] =
                        scalar->hidden_weights[b][r][src_k * 4U + c];
                }
            }
        }
        memcpy(model->hidden_bias[b], scalar->hidden_bias[b], sizeof(scalar->hidden_bias[b]));
        for (size_t c = 0U; c < HIDDEN_WIDTH / 4U; ++c) {
            for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
                for (size_t j = 0U; j < 4U; ++j) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
                    const size_t src_r = (size_t)L1_OUT_PERM[c * 4U + j];
#else
                    const size_t src_r = c * 4U + j;
#endif
                    model->l2_weights_t[b][c][r2][j] = scalar->l2_weights[b][r2][src_r];
                    model->l2_weights_t[b][HIDDEN_WIDTH / 4U + c][r2][j] =
                        scalar->l2_weights[b][r2][HIDDEN_WIDTH + src_r];
                }
            }
        }
        memcpy(model->l2_bias[b], scalar->l2_bias[b], sizeof(scalar->l2_bias[b]));
        for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            model->output_weights_perm[b][r2] = scalar->output_weights[b][H2_OUT_PERM[r2]];
#else
            model->output_weights_perm[b][r2] = scalar->output_weights[b][r2];
#endif
        }
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_r = (r & ~(size_t)31U) + (size_t)L1_OUT_PERM[r & 31U];
#else
            const size_t src_r = r;
#endif
            model->output_weights_perm[b][HIDDEN2_WIDTH + r] =
                scalar->output_weights[b][HIDDEN2_WIDTH + src_r];
            model->output_weights_perm[b][HIDDEN2_WIDTH + HIDDEN_WIDTH + r] =
                scalar->output_weights[b][HIDDEN2_WIDTH + HIDDEN_WIDTH + src_r];
        }
        model->output_bias[b] = scalar->output_bias[b];
    }
    return model;
#else
    memcpy(&model->scalar, scalar, sizeof(model->scalar));
#if MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2
#if MAKHOS_SPEEDPACK_V3B
#if (MAKHOS_NNUE_FEATURE_WIDTH >= 256) && (MAKHOS_NNUE_FEATURE_WIDTH <= 512) &&                    \
    ((MAKHOS_NNUE_FEATURE_WIDTH % 64) == 0)
    makhos_nnue_permute_coact_u2(&model->scalar);
#endif
#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI
    static const uint8_t PACK_CHUNK_SUB[16] = {0, 1, 8,  9,  2, 3, 10, 11,
                                               4, 5, 12, 13, 6, 7, 14, 15};
#elif MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
    static const uint8_t PACK_CHUNK_SUB[8] = {0, 1, 4, 5, 2, 3, 6, 7};
    static const uint8_t L1_OUT_PERM[32] = {0,  1,  2,  3,  8,  9,  10, 11, 16, 17, 18,
                                            19, 24, 25, 26, 27, 4,  5,  6,  7,  12, 13,
                                            14, 15, 20, 21, 22, 23, 28, 29, 30, 31};
#endif
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        for (size_t k = 0U; k < HIDDEN_INPUT_WIDTH / 4U; ++k) {
#if MAKHOS_NNUE_EXTENDED_ISA && MAKHOS_NNUE_BACKEND_AVX512VNNI
            const size_t src_k = (k & ~(size_t)15U) | (size_t)PACK_CHUNK_SUB[k & 15U];
#elif MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_k = (k & ~(size_t)7U) | (size_t)PACK_CHUNK_SUB[k & 7U];
#else
            const size_t src_k = k;
#endif
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
                for (size_t c = 0U; c < 4U; ++c) {
                    model->hidden_weights_t[b][k][r][c] =
                        model->scalar.hidden_weights[b][r][src_k * 4U + c];
                }
            }
        }
#if MAKHOS_NNUE_V5
        for (size_t r2 = 0U; r2 < HIDDEN2_WIDTH; ++r2) {
            model->output_weights_perm[b][r2] = model->scalar.output_weights[b][r2];
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
                const size_t src_r = (r & ~(size_t)31U) + (size_t)L1_OUT_PERM[r & 31U];
#else
                const size_t src_r = r;
#endif
                model->l2_weights_perm[b][r2][r] = model->scalar.l2_weights[b][r2][src_r];
                model->l2_weights_perm[b][r2][HIDDEN_WIDTH + r] =
                    model->scalar.l2_weights[b][r2][HIDDEN_WIDTH + src_r];
            }
        }
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_r = (r & ~(size_t)31U) + (size_t)L1_OUT_PERM[r & 31U];
#else
            const size_t src_r = r;
#endif
            model->output_weights_perm[b][HIDDEN2_WIDTH + r] =
                model->scalar.output_weights[b][HIDDEN2_WIDTH + src_r];
            model->output_weights_perm[b][HIDDEN2_WIDTH + HIDDEN_WIDTH + r] =
                model->scalar.output_weights[b][HIDDEN2_WIDTH + HIDDEN_WIDTH + src_r];
        }
#else
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
#if MAKHOS_NNUE_EXTENDED_ISA && (MAKHOS_NNUE_BACKEND_AVX2 || MAKHOS_NNUE_BACKEND_AVXVNNI)
            const size_t src_r = (r & ~(size_t)31U) + (size_t)L1_OUT_PERM[r & 31U];
            model->output_weights_perm[b][r] = model->scalar.output_weights[b][src_r];
#if MAKHOS_NNUE_V4
            model->output_weights_perm[b][HIDDEN_WIDTH + r] =
                model->scalar.output_weights[b][HIDDEN_WIDTH + src_r];
#endif
#else
            model->output_weights_perm[b][r] = model->scalar.output_weights[b][r];
#if MAKHOS_NNUE_V4
            model->output_weights_perm[b][HIDDEN_WIDTH + r] =
                model->scalar.output_weights[b][HIDDEN_WIDTH + r];
#endif
#endif
        }
#endif
    }
#else
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        for (size_t k = 0U; k < HIDDEN_INPUT_WIDTH / 4U; ++k) {
            for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
                for (size_t c = 0U; c < 4U; ++c) {
                    model->hidden_weights_t[b][k][r][c] =
                        model->scalar.hidden_weights[b][r][k * 4U + c];
                }
            }
        }
    }
#endif
#endif
    makhos_nnue_scalar_free(scalar);
    return model;
#endif /* MAKHOS_SPEEDPACK_V4_NNUE */
}

MAKHOS_API void *
makhos_nnue_incremental_load_memory(const uint8_t *encoded, size_t length,
                                    const uint8_t expected_source_model_sha256[32]) {
    return incremental_from_scalar(
        makhos_nnue_scalar_load_memory(encoded, length, expected_source_model_sha256));
}

MAKHOS_API void *makhos_nnue_incremental_load(const char *path,
                                              const uint8_t expected_source_model_sha256[32]) {
    return incremental_from_scalar(makhos_nnue_scalar_load(path, expected_source_model_sha256));
}

MAKHOS_API void makhos_nnue_incremental_free_model(void *opaque_model) {
    if (opaque_model == NULL) return;
    MakhosNnueIncrementalModel *model = (MakhosNnueIncrementalModel *)opaque_model;
    if (model->magic == INCREMENTAL_MODEL_MAGIC) {
#if MAKHOS_SPEEDPACK_V4_NNUE
        makhos_nnue_scalar_free(model->cold_scalar);
#endif
        memset(model, 0, sizeof(*model));
    }
#if MAKHOS_SPEEDPACK_V3
    makhos_nnue_free_aligned64(model);
#else
    free(model);
#endif
}

MAKHOS_API void *makhos_nnue_incremental_create_accumulator(void) {
    last_error[0] = '\0';
    MakhosNnueAccumulator *accumulator = (MakhosNnueAccumulator *)calloc(1U, sizeof(*accumulator));
    if (accumulator == NULL) {
        set_error("incremental accumulator allocation failed");
        return NULL;
    }
    accumulator->magic = INCREMENTAL_ACCUMULATOR_MAGIC;
    return accumulator;
}

MAKHOS_API void makhos_nnue_incremental_free_accumulator(void *opaque_accumulator) {
    if (opaque_accumulator == NULL) return;
    MakhosNnueAccumulator *accumulator = (MakhosNnueAccumulator *)opaque_accumulator;
    if (accumulator->magic == INCREMENTAL_ACCUMULATOR_MAGIC) {
        memset(accumulator, 0, sizeof(*accumulator));
    }
    free(accumulator);
}

MAKHOS_API int makhos_nnue_incremental_refresh(const void *opaque_model, void *opaque_accumulator,
                                               const uint16_t *red_indices, uint32_t red_count,
                                               const uint16_t *black_indices,
                                               uint32_t black_count) {
    last_error[0] = '\0';
    MakhosNnueIncrementalModel *model = checked_model(opaque_model);
    MakhosNnueAccumulator *accumulator = checked_accumulator(opaque_accumulator);
    if (model == NULL || accumulator == NULL) return 0;
    MakhosNnueAccumulator candidate;
    memset(&candidate, 0, sizeof(candidate));
    candidate.magic = INCREMENTAL_ACCUMULATOR_MAGIC;
    candidate.model_instance = model->instance;
    const MakhosNnueScalar *scalar_ref = MAKHOS_INC_SCALAR(model);
    if (!refresh_raw(scalar_ref, red_indices, red_count, candidate.sums[0]) ||
        !refresh_raw(scalar_ref, black_indices, black_count, candidate.sums[1])) {
        return 0;
    }
    for (uint32_t index = 0U; index < red_count; ++index) {
        active_add(&candidate, 0, red_indices[index]);
#if MAKHOS_NNUE_U2
        if (red_indices[index] < PSQT_DIMS) {
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
                candidate.psqt[0][b] += scalar_ref->psqt_weights[red_indices[index]][b];
            }
        }
#endif
    }
    for (uint32_t index = 0U; index < black_count; ++index) {
        active_add(&candidate, 1, black_indices[index]);
#if MAKHOS_NNUE_U2
        if (black_indices[index] < PSQT_DIMS) {
            for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
                candidate.psqt[1][b] += scalar_ref->psqt_weights[black_indices[index]][b];
            }
        }
#endif
    }
#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_U3
    candidate.piece_count[0] = (uint8_t)u3_count_pieces(red_indices, red_count);
    candidate.piece_count[1] = (uint8_t)u3_count_pieces(black_indices, black_count);
#if MAKHOS_NNUE_V4
    candidate.king_count[0] = (uint8_t)v4_count_kings(red_indices, red_count);
    candidate.king_count[1] = (uint8_t)v4_count_kings(black_indices, black_count);
#endif
#else
    candidate.piece_count[0] = (uint8_t)(red_count - 1U);
    candidate.piece_count[1] = (uint8_t)(black_count - 1U);
#endif
#endif
    candidate.valid = 1U;
    *accumulator = candidate;
    return 1;
}

MAKHOS_API int makhos_nnue_incremental_update(const void *opaque_model, void *opaque_accumulator,
                                              int perspective, const uint16_t *removed,
                                              uint32_t removed_count, const uint16_t *added,
                                              uint32_t added_count) {
    last_error[0] = '\0';
    MakhosNnueIncrementalModel *model = checked_model(opaque_model);
    MakhosNnueAccumulator *accumulator = checked_accumulator(opaque_accumulator);
    int slot = perspective_slot(perspective);
    if (model == NULL || accumulator == NULL || slot < 0) return 0;
    if (!accumulator->valid || accumulator->model_instance != model->instance) {
        set_error("incremental accumulator requires refresh for this model");
        return 0;
    }
    if (!validate_delta_indices(removed, removed_count) ||
        !validate_delta_indices(added, added_count)) {
        return 0;
    }
    for (uint32_t index = 0U; index < removed_count; ++index) {
        if (!active_contains(accumulator, slot, removed[index])) {
            set_error("incremental removed feature is not active");
            return 0;
        }
        for (uint32_t added_index = 0U; added_index < added_count; ++added_index) {
            if (removed[index] == added[added_index]) {
                set_error("incremental feature cannot be both removed and added");
                return 0;
            }
        }
    }
    for (uint32_t index = 0U; index < added_count; ++index) {
        if (active_contains(accumulator, slot, added[index])) {
            set_error("incremental added feature is already active");
            return 0;
        }
    }
    const MakhosNnueScalar *scalar_ref = MAKHOS_INC_SCALAR(model);
    int16_t sums[FEATURE_WIDTH];
    for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
        int32_t sum = accumulator->sums[slot][column];
        for (uint32_t index = 0U; index < removed_count; ++index) {
            sum -= nnue_ft_weight_i16(scalar_ref, removed[index], column);
        }
        for (uint32_t index = 0U; index < added_count; ++index) {
            sum += nnue_ft_weight_i16(scalar_ref, added[index], column);
        }
        if (sum < INT16_MIN || sum > INT16_MAX) {
            set_error("incremental feature update overflow");
            return 0;
        }
        sums[column] = (int16_t)sum;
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
#if MAKHOS_NNUE_V4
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

MAKHOS_API int makhos_nnue_incremental_eval(const void *opaque_model,
                                            const void *opaque_accumulator, int side_to_move,
                                            int32_t *output_sum) {
    last_error[0] = '\0';
    MakhosNnueIncrementalModel *model = checked_model(opaque_model);
    MakhosNnueAccumulator *accumulator = checked_accumulator((void *)(uintptr_t)opaque_accumulator);
    int first = perspective_slot(side_to_move);
    if (model == NULL || accumulator == NULL || first < 0 || output_sum == NULL) {
        if (output_sum == NULL) set_error("incremental output is null");
        return 0;
    }
    if (!accumulator->valid || accumulator->model_instance != model->instance) {
        set_error("incremental accumulator requires refresh for this model");
        return 0;
    }
    int second = first == 0 ? 1 : 0;
#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_V4
    const size_t bucket =
        v4_piece_king_bucket(accumulator->piece_count[first], accumulator->king_count[first] != 0U);
#else
    const size_t bucket = u2_piece_bucket(accumulator->piece_count[first]);
#endif
#endif
    return evaluate_accumulator_sums(
        MAKHOS_INC_SCALAR(model), accumulator->sums[first], accumulator->sums[second],
#if MAKHOS_NNUE_U2
        bucket, accumulator->psqt[first][bucket], accumulator->psqt[second][bucket],
#endif
        output_sum);
}

MAKHOS_API int makhos_nnue_incremental_eval_full(const void *opaque_model,
                                                 const uint16_t *red_indices, uint32_t red_count,
                                                 const uint16_t *black_indices,
                                                 uint32_t black_count, int side_to_move,
                                                 int32_t *output_sum) {
    last_error[0] = '\0';
    MakhosNnueIncrementalModel *model = checked_model(opaque_model);
    int side = perspective_slot(side_to_move);
    if (model == NULL || side < 0) return 0;
    if (side_to_move == RED_PERSPECTIVE) {
        return makhos_nnue_scalar_eval(MAKHOS_INC_SCALAR(model), red_indices, red_count,
                                       black_indices, black_count, output_sum);
    }
    return makhos_nnue_scalar_eval(MAKHOS_INC_SCALAR(model), black_indices, black_count,
                                   red_indices, red_count, output_sum);
}
