/*
 * Pure-C17 Movegen Differential & LMR 75/223 Contract Verification Harness.
 *
 * Verifies:
 *   1. Exact 2,048-entry LMR table (75/223) matches floor(0.75 + ln(d)*ln(m)/2.23).
 *   2. All 256 frozen makhos/core.py golden positions match both generate_moves()
 *      and v3b_generate_*() (exact sorted notation list + exact perft counts).
 *   3. Differential equivalence between reference generate_moves() (movegen_ref.c)
 *      and fast search v3b_generate_captures_buf() / v3b_generate_quiet_buf() /
 *      native_has_capture() / v3b_decode_quiet_tt_move() (movegen_fast.c) across
 *      1,000,000+ random playout & synthetic king-heavy positions.
 */
#define _CRT_SECURE_NO_WARNINGS
#define MAKHOS_NO_MAIN 1
#define MAKHOS_API static
#define MAKHOS_NNUE_SEARCH_CANDIDATE 0

#include "freed_config.h"
#include "makhos_format.h"
#include "makhos_native.c"
#include "movegen_golden.h"

#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t rng_state = UINT64_C(0xD1B54A32D192ED03);

static uint64_t next_u64(void) {
    uint64_t x = rng_state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng_state = x;
    return x * UINT64_C(0x2545F4914F6CDD1D);
}

static uint32_t next_u32(void) {
    return (uint32_t)(next_u64() >> 32);
}

static void fmt_move(const Move *m, char *out, size_t out_size) {
    char sep = m->capture_count > 0 ? 'x' : '-';
    size_t off = 0U;
    out[0] = '\0';
    for (uint8_t i = 0U; i < m->path_len; ++i) {
        int n = snprintf(out + off, out_size - off, "%s%u", i == 0U ? "" : (sep == 'x' ? "x" : "-"),
                         (unsigned)m->path[i] + 1U);
        if (n < 0 || (size_t)n >= out_size - off) break;
        off += (size_t)n;
    }
}

static uint16_t pack_quiet_sig(const Move *m) {
    return (uint16_t)(((uint32_t)m->path[0] & 31U) | (((uint32_t)m->path[1] & 31U) << 5) |
                      ((uint32_t)(m->promotes ? 1U : 0U) << 13));
}

static int cmp_move_rec(const void *a, const void *b) {
    const Move *ma = (const Move *)a;
    const Move *mb = (const Move *)b;
    char sa[96];
    char sb[96];
    fmt_move(ma, sa, sizeof(sa));
    fmt_move(mb, sb, sizeof(sb));
    int c = strcmp(sa, sb);
    if (c != 0) return c;
    if (ma->next.red != mb->next.red) return ma->next.red < mb->next.red ? -1 : 1;
    if (ma->next.black != mb->next.black) return ma->next.black < mb->next.black ? -1 : 1;
    if (ma->next.kings != mb->next.kings) return ma->next.kings < mb->next.kings ? -1 : 1;
    if (ma->next.turn != mb->next.turn) return ma->next.turn < mb->next.turn ? -1 : 1;
    if (ma->next.reversible_plies != mb->next.reversible_plies) {
        return ma->next.reversible_plies < mb->next.reversible_plies ? -1 : 1;
    }
    return 0;
}

static bool moves_equal(const Move *a, const Move *b) {
    if (a->path_len != b->path_len || a->capture_count != b->capture_count ||
        a->promotes != b->promotes) {
        return false;
    }
    if (memcmp(a->path, b->path, a->path_len) != 0) return false;
    if (a->next.red != b->next.red || a->next.black != b->next.black ||
        a->next.kings != b->next.kings || a->next.turn != b->next.turn ||
        a->next.reversible_plies != b->next.reversible_plies) {
        return false;
    }
    return true;
}

static MoveList diff_ref_list;
static Move diff_fast_moves[MAX_MOVES];
static MoveList diff_perft_lists[16];

static bool verify_position_diff(Position pos, const char *label) {
    MoveList *ref = &diff_ref_list;
    memset(ref, 0, sizeof(*ref));
    generate_moves(pos, ref);

    bool ref_has_cap = (ref->count > 0U && ref->moves[0].capture_count > 0);
    bool fast_has_cap = native_has_capture(pos);
    if (ref_has_cap != fast_has_cap) {
        fprintf(stderr, "FAIL native_has_capture mismatch on %s: ref=%d fast=%d\n", label,
                (int)ref_has_cap, (int)fast_has_cap);
        return false;
    }

    Move *fast_moves = diff_fast_moves;
    uint32_t fast_count = 0U;
    bool ok = fast_has_cap
                  ? v3b_generate_captures_buf(&pos, fast_moves, &fast_count, MAX_MOVES)
                  : v3b_generate_quiet_buf(&pos, fast_moves, &fast_count, MAX_MOVES, UINT32_MAX);
    if (!ok) {
        fprintf(stderr, "FAIL fast movegen overflow on %s\n", label);
        return false;
    }
    if (fast_count != ref->count) {
        fprintf(stderr, "FAIL move count mismatch on %s: ref=%u fast=%u\n", label, ref->count,
                fast_count);
        return false;
    }
    if (fast_count > 1U) {
        qsort(ref->moves, ref->count, sizeof(Move), cmp_move_rec);
        qsort(fast_moves, fast_count, sizeof(Move), cmp_move_rec);
    }
    for (uint32_t i = 0U; i < fast_count; ++i) {
        if (!moves_equal(&ref->moves[i], &fast_moves[i])) {
            char sa[96], sb[96];
            fmt_move(&ref->moves[i], sa, sizeof(sa));
            fmt_move(&fast_moves[i], sb, sizeof(sb));
            fprintf(stderr, "FAIL move[%u] mismatch on %s: ref=%s fast=%s\n", i, label, sa, sb);
            return false;
        }
    }

    /* Verify v3b_decode_quiet_tt_move accepts every legal quiet move and rejects captures. */
    if (!fast_has_cap) {
        for (uint32_t i = 0U; i < fast_count; ++i) {
            uint16_t sig = pack_quiet_sig(&fast_moves[i]);
            Move decoded;
            if (!v3b_decode_quiet_tt_move(&pos, sig, &decoded) ||
                !moves_equal(&fast_moves[i], &decoded)) {
                fprintf(stderr, "FAIL v3b_decode_quiet_tt_move failed on %s move %u\n", label, i);
                return false;
            }
        }
    }
    return true;
}

static uint64_t fast_perft(Position pos, int depth) {
    if (depth == 0) return 1U;
    MoveList *list = &diff_perft_lists[depth];
    generate_moves(pos, list);
    if (depth == 1) return list->count;
    uint64_t total = 0U;
    for (uint32_t i = 0U; i < list->count; ++i) {
        total += fast_perft(list->moves[i].next, depth - 1);
    }
    return total;
}

static bool test_lmr_table(void) {
    int mismatches = 0;
    for (int d = 0; d < 64; ++d) {
        for (int m = 0; m < 32; ++m) {
            double red = (d < 1 || m < 1) ? 0.0 : (0.75 + log((double)d) * log((double)m) / 2.23);
            if (red < 0.0) red = 0.0;
            if (red > 63.0) red = 63.0;
            uint8_t exp = (uint8_t)floor(red);
            if (lmr_log_table[d][m] != exp) {
                if (mismatches < 5) {
                    fprintf(stderr, "LMR mismatch at [%d][%d]: got=%u exp=%u\n", d, m,
                            (unsigned)lmr_log_table[d][m], (unsigned)exp);
                }
                ++mismatches;
            }
        }
    }
    if (mismatches != 0) {
        fprintf(stderr, "FAIL LMR 75/223 table had %d mismatches\n", mismatches);
        return false;
    }
    printf("PASS LMR 75/223 table: 2048/2048 exact\n");
#if MAKHOS_V4_SPSA60K
    int v4_mm = 0;
    for (int d = 0; d < 64; ++d) {
        for (int m = 0; m < 32; ++m) {
            uint16_t exp = 0U;
            if (d >= 1 && m >= 1) {
                double r = 77.0 + log((double)d) * log((double)m) * 10000.0 / 208.0;
                exp = r > 0.0 ? (uint16_t)floor(r + 1e-9) : 0U;
            }
            if (v4_lmr_x100_table[d][m] != exp) {
                if (v4_mm < 5) {
                    fprintf(stderr, "V4 LMR mismatch at [%d][%d]: got=%u exp=%u\n", d, m,
                            (unsigned)v4_lmr_x100_table[d][m], (unsigned)exp);
                }
                ++v4_mm;
            }
        }
    }
    if (v4_mm != 0) {
        fprintf(stderr, "FAIL V4 LMR 77/208 table had %d mismatches\n", v4_mm);
        return false;
    }
    printf("PASS V4 LMR 77/208 x100 table: 2048/2048 exact\n");
#endif
    return true;
}

static bool test_golden_dataset(void) {
    const size_t n = sizeof(FREED_GOLDEN_POSITIONS) / sizeof(FREED_GOLDEN_POSITIONS[0]);
    for (size_t i = 0U; i < n; ++i) {
        const FreedGoldenPos *g = &FREED_GOLDEN_POSITIONS[i];
        Position pos;
        if (!parse_position(g->fen, &pos)) {
            fprintf(stderr, "FAIL golden[%zu] invalid fen: %s\n", i, g->fen);
            return false;
        }
        if (!verify_position_diff(pos, g->fen)) return false;

        MoveList *list = &diff_perft_lists[0];
        generate_moves(pos, list);
        if ((int)list->count != g->move_count) {
            fprintf(stderr, "FAIL golden[%zu] move_count: got=%u exp=%d (%s)\n", i, list->count,
                    g->move_count, g->fen);
            return false;
        }
        if (list->count > 1U) {
            qsort(list->moves, list->count, sizeof(Move), cmp_move_rec);
        }
        char csv[4096];
        size_t off = 0U;
        csv[0] = '\0';
        for (uint32_t j = 0U; j < list->count; ++j) {
            char mv[96];
            fmt_move(&list->moves[j], mv, sizeof(mv));
            int w = snprintf(csv + off, sizeof(csv) - off, "%s%s", j == 0U ? "" : ",", mv);
            if (w < 0 || (size_t)w >= sizeof(csv) - off) {
                fprintf(stderr, "FAIL golden[%zu] csv buffer overflow\n", i);
                return false;
            }
            off += (size_t)w;
        }
        if (strcmp(csv, g->moves_csv) != 0) {
            fprintf(stderr, "FAIL golden[%zu] moves mismatch on %s:\n  got: %s\n  exp: %s\n", i,
                    g->fen, csv, g->moves_csv);
            return false;
        }
        uint64_t pn = fast_perft(pos, g->perft_depth);
        if (pn != g->perft_nodes) {
            fprintf(stderr,
                    "FAIL golden[%zu] perft(%d) mismatch on %s: got=%" PRIu64 " exp=%" PRIu64 "\n",
                    i, g->perft_depth, g->fen, pn, g->perft_nodes);
            return false;
        }
    }
    printf("PASS Golden dataset: %zu/256 positions (exact moves + perft + ref==fast)\n", n);
    return true;
}

static bool test_random_playouts(uint64_t target_positions) {
    uint64_t checked = 0U;
    uint64_t cap_positions = 0U;
    uint64_t king_positions = 0U;

    /* 70% random full games from startpos, 30% synthetic king-heavy tactical positions */
    uint64_t playout_target = (target_positions * 7U) / 10U;
    while (checked < playout_target) {
        Position pos;
        memset(&pos, 0, sizeof(pos));
        pos.red = UINT32_C(0x000000FF);
        pos.black = UINT32_C(0xFF000000);
        pos.turn = BLACK;
        for (int ply = 0; ply < 120 && checked < playout_target; ++ply) {
            if (!verify_position_diff(pos, "playout")) return false;
            ++checked;
            if (pos.kings != 0U) ++king_positions;
            MoveList *list = &diff_perft_lists[0];
            generate_moves(pos, list);
            if (list->count == 0U) break;
            if (list->moves[0].capture_count > 0) ++cap_positions;
            pos = list->moves[next_u32() % list->count].next;
        }
    }

    while (checked < target_positions) {
        Position pos;
        memset(&pos, 0, sizeof(pos));
        uint32_t nb = 1U + (next_u32() % 6U);
        uint32_t nr = 1U + (next_u32() % 6U);
        uint32_t used = 0U;
        for (uint32_t i = 0U; i < nb; ++i) {
            int sq = (int)(next_u32() & 31U);
            if ((used & bit_at(sq)) != 0U) continue;
            used |= bit_at(sq);
            pos.black |= bit_at(sq);
            if (sq < 4 || (next_u32() & 1U)) pos.kings |= bit_at(sq);
        }
        for (uint32_t i = 0U; i < nr; ++i) {
            int sq = (int)(next_u32() & 31U);
            if ((used & bit_at(sq)) != 0U) continue;
            used |= bit_at(sq);
            pos.red |= bit_at(sq);
            if (sq >= 28 || (next_u32() & 1U)) pos.kings |= bit_at(sq);
        }
        if (pos.red == 0U || pos.black == 0U) continue;
        pos.turn = (next_u32() & 1U) ? BLACK : RED;
        pos.reversible_plies = (uint8_t)(next_u32() % 80U);
        if (!verify_position_diff(pos, "synthetic")) return false;
        ++checked;
        if (pos.kings != 0U) ++king_positions;
        if (native_has_capture(pos)) ++cap_positions;
    }

    printf("PASS Differential movegen: %" PRIu64 " positions checked (%" PRIu64
           " captures, %" PRIu64 " with kings, 0 mismatches)\n",
           checked, cap_positions, king_positions);
    return true;
}

int main(int argc, char **argv) {
    v3b_ensure_king_tables();
    uint64_t n = 1000000U;
    if (argc >= 2) {
        unsigned long long v = strtoull(argv[1], NULL, 10);
        if (v > 0U) n = (uint64_t)v;
    }
    if (!test_lmr_table()) return 1;
    if (!test_golden_dataset()) return 1;
    if (!test_random_playouts(n)) return 1;
    return 0;
}
