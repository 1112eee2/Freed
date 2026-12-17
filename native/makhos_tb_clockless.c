/*
 * Clockless WDL + distance tablebases for 2..6 pieces.
 *
 * Rules: makhos/core.py move generation (the native generate_moves matches
 * it), no no-progress limit, threefold repetition = draw (so positions the
 * retrograde fixpoint leaves unresolved are draws).  One king against one
 * king is an ordinary position (no lone-kings draw; rule_flags 0).  A side
 * with no legal move loses.
 *
 * One file per material signature, tbc_<bm><bk><rm><rk>.bin:
 *   header (80 bytes, little endian, see TbcHeader), then one uint16 per
 *   position at index rank * 2 + (turn == BLACK), rank from rank_position()
 *   of makhos_tb4.c (the same ranking as the np80 tables).
 *   code 0      = draw
 *   code v > 0  = the game ends in d = v - 1 plies with best play (winner
 *                 minimises, loser maximises); the side to move wins iff d is
 *                 odd.
 *
 * Algorithm per signature (signatures in dependency order: fewer pieces
 * first, then fewer men): an init pass classifies every position from its
 * moves that leave the signature (captures, promotions; values already
 * known) and counts its quiet non-promoting moves (the only moves that stay in
 * the signature).  Then distance levels k = 0, 1, 2, ...: every position
 * finalised at distance k pushes to its predecessors (un-moves of quiet
 * non-promoting moves): a LOSS at k makes a predecessor WIN at k+1, a WIN at k
 * decrements the predecessor's counter, and a counter reaching zero with no
 * drawn exit makes it LOSS at max(k, longest exit win)+1.  Positions whose
 * moves all leave the signature are final after init and never modified, so
 * un-moves into illegal predecessors (a capture was mandatory) are ignored.
 */
#define MAKHOS_TB4_NO_MAIN
#include "makhos_tb4.c"

#ifdef _OPENMP
#include <omp.h>
#endif
#if defined(_WIN32)
#include <psapi.h>
#endif

#define TBC_MAGIC "MKTBCL01"
#define TBC_VERSION 1U
#define TBC_HEADER_BYTES 80U
#define TBC_MAX_SIGS 160
#define TBC_MAX_PIECES 6
#define TBC_PATH 4096

enum {
    ST_UNKNOWN = 0,   /* has quiet in-signature moves, value open */
    ST_PENDING = 1,   /* value assigned, may still be a shorter WIN, not yet pushed */
    ST_DONE = 2,      /* pushed to predecessors, or a final draw */
    ST_LOCKED = 3     /* every move leaves the signature: final, not yet pushed */
};

typedef struct {
    char magic[8];
    uint32_t version;
    uint32_t entry_bytes;
    uint8_t counts[4];
    uint32_t piece_count;
    uint64_t boards;
    uint64_t positions;
    uint64_t wins;
    uint64_t draws;
    uint64_t losses;
    uint32_t max_distance;
    uint32_t rule_flags; /* 0; bit 0 was the retired lone-kings draw */
    uint64_t payload_fnv1a64;
} TbcHeader;

static inline bool tbc_host_is_little_endian(void) {
    const uint16_t probe = 0x0102U;
    const uint8_t *bytes = (const uint8_t *)&probe;
    return bytes[0] == 0x02U;
}

static inline void tbc_put_u32_le(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFU);
    dst[1] = (uint8_t)((v >> 8) & 0xFFU);
    dst[2] = (uint8_t)((v >> 16) & 0xFFU);
    dst[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static inline void tbc_put_u64_le(uint8_t *dst, uint64_t v) {
    tbc_put_u32_le(dst, (uint32_t)(v & UINT64_C(0xFFFFFFFF)));
    tbc_put_u32_le(dst + 4, (uint32_t)(v >> 32));
}

static inline uint32_t tbc_get_u32_le(const uint8_t *src) {
    return (uint32_t)src[0] |
        ((uint32_t)src[1] << 8) |
        ((uint32_t)src[2] << 16) |
        ((uint32_t)src[3] << 24);
}

static inline uint64_t tbc_get_u64_le(const uint8_t *src) {
    return (uint64_t)tbc_get_u32_le(src) |
        ((uint64_t)tbc_get_u32_le(src + 4) << 32);
}

static void tbc_encode_header_le(const TbcHeader *h, uint8_t out[TBC_HEADER_BYTES]) {
    memcpy(out + 0, h->magic, 8);
    tbc_put_u32_le(out + 8, h->version);
    tbc_put_u32_le(out + 12, h->entry_bytes);
    memcpy(out + 16, h->counts, 4);
    tbc_put_u32_le(out + 20, h->piece_count);
    tbc_put_u64_le(out + 24, h->boards);
    tbc_put_u64_le(out + 32, h->positions);
    tbc_put_u64_le(out + 40, h->wins);
    tbc_put_u64_le(out + 48, h->draws);
    tbc_put_u64_le(out + 56, h->losses);
    tbc_put_u32_le(out + 64, h->max_distance);
    tbc_put_u32_le(out + 68, h->rule_flags);
    tbc_put_u64_le(out + 72, h->payload_fnv1a64);
}

static void tbc_decode_header_le(const uint8_t in[TBC_HEADER_BYTES], TbcHeader *h) {
    memcpy(h->magic, in + 0, 8);
    h->version = tbc_get_u32_le(in + 8);
    h->entry_bytes = tbc_get_u32_le(in + 12);
    memcpy(h->counts, in + 16, 4);
    h->piece_count = tbc_get_u32_le(in + 20);
    h->boards = tbc_get_u64_le(in + 24);
    h->positions = tbc_get_u64_le(in + 32);
    h->wins = tbc_get_u64_le(in + 40);
    h->draws = tbc_get_u64_le(in + 48);
    h->losses = tbc_get_u64_le(in + 56);
    h->max_distance = tbc_get_u32_le(in + 64);
    h->rule_flags = tbc_get_u32_le(in + 68);
    h->payload_fnv1a64 = tbc_get_u64_le(in + 72);
}

static uint64_t fnv_init(void) {
    return UINT64_C(1469598103934665603);
}

static uint64_t tbc_checksum_codes_le(const uint16_t *code, uint64_t positions) {
    if (tbc_host_is_little_endian()) {
        return checksum_update(fnv_init(), (const uint8_t *)code, positions * 2);
    }
    uint64_t h = fnv_init();
    for (uint64_t i = 0; i < positions; ++i) {
        uint8_t lo = (uint8_t)(code[i] & 0xFFU);
        uint8_t hi = (uint8_t)((code[i] >> 8) & 0xFFU);
        h = (h ^ lo) * UINT64_C(1099511628211);
        h = (h ^ hi) * UINT64_C(1099511628211);
    }
    return h;
}

typedef struct {
    RankedSignature ranked; /* rank/unrank read only ranked.count */
    uint32_t pieces;
    uint32_t men;
    uint64_t boards;
    uint64_t positions;
    uint16_t *code;
    uint64_t wins;
    uint64_t draws;
    uint64_t losses;
    uint32_t max_distance;
} CSig;

static CSig g_sigs[TBC_MAX_SIGS];
static int g_sig_count = 0;
static int g_sig_index[7][7][7][7];
static char g_dir[TBC_PATH];
/* Header rule flags.  Bit 0 marked the retired lone-kings draw (tables built
 * before 2026-11-22); those files are refused. */
static const uint32_t g_rule_flags = 0;

static double now_seconds(void) {
    return (double)clock() / CLOCKS_PER_SEC;
}

static double wall_seconds(void) {
#if defined(_WIN32)
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart / (double)frequency.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
#endif
}

static uint64_t peak_ram_bytes(void) {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters;
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        return (uint64_t)counters.PeakWorkingSetSize;
    }
#endif
    return 0;
}

static int compare_csig(const void *left_pointer, const void *right_pointer) {
    const CSig *left = left_pointer;
    const CSig *right = right_pointer;
    if (left->pieces != right->pieces) {
        return (int)left->pieces - (int)right->pieces;
    }
    return compare_signature_count_vectors(left->ranked.count, right->ranked.count);
}

static void tbc_init_signatures(void) {
    memset(g_sigs, 0, sizeof(g_sigs));
    memset(g_sig_index, 0xff, sizeof(g_sig_index));
    g_sig_count = 0;
    for (int n = 2; n <= TBC_MAX_PIECES; ++n) {
        for (int bm = 0; bm <= n; ++bm) {
            for (int bk = 0; bk <= n - bm; ++bk) {
                for (int rm = 0; rm <= n - bm - bk; ++rm) {
                    int rk = n - bm - bk - rm;
                    if (bm + bk == 0 || rm + rk == 0) {
                        continue;
                    }
                    CSig *s = &g_sigs[g_sig_count++];
                    s->ranked.count[TYPE_BM] = (uint8_t)bm;
                    s->ranked.count[TYPE_BK] = (uint8_t)bk;
                    s->ranked.count[TYPE_RM] = (uint8_t)rm;
                    s->ranked.count[TYPE_RK] = (uint8_t)rk;
                    s->pieces = (uint32_t)n;
                    s->men = (uint32_t)(bm + rm);
                }
            }
        }
    }
    qsort(g_sigs, (size_t)g_sig_count, sizeof(g_sigs[0]), compare_csig);
    for (int i = 0; i < g_sig_count; ++i) {
        CSig *s = &g_sigs[i];
        const uint8_t *c = s->ranked.count;
        /* Fills the completion memo for every sub-count this signature's
         * rank/unrank can touch, before any parallel use. */
        s->boards = completion_count(0, c[0], c[1], c[2], c[3]);
        s->ranked.boards = s->boards;
        s->positions = s->boards * 2;
        g_sig_index[c[0]][c[1]][c[2]][c[3]] = i;
    }
}

static void tbc_path(char *out, const CSig *s) {
    snprintf(
        out, TBC_PATH, "%s/tbc_%u%u%u%u.bin", g_dir,
        s->ranked.count[0], s->ranked.count[1],
        s->ranked.count[2], s->ranked.count[3]
    );
}

static bool tbc_write(CSig *s) {
    char path[TBC_PATH];
    char temporary[TBC_PATH + 8];
    tbc_path(path, s);
    snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    TbcHeader header;
    memset(&header, 0, sizeof(header));
    memcpy(header.magic, TBC_MAGIC, 8);
    header.version = TBC_VERSION;
    header.entry_bytes = 2;
    memcpy(header.counts, s->ranked.count, 4);
    header.piece_count = s->pieces;
    header.boards = s->boards;
    header.positions = s->positions;
    header.wins = s->wins;
    header.draws = s->draws;
    header.losses = s->losses;
    header.max_distance = s->max_distance;
    header.rule_flags = g_rule_flags;
    header.payload_fnv1a64 = tbc_checksum_codes_le(s->code, s->positions);
    uint8_t raw_header[TBC_HEADER_BYTES];
    tbc_encode_header_le(&header, raw_header);
    FILE *file = fopen(temporary, "wb");
    if (file == NULL) {
        return false;
    }
    bool ok = fwrite(raw_header, TBC_HEADER_BYTES, 1, file) == 1;
    if (tbc_host_is_little_endian()) {
        const uint8_t *bytes = (const uint8_t *)s->code;
        uint64_t total = s->positions * 2;
        uint64_t written = 0;
        while (ok && written < total) {
            size_t chunk = (size_t)((total - written) > (UINT64_C(1) << 26) ? (UINT64_C(1) << 26) : (total - written));
            ok = fwrite(bytes + written, 1, chunk, file) == chunk;
            written += chunk;
        }
    } else {
        uint8_t *buf = malloc(1U << 20);
        ok = ok && buf != NULL;
        uint64_t pos = 0;
        while (ok && pos < s->positions) {
            uint64_t count = s->positions - pos;
            if (count > (UINT64_C(1) << 19)) count = UINT64_C(1) << 19;
            for (uint64_t j = 0; j < count; ++j) {
                uint16_t v = s->code[pos + j];
                buf[j * 2] = (uint8_t)(v & 0xFFU);
                buf[j * 2 + 1] = (uint8_t)((v >> 8) & 0xFFU);
            }
            ok = fwrite(buf, 1, (size_t)(count * 2), file) == (size_t)(count * 2);
            pos += count;
        }
        free(buf);
    }
    if (fclose(file) != 0) {
        ok = false;
    }
    if (ok) {
        ok = makhos_replace_file_atomically(temporary, path);
    }
    if (!ok) {
        remove(temporary);
    }
    return ok;
}

/* Returns 1 loaded, 0 absent, -1 invalid. */
static int tbc_load(CSig *s) {
    if (s->code != NULL) {
        return 1;
    }
    char path[TBC_PATH];
    tbc_path(path, s);
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return 0;
    }
    uint8_t raw_header[TBC_HEADER_BYTES];
    TbcHeader header;
    memset(&header, 0, sizeof(header));
    bool ok = fread(raw_header, TBC_HEADER_BYTES, 1, file) == 1;
    if (ok) {
        tbc_decode_header_le(raw_header, &header);
        ok = memcmp(header.magic, TBC_MAGIC, 8) == 0 &&
            header.version == TBC_VERSION &&
            header.entry_bytes == 2 &&
            memcmp(header.counts, s->ranked.count, 4) == 0 &&
            header.piece_count == s->pieces &&
            header.boards == s->boards &&
            header.positions == s->positions &&
            header.rule_flags == g_rule_flags &&
            header.wins + header.draws + header.losses == s->positions;
    }
    uint16_t *code = NULL;
    if (ok) {
        code = malloc((size_t)s->positions * 2);
        ok = code != NULL;
    }
    if (tbc_host_is_little_endian()) {
        uint64_t total = s->positions * 2;
        uint64_t done = 0;
        while (ok && done < total) {
            size_t chunk = (size_t)((total - done) > (UINT64_C(1) << 26) ? (UINT64_C(1) << 26) : (total - done));
            ok = fread((uint8_t *)code + done, 1, chunk, file) == chunk;
            done += chunk;
        }
    } else {
        uint8_t *buf = malloc(1U << 20);
        ok = ok && buf != NULL;
        uint64_t pos = 0;
        while (ok && pos < s->positions) {
            uint64_t count = s->positions - pos;
            if (count > (UINT64_C(1) << 19)) count = UINT64_C(1) << 19;
            ok = fread(buf, 1, (size_t)(count * 2), file) == (size_t)(count * 2);
            if (ok) {
                for (uint64_t j = 0; j < count; ++j) {
                    code[pos + j] = (uint16_t)((uint16_t)buf[j * 2] | ((uint16_t)buf[j * 2 + 1] << 8));
                }
            }
            pos += count;
        }
        free(buf);
    }
    if (ok) {
        uint8_t extra;
        ok = fread(&extra, 1, 1, file) == 0;
    }
    fclose(file);
    if (ok) {
        ok = tbc_checksum_codes_le(code, s->positions) == header.payload_fnv1a64;
    }
    if (!ok) {
        free(code);
        fprintf(stderr, "invalid clockless file %s\n", path);
        return -1;
    }
    s->code = code;
    s->wins = header.wins;
    s->draws = header.draws;
    s->losses = header.losses;
    s->max_distance = header.max_distance;
    return 1;
}

static void tbc_unload(CSig *s) {
    free(s->code);
    s->code = NULL;
}

static CSig *tbc_sig_for(Position position) {
    uint8_t counts[4];
    signature_for_position(position, counts);
    if (counts[0] > 6 || counts[1] > 6 || counts[2] > 6 || counts[3] > 6) {
        return NULL;
    }
    int index = g_sig_index[counts[0]][counts[1]][counts[2]][counts[3]];
    return index < 0 ? NULL : &g_sigs[index];
}

static inline uint64_t tbc_index(Position position, const CSig *s) {
    return rank_position(position, &s->ranked) * 2 +
        (position.turn == BLACK ? 1 : 0);
}

static atomic_int g_fatal = 0;

/* Code of a position reached by a move; a side with no pieces has lost. */
static uint16_t tbc_child_code(Position child) {
    uint32_t mine = child.turn == RED ? child.red : child.black;
    if (mine == 0) {
        return 1;
    }
    CSig *s = tbc_sig_for(child);
    if (s == NULL || s->code == NULL) {
        uint8_t counts[4];
        signature_for_position(child, counts);
        fprintf(
            stderr, "dependency [%u,%u,%u,%u] not loaded\n",
            counts[0], counts[1], counts[2], counts[3]
        );
        atomic_store_explicit(&g_fatal, 1, memory_order_relaxed);
        return 0;
    }
    return s->code[tbc_index(child, s)];
}

static Position tbc_position(const CSig *s, uint64_t index) {
    Position position = unrank_position(index >> 1, &s->ranked);
    position.turn = (index & 1) ? BLACK : RED;
    position.reversible_plies = 0;
    return position;
}

/* Expected code of a position from all its children (they must be loaded). */
static uint16_t tbc_expected_code(Position position, MoveList *moves) {
    generate_moves(position, moves);
    if (moves->count == 0) {
        return 1;
    }
    int32_t min_loss = -1;
    int32_t max_win = -1;
    bool any_draw = false;
    for (uint32_t i = 0; i < moves->count; ++i) {
        uint16_t child = tbc_child_code(moves->moves[i].next);
        if (child == 0) {
            any_draw = true;
            continue;
        }
        int32_t d = (int32_t)child - 1;
        if (d & 1) {
            if (d > max_win) max_win = d;
        } else if (min_loss < 0 || d < min_loss) {
            min_loss = d;
        }
    }
    if (min_loss >= 0) {
        return (uint16_t)(min_loss + 2);
    }
    if (any_draw) {
        return 0;
    }
    return (uint16_t)(max_win + 2);
}

static bool tbc_ensure_dependencies(int target, bool keep_target_peers) {
    CSig *t = &g_sigs[target];
    for (int i = 0; i < g_sig_count; ++i) {
        CSig *s = &g_sigs[i];
        if (i == target) {
            continue;
        }
        bool needed = false;
        if (s->pieces < t->pieces) {
            needed = true;
        } else if (s->pieces == t->pieces && s->men + 1 == t->men) {
            const uint8_t *a = s->ranked.count;
            const uint8_t *b = t->ranked.count;
            needed =
                (a[0] + 1 == b[0] && a[1] == b[1] + 1 && a[2] == b[2] && a[3] == b[3]) ||
                (a[2] + 1 == b[2] && a[3] == b[3] + 1 && a[0] == b[0] && a[1] == b[1]);
        }
        if (keep_target_peers && s->pieces == t->pieces) {
            const uint8_t *a = s->ranked.count;
            const uint8_t *b = t->ranked.count;
            if (a[0] == b[2] && a[1] == b[3] && a[2] == b[0] && a[3] == b[1]) {
                needed = true; /* colour mirror */
            }
        }
        if (needed) {
            int loaded = tbc_load(s);
            if (loaded != 1) {
                fprintf(
                    stderr, "dependency [%u,%u,%u,%u] %s\n",
                    s->ranked.count[0], s->ranked.count[1],
                    s->ranked.count[2], s->ranked.count[3],
                    loaded == 0 ? "missing" : "invalid"
                );
                return false;
            }
        } else if (s->pieces == t->pieces && s->code != NULL) {
            tbc_unload(s);
        }
    }
    return true;
}

typedef struct {
    MoveList *moves;
} ThreadScratch;

static MoveList **g_thread_moves = NULL;
static int g_threads = 1;

static MoveList *thread_moves(void) {
#ifdef _OPENMP
    return g_thread_moves[omp_get_thread_num()];
#else
    return g_thread_moves[0];
#endif
}

static void tbc_alloc_thread_moves(void) {
#ifdef _OPENMP
    omp_set_num_threads(g_threads);
#endif
    g_thread_moves = calloc((size_t)g_threads, sizeof(MoveList *));
    for (int i = 0; i < g_threads; ++i) {
        g_thread_moves[i] = calloc(1, sizeof(MoveList));
        if (g_thread_moves[i] == NULL) {
            fprintf(stderr, "out of memory for move lists\n");
            exit(2);
        }
    }
}

/* Push a finalised position (value code) to its in-signature predecessors. */
static void tbc_push(
    const CSig *s,
    uint64_t index,
    uint32_t k,
    uint16_t *code,
    uint8_t *state,
    uint8_t *counter,
    uint32_t *new_max,
    uint64_t *anomalies
) {
    static const int directions[4][2] = {{-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
    Position child = tbc_position(s, index);
    bool child_loses = (k & 1) == 0;
    uint8_t mover = other(child.turn);
    uint32_t mover_bits = mover == RED ? child.red : child.black;
    uint32_t occ = occupied(child);
    uint64_t turn_index = mover == BLACK ? 1 : 0;
    uint32_t remaining = mover_bits;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        uint32_t square_bit = bit_at(square);
        bool king = (child.kings & square_bit) != 0;
        int row;
        int col;
        index_to_coord(square, &row, &col);
        for (int d = 0; d < 4; ++d) {
            int dr = directions[d][0];
            int dc = directions[d][1];
            if (!king) {
                /* A man came from one step behind: red moves to row+1. */
                int back = mover == RED ? -1 : 1;
                if (dr != back) {
                    continue;
                }
            }
            int r = row + dr;
            int c = col + dc;
            while (true) {
                int from = coord_to_index(r, c);
                if (from < 0 || (occ & bit_at(from)) != 0) {
                    break;
                }
                uint32_t from_bit = bit_at(from);
                Position pred = child;
                if (mover == RED) {
                    pred.red = (pred.red & ~square_bit) | from_bit;
                } else {
                    pred.black = (pred.black & ~square_bit) | from_bit;
                }
                if (king) {
                    pred.kings = (pred.kings & ~square_bit) | from_bit;
                }
                pred.turn = mover;
                uint64_t p = rank_position(pred, &s->ranked) * 2 + turn_index;
                uint8_t st = __atomic_load_n(&state[p], __ATOMIC_ACQUIRE);
                if (child_loses) {
                    uint16_t want = (uint16_t)(k + 2);
                    if (st == ST_UNKNOWN) {
                        __atomic_store_n(&code[p], want, __ATOMIC_RELAXED);
                        __atomic_store_n(&state[p], ST_PENDING, __ATOMIC_RELEASE);
                        if (k + 1 > *new_max) *new_max = k + 1;
                    } else if (st == ST_PENDING) {
                        uint16_t have = __atomic_load_n(&code[p], __ATOMIC_RELAXED);
                        if (((have - 1) & 1) == 0) {
                            ++*anomalies; /* pending LOSS with a losing child */
                        } else if (have > want) {
                            __atomic_store_n(&code[p], want, __ATOMIC_RELAXED);
                        }
                    }
                } else if (st == ST_UNKNOWN) {
                    uint8_t old = __atomic_fetch_sub(&counter[p], 1, __ATOMIC_ACQ_REL);
                    if ((old & 0x7f) == 0) {
                        ++*anomalies;
                    } else if ((old & 0x7f) == 1 && (old & 0x80) == 0) {
                        uint16_t have = __atomic_load_n(&code[p], __ATOMIC_RELAXED);
                        uint32_t exit_max = have ? (uint32_t)have - 1 : 0;
                        uint32_t dist = (k > exit_max ? k : exit_max) + 1;
                        if (dist > 65000) {
                            ++*anomalies;
                        }
                        __atomic_store_n(&code[p], (uint16_t)(dist + 1), __ATOMIC_RELAXED);
                        __atomic_store_n(&state[p], ST_PENDING, __ATOMIC_RELEASE);
                        if (dist > *new_max) *new_max = dist;
                    }
                }
                if (!king) {
                    break;
                }
                r += dr;
                c += dc;
            }
        }
    }
}

static bool tbc_build_signature(int target) {
    CSig *s = &g_sigs[target];
    double wall_start = wall_seconds();
    const int64_t n = (int64_t)s->positions;
    uint16_t *code = malloc((size_t)n * 2);
    uint8_t *state = malloc((size_t)n);
    uint8_t *counter = malloc((size_t)n);
    if (code == NULL || state == NULL || counter == NULL) {
        fprintf(stderr, "out of memory for signature arrays\n");
        free(code);
        free(state);
        free(counter);
        return false;
    }
    uint32_t init_max = 0;
    uint64_t init_anomalies = 0;
#pragma omp parallel for schedule(dynamic, 4096) reduction(max:init_max) reduction(+:init_anomalies)
    for (int64_t i = 0; i < n; ++i) {
        MoveList *moves = thread_moves();
        Position position = tbc_position(s, (uint64_t)i);
        generate_moves(position, moves);
        counter[i] = 0;
        if (moves->count == 0) {
            code[i] = 1;
            state[i] = ST_LOCKED;
            continue;
        }
        uint32_t intra = 0;
        int32_t min_loss = -1;
        int32_t max_win = -1;
        bool any_draw = false;
        for (uint32_t m = 0; m < moves->count; ++m) {
            const Move *move = &moves->moves[m];
            if (move->capture_count == 0 && !move->promotes) {
                ++intra;
                continue;
            }
            uint16_t child = tbc_child_code(move->next);
            if (child == 0) {
                any_draw = true;
                continue;
            }
            int32_t d = (int32_t)child - 1;
            if (d & 1) {
                if (d > max_win) max_win = d;
            } else if (min_loss < 0 || d < min_loss) {
                min_loss = d;
            }
        }
        if (intra > 127) {
            ++init_anomalies;
        }
        if (intra == 0) {
            if (min_loss >= 0) {
                code[i] = (uint16_t)(min_loss + 2);
                state[i] = ST_LOCKED;
            } else if (any_draw) {
                code[i] = 0;
                state[i] = ST_DONE;
            } else {
                code[i] = (uint16_t)(max_win + 2);
                state[i] = ST_LOCKED;
            }
        } else {
            counter[i] = (uint8_t)(intra | (any_draw ? 0x80 : 0));
            if (min_loss >= 0) {
                code[i] = (uint16_t)(min_loss + 2);
                state[i] = ST_PENDING;
            } else {
                code[i] = max_win >= 0 ? (uint16_t)(max_win + 1) : 0;
                state[i] = ST_UNKNOWN;
                continue;
            }
        }
        if (state[i] != ST_DONE && (uint32_t)code[i] - 1 > init_max) {
            init_max = (uint32_t)code[i] - 1;
        }
    }
    if (atomic_load_explicit(&g_fatal, memory_order_relaxed) || init_anomalies) {
        fprintf(
            stderr, "init failed (fatal=%d anomalies=%" PRIu64 ")\n",
            atomic_load_explicit(&g_fatal, memory_order_relaxed),
            init_anomalies
        );
        free(code);
        free(state);
        free(counter);
        return false;
    }
    double init_done = wall_seconds();
    uint32_t bound = init_max;
    uint64_t anomalies = 0;
    uint32_t levels = 0;
    for (uint32_t k = 0; k <= bound; ++k) {
        uint32_t level_max = 0;
        uint64_t level_anomalies = 0;
        uint16_t match = (uint16_t)(k + 1);
#pragma omp parallel for schedule(dynamic, 65536) reduction(max:level_max) reduction(+:level_anomalies)
        for (int64_t i = 0; i < n; ++i) {
            uint8_t st = __atomic_load_n(&state[i], __ATOMIC_ACQUIRE);
            if ((st != ST_PENDING && st != ST_LOCKED) ||
                __atomic_load_n(&code[i], __ATOMIC_RELAXED) != match) {
                continue;
            }
            __atomic_store_n(&state[i], ST_DONE, __ATOMIC_RELEASE);
            tbc_push(s, (uint64_t)i, k, code, state, counter, &level_max, &level_anomalies);
        }
        anomalies += level_anomalies;
        if (level_max > bound) {
            bound = level_max;
        }
        ++levels;
    }
    uint64_t wins = 0;
    uint64_t draws = 0;
    uint64_t losses = 0;
    uint32_t max_distance = 0;
    uint64_t leftovers = 0;
#pragma omp parallel for schedule(static) reduction(+:wins,draws,losses,leftovers) reduction(max:max_distance)
    for (int64_t i = 0; i < n; ++i) {
        if (state[i] == ST_UNKNOWN) {
            code[i] = 0;
        } else if (state[i] != ST_DONE) {
            ++leftovers;
        }
        if (code[i] == 0) {
            ++draws;
        } else {
            uint32_t d = (uint32_t)code[i] - 1;
            if (d & 1) ++wins; else ++losses;
            if (d > max_distance) max_distance = d;
        }
    }
    free(state);
    free(counter);
    if (anomalies || leftovers || atomic_load_explicit(&g_fatal, memory_order_relaxed)) {
        fprintf(
            stderr, "retrograde failed: anomalies=%" PRIu64 " leftovers=%" PRIu64 "\n",
            anomalies, leftovers
        );
        free(code);
        return false;
    }
    s->code = code;
    s->wins = wins;
    s->draws = draws;
    s->losses = losses;
    s->max_distance = max_distance;
    if (!tbc_write(s)) {
        fprintf(stderr, "write failed\n");
        return false;
    }
    double wall_end = wall_seconds();
    printf(
        "built [%u,%u,%u,%u] pieces=%u positions=%" PRIu64 " W=%" PRIu64 " D=%" PRIu64
        " L=%" PRIu64 " max_dist=%u levels=%u init_s=%.1f total_s=%.1f peak_ram_mb=%.0f\n",
        s->ranked.count[0], s->ranked.count[1], s->ranked.count[2], s->ranked.count[3],
        s->pieces, s->positions, wins, draws, losses, max_distance, levels,
        init_done - wall_start, wall_end - wall_start,
        (double)peak_ram_bytes() / (1024.0 * 1024.0)
    );
    fflush(stdout);
    return true;
}

static int tbc_command_build(int max_pieces) {
    for (int i = 0; i < g_sig_count; ++i) {
        CSig *s = &g_sigs[i];
        if ((int)s->pieces > max_pieces) {
            break;
        }
        char path[TBC_PATH];
        tbc_path(path, s);
        FILE *probe = fopen(path, "rb");
        if (probe != NULL) {
            fclose(probe);
            printf(
                "exists [%u,%u,%u,%u] (kept; verify checks it)\n",
                s->ranked.count[0], s->ranked.count[1], s->ranked.count[2], s->ranked.count[3]
            );
            fflush(stdout);
            continue;
        }
        if (!tbc_ensure_dependencies(i, false)) {
            return 3;
        }
        if (!tbc_build_signature(i)) {
            return 4;
        }
        /* Keep finished tables of lower piece counts; same-count tables are
         * reloaded on demand by the next signature. */
    }
    printf("build complete through %d pieces\n", max_pieces);
    return 0;
}

/* Full local consistency + colour-mirror check of every stored position. */
static int tbc_command_verify(int min_pieces, int max_pieces) {
    uint64_t total_mismatch = 0;
    uint64_t total_mirror = 0;
    uint64_t total_positions = 0;
    for (int i = 0; i < g_sig_count; ++i) {
        CSig *s = &g_sigs[i];
        if ((int)s->pieces < min_pieces) {
            continue;
        }
        if ((int)s->pieces > max_pieces) {
            break;
        }
        double start = wall_seconds();
        if (!tbc_ensure_dependencies(i, true) || tbc_load(s) != 1) {
            return 3;
        }
        const uint8_t *c = s->ranked.count;
        CSig *mirror = &g_sigs[g_sig_index[c[2]][c[3]][c[0]][c[1]]];
        if (tbc_load(mirror) != 1) {
            return 3;
        }
        const int64_t n = (int64_t)s->positions;
        uint64_t mismatches = 0;
        uint64_t mirror_mismatches = 0;
        uint64_t wins = 0;
        uint64_t draws = 0;
        uint64_t losses = 0;
        uint32_t max_distance = 0;
#pragma omp parallel for schedule(dynamic, 4096) reduction(+:mismatches,mirror_mismatches,wins,draws,losses) reduction(max:max_distance)
        for (int64_t idx = 0; idx < n; ++idx) {
            MoveList *moves = thread_moves();
            Position position = tbc_position(s, (uint64_t)idx);
            uint16_t stored = s->code[idx];
            uint16_t expected = tbc_expected_code(position, moves);
            if (stored != expected) {
                if (mismatches < 5) {
#pragma omp critical
                    fprintf(
                        stderr, "mismatch [%u,%u,%u,%u] idx=%" PRId64 " stored=%u expected=%u\n",
                        c[0], c[1], c[2], c[3], idx, stored, expected
                    );
                }
                ++mismatches;
            }
            Position flipped = rotate_and_swap(position);
            if (mirror->code[tbc_index(flipped, mirror)] != stored) {
                ++mirror_mismatches;
            }
            if (stored == 0) {
                ++draws;
            } else {
                uint32_t d = (uint32_t)stored - 1;
                if (d & 1) ++wins; else ++losses;
                if (d > max_distance) max_distance = d;
            }
        }
        bool header_ok = wins == s->wins && draws == s->draws && losses == s->losses &&
            max_distance == s->max_distance;
        printf(
            "verify [%u,%u,%u,%u] positions=%" PRIu64 " minimax_mismatch=%" PRIu64
            " mirror_mismatch=%" PRIu64 " header_counts=%s time_s=%.1f\n",
            c[0], c[1], c[2], c[3], s->positions, mismatches, mirror_mismatches,
            header_ok ? "ok" : "BAD", wall_seconds() - start
        );
        fflush(stdout);
        total_mismatch += mismatches + (header_ok ? 0 : 1);
        total_mirror += mirror_mismatches;
        total_positions += s->positions;
        if (atomic_load_explicit(&g_fatal, memory_order_relaxed)) {
            return 3;
        }
    }
    printf(
        "verify summary pieces=%d..%d positions=%" PRIu64 " minimax_mismatch=%" PRIu64
        " mirror_mismatch=%" PRIu64 " result=%s\n",
        min_pieces, max_pieces, total_positions, total_mismatch, total_mirror,
        (total_mismatch == 0 && total_mirror == 0) ? "PASS" : "FAIL"
    );
    return (total_mismatch == 0 && total_mirror == 0) ? 0 : 1;
}

/*
 * Compare with the 80-ply tables read at clock 0 (np80 WDL: 0 loss, 1 draw,
 * 2 win).  Rows np80, columns clockless.  2-3 pieces use the in-process
 * exact TB3 (makhos_tb3_init(80, hash_power)).
 */
static int tbc_command_compare_np80(
    int min_pieces,
    int max_pieces,
    const char *tb4_path,
    const char *tb5_path,
    const char *tb6_path,
    int tb3_hash_power
) {
    CompactTablebase compact[3];
    bool have[3] = {false, false, false};
    const char *paths[3] = {tb4_path, tb5_path, tb6_path};
    if (min_pieces <= 3) {
        int result = makhos_tb3_init(80, tb3_hash_power);
        if (result != 0) {
            fprintf(stderr, "tb3 init failed %d\n", result);
            return 3;
        }
    }
    int status = 0;
    for (int pieces = min_pieces; pieces <= max_pieces; ++pieces) {
        CompactTablebase *tb = NULL;
        if (pieces >= 4) {
            int slot = pieces - 4;
            if (!read_compact_tablebase(&compact[slot], paths[slot]) ||
                compact[slot].piece_count != (uint32_t)pieces ||
                compact[slot].no_progress_plies != 80) {
                fprintf(stderr, "cannot read np80 table %s\n", paths[slot]);
                return 3;
            }
            have[slot] = true;
            tb = &compact[slot];
        }
        uint64_t matrix[3][3] = {{0}};
        uint64_t dead_kings_involved = 0;
        for (int i = 0; i < g_sig_count; ++i) {
            CSig *s = &g_sigs[i];
            if ((int)s->pieces != pieces) {
                continue;
            }
            if (tbc_load(s) != 1) {
                return 3;
            }
            const uint8_t *c = s->ranked.count;
            const CompactSignature *cs = NULL;
            if (tb != NULL) {
                int ci = tb->signature_index[c[0]][c[1]][c[2]][c[3]];
                if (ci < 0 || tb->signatures[ci].boards != s->boards) {
                    fprintf(stderr, "np80 signature mismatch\n");
                    return 3;
                }
                cs = &tb->signatures[ci];
            }
            uint64_t local[3][3] = {{0}};
            uint64_t printed = 0;
            const int64_t n = (int64_t)s->positions;
            int64_t probe_failures = 0;
#pragma omp parallel for schedule(dynamic, 8192) reduction(+:probe_failures) if(tb != NULL)
            for (int64_t idx = 0; idx < n; ++idx) {
                uint8_t np80;
                if (cs != NULL) {
                    np80 = get_compact_wdl(cs, (uint64_t)idx >> 1, (idx & 1) ? BLACK : RED, 0);
                } else {
                    Position position = tbc_position(s, (uint64_t)idx);
                    int outcome;
                    int distance;
                    if (makhos_tb3_probe(position.red, position.black, position.kings,
                                         position.turn, 0, &outcome, &distance) != 0) {
                        ++probe_failures;
                        continue;
                    }
                    np80 = (uint8_t)(outcome + 1);
                }
                uint16_t value = s->code[idx];
                uint8_t clockless = value == 0 ? 1 : ((((uint32_t)value - 1) & 1) ? 2 : 0);
#pragma omp atomic
                ++local[np80][clockless];
                if (np80 != 1 && np80 != clockless) {
#pragma omp critical
                    {
                        if (printed < 10) {
                            Position position = tbc_position(s, (uint64_t)idx);
                            fprintf(stderr,
                                "np80-decisive disagreement [%u,%u,%u,%u] idx=%" PRId64
                                " red=%08x black=%08x kings=%08x turn=%u np80=%u clockless_code=%u\n",
                                c[0], c[1], c[2], c[3], idx, position.red, position.black,
                                position.kings, position.turn, np80, value);
                        }
                        ++printed;
                    }
                }
            }
            if (probe_failures) {
                fprintf(stderr, "tb3 probe failures %" PRId64 "\n", probe_failures);
                return 3;
            }
            for (int a = 0; a < 3; ++a) {
                for (int b = 0; b < 3; ++b) {
                    matrix[a][b] += local[a][b];
                }
            }
            (void)dead_kings_involved;
            if (s->pieces == (uint32_t)TBC_MAX_PIECES) {
                tbc_unload(s);
            }
        }
        printf(
            "np80_vs_clockless pieces=%d rows=np80(L,D,W) cols=clockless(L,D,W)"
            " LL=%" PRIu64 " LD=%" PRIu64 " LW=%" PRIu64
            " DL=%" PRIu64 " DD=%" PRIu64 " DW=%" PRIu64
            " WL=%" PRIu64 " WD=%" PRIu64 " WW=%" PRIu64 "\n",
            pieces,
            matrix[0][0], matrix[0][1], matrix[0][2],
            matrix[1][0], matrix[1][1], matrix[1][2],
            matrix[2][0], matrix[2][1], matrix[2][2]
        );
        fflush(stdout);
        if (matrix[0][1] + matrix[0][2] + matrix[2][0] + matrix[2][1] != 0) {
            status = 1;
        }
        if (pieces >= 4) {
            compact_tablebase_destroy(&compact[pieces - 4]);
            have[pieces - 4] = false;
        }
    }
    (void)have;
    return status;
}

/* Print the code of one position given in core.py text notation. */
static int tbc_command_probe(const char *text) {
    Position position;
    if (!parse_position(text, &position)) {
        fprintf(stderr, "bad position\n");
        return 2;
    }
    CSig *s = tbc_sig_for(position);
    uint32_t mine = position.turn == RED ? position.red : position.black;
    if (mine == 0) {
        printf("code=1 result=loss distance=0\n");
        return 0;
    }
    if (s == NULL || tbc_load(s) != 1) {
        fprintf(stderr, "no table for this material\n");
        return 3;
    }
    uint16_t value = s->code[tbc_index(position, s)];
    if (value == 0) {
        printf("code=0 result=draw\n");
    } else {
        uint32_t d = (uint32_t)value - 1;
        printf("code=%u result=%s distance=%u\n", value, (d & 1) ? "win" : "loss", d);
    }
    return 0;
}

int main(int argc, char **argv) {
#if defined(_WIN32)
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
#endif
    setvbuf(stdout, NULL, _IOLBF, 1 << 16);
    if (argc < 3) {
        fprintf(stderr,
            "usage:\n"
            "  makhos_tb_clockless build <dir> <max_pieces 2..6> [threads]\n"
            "  makhos_tb_clockless verify <dir> <min_pieces> <max_pieces> [threads]\n"
            "  makhos_tb_clockless compare-np80 <dir> <min> <max> <tb4> <tb5> <tb6> [threads]\n"
            "  makhos_tb_clockless probe <dir> <position>\n");
        return 2;
    }
    snprintf(g_dir, sizeof(g_dir), "%s", argv[2]);
    tbc_init_signatures();
    (void)now_seconds;
    if (strcmp(argv[1], "build") == 0 && (argc == 4 || argc == 5)) {
        int max_pieces = atoi(argv[3]);
        g_threads = argc == 5 ? atoi(argv[4]) : 6;
        if (max_pieces < 2 || max_pieces > TBC_MAX_PIECES || g_threads < 1 || g_threads > 64) {
            return 2;
        }
        tbc_alloc_thread_moves();
        return tbc_command_build(max_pieces);
    }
    if (strcmp(argv[1], "verify") == 0 && (argc == 5 || argc == 6)) {
        int lo = atoi(argv[3]);
        int hi = atoi(argv[4]);
        g_threads = argc == 6 ? atoi(argv[5]) : 6;
        if (lo < 2 || hi > TBC_MAX_PIECES || lo > hi || g_threads < 1 || g_threads > 64) {
            return 2;
        }
        tbc_alloc_thread_moves();
        return tbc_command_verify(lo, hi);
    }
    if (strcmp(argv[1], "compare-np80") == 0 && (argc == 8 || argc == 9)) {
        int lo = atoi(argv[3]);
        int hi = atoi(argv[4]);
        g_threads = argc == 9 ? atoi(argv[8]) : 6;
        if (lo < 2 || hi > TBC_MAX_PIECES || lo > hi || g_threads < 1 || g_threads > 64) {
            return 2;
        }
        tbc_alloc_thread_moves();
        return tbc_command_compare_np80(lo, hi, argv[5], argv[6], argv[7], 25);
    }
    if (strcmp(argv[1], "probe") == 0 && argc == 4) {
        g_threads = 1;
        tbc_alloc_thread_moves();
        return tbc_command_probe(argv[3]);
    }
    fprintf(stderr, "bad arguments\n");
    return 2;
}
