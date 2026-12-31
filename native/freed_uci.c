/*
 * Pure C17 Standalone UCI Engine for Freed V3.
 *
 * Implements the complete Freed UCI protocol with zero Python dependency:
 *   - uci, isready (non-blocking while searching), setoption, ucinewgame
 *   - position startpos|fen <pos> [moves ...]
 *   - go [depth N] [movetime MS] [btime/wtime/binc/winc/movestogo] [nodes N] [infinite]
 *   - stop, quit, and clean EOF abort during active search
 *   - Dual `.mkbook` / `.mkbook.gz` DOE Opening Book (safe/sharp/sharp-varied)
 *   - SHA-256-verified `.mknnue` loading (when compiled with NNUE)
 *   - Clockless TB2-6 mapping + verification under `invincible2`
 *   - Persistent 1T search & PersistentSmpPool Lazy SMP (Threads > 1)
 */
#define _CRT_SECURE_NO_WARNINGS
#if !defined(_WIN32)
#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "freed_uci.h"
#include "freed_v4_time.h"
#include "freed_bench_suite.h"
#include "freed_book.h"
#include "freed_embedded_net.h"
#include "makhos_format.h"
#include "makhos_os_sync.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#define FREED_DEFAULT_THREADS 1
#define FREED_DEFAULT_HASH_MB 64
#define FREED_MIN_HASH_MB 4
#define FREED_MAX_HASH_MB 1024
#if MAKHOS_V4_DEPTH90
#define FREED_GUI_SEARCH_DEPTH 90
#else
#define FREED_GUI_SEARCH_DEPTH 64
#endif
#define FREED_MAX_SEARCH_DEPTH 94
#define FREED_MAX_PATH_LEN 4096

typedef enum { FREED_RULES_PROJECT = 0, FREED_RULES_INVINCIBLE2 = 1 } FreedRulesProfile;

typedef struct {
    int depth;
    int time_ms; /* 0 means untimed */
    int soft_time_ms; /* 0 means no soft limit */
    uint64_t max_nodes;
    bool is_infinite;
    bool has_depth;
} FreedGoLimits;

typedef struct {
    MakhosHistoryEntry *items;
    uint32_t count;
    uint32_t capacity;
} FreedHistory;

typedef struct FreedUciSession FreedUciSession;

typedef struct {
    FreedUciSession *session;
    void *handle;
    bool is_smp;
    Position root;
    MakhosHistoryEntry *history_copy;
    uint32_t history_count;
    FreedGoLimits limits;
    int threads;
    int hash_mb;
    FreedRulesProfile rules;
    bool streamed_depths[MAKHOS_SEARCH_MAX_PLY + 2];
} FreedSearchJob;

struct FreedUciSession {
    const FreedTierOps *ops;
    MakhosOsMutex out_lock;

    /* Configuration */
    int threads;
    int max_threads;
    int hash_mb;
    FreedRulesProfile rules;
    bool own_book;
    FreedBook *book;
    FreedBookMode book_mode;
    uint32_t book_seed;
    uint64_t book_rng_state;
    char nnue_model_path[FREED_MAX_PATH_LEN];
    char startup_nnue_model_path[FREED_MAX_PATH_LEN];
    char clockless_tb_dir[FREED_MAX_PATH_LEN];

    /* Active engine handles (recreated only when threads/hash change) */
    void *search_handle;
    int search_handle_hash_power;
    void *smp_handle;
    int smp_handle_threads;
    uint64_t smp_handle_tt_entries;
    void *tbc_set;
    char tbc_loaded_dir[FREED_MAX_PATH_LEN];
    bool tbc_verified;
    bool skip_tb_verify;
    bool nnue_loaded;
    bool nnue_blocked; /* Rejected override: retain the active model but refuse play until reset. */

    /* Position & repetition history */
    bool state_valid;
    Position state;
    FreedHistory history;

    /* Background search state */
    bool search_running;
    MakhosOsThread search_thread;
    MakhosOsMutex active_lock;
    void *active_handle;
    bool active_is_smp;
    _Atomic bool stop_requested;
};

static int freed_cpu_count(void) {
#if defined(_WIN32)
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return (int)(info.dwNumberOfProcessors > 0 ? info.dwNumberOfProcessors : 1);
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
#endif
}

static uint64_t freed_seed_now(void) {
    makhos_os_monotonic_init();
    uint64_t t = (uint64_t)makhos_os_monotonic_ticks();
    if (t == 0U) t = UINT64_C(0x9E3779B97F4A7C15);
    return t ^ (t >> 17) ^ UINT64_C(0xD6E8FEB86659FD93);
}

static Position freed_initial_position(void) {
    Position p;
    memset(&p, 0, sizeof(p));
    p.red = UINT32_C(0x000000FF);
    p.black = UINT32_C(0xFF000000);
    p.kings = 0U;
    p.turn = BLACK;
    p.reversible_plies = 0U;
    return p;
}

static int freed_piece_count(Position p) {
    uint32_t occ = p.red | p.black;
    int c = 0;
    while (occ != 0U) {
        occ &= occ - 1U;
        ++c;
    }
    return c;
}

static int freed_no_progress_plies(FreedRulesProfile rules) {
    return rules == FREED_RULES_INVINCIBLE2 ? MAKHOS_NO_PROGRESS_OFF : 80;
}

static int freed_repetition_limit(FreedRulesProfile rules) {
    (void)rules;
    return 3;
}

static const char *freed_rules_name(FreedRulesProfile rules) {
    return rules == FREED_RULES_INVINCIBLE2 ? "invincible2" : "project";
}

static void uci_send(FreedUciSession *s, const char *fmt, ...) {
    char buf[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    makhos_os_mutex_lock(&s->out_lock);
    fputs(buf, stdout);
    fputc('\n', stdout);
    fflush(stdout);
    makhos_os_mutex_unlock(&s->out_lock);
}

static void history_clear(FreedHistory *h) {
    h->count = 0U;
}

static void history_free(FreedHistory *h) {
    free(h->items);
    h->items = NULL;
    h->count = 0U;
    h->capacity = 0U;
}

static bool history_add(FreedHistory *h, Position p) {
    for (uint32_t i = 0U; i < h->count; ++i) {
        if (h->items[i].red == p.red && h->items[i].black == p.black &&
            h->items[i].kings == p.kings && h->items[i].turn == p.turn) {
            if (h->items[i].count < 255U) h->items[i].count++;
            return true;
        }
    }
    if (h->count == h->capacity) {
        uint32_t next_cap = h->capacity == 0U ? 64U : h->capacity * 2U;
        MakhosHistoryEntry *grown = realloc(h->items, (size_t)next_cap * sizeof(*grown));
        if (grown == NULL) return false;
        h->items = grown;
        h->capacity = next_cap;
    }
    MakhosHistoryEntry *e = &h->items[h->count++];
    e->red = p.red;
    e->black = p.black;
    e->kings = p.kings;
    e->turn = p.turn;
    e->count = 1U;
    e->reserved[0] = 0U;
    e->reserved[1] = 0U;
    return true;
}

static uint32_t history_lookup(const FreedHistory *h, Position p) {
    for (uint32_t i = 0U; i < h->count; ++i) {
        if (h->items[i].red == p.red && h->items[i].black == p.black &&
            h->items[i].kings == p.kings && h->items[i].turn == p.turn) {
            return h->items[i].count;
        }
    }
    return 0U;
}

static void str_tolower_inplace(char *s) {
    for (; *s != '\0'; ++s) {
        *s = (char)tolower((unsigned char)*s);
    }
}

static bool parse_int_strict(const char *text, int64_t min_v, int64_t max_v, int64_t *out) {
    if (text == NULL || text[0] == '\0') return false;
    char *end = NULL;
    long long v = strtoll(text, &end, 10);
    if (end == text || *end != '\0' || v < min_v || v > max_v) return false;
    *out = (int64_t)v;
    return true;
}

#ifndef MAKHOS_V4_CLOCK_GUARD
#error "MAKHOS_V4_CLOCK_GUARD must be defined by freed_v4_time.h"
#endif
#ifndef MAKHOS_EARLY_TIME
#error "MAKHOS_EARLY_TIME must be defined by freed_v4_time.h"
#endif

static void allocate_smart_time_v2(int my_time_ms, int my_inc_ms, bool has_mtg, int moves_to_go,
                                   int pieces, bool clock_off, bool has_tb, int *out_soft_ms,
                                   int *out_max_ms) {
    if (my_time_ms <= 0) {
#if MAKHOS_V4_CLOCK_GUARD
        *out_soft_ms = 1;
        *out_max_ms = 1;
#else
        *out_soft_ms = 50;
        *out_max_ms = 100;
#endif
        return;
    }
    double mtg;
    double opt_ratio;
    double cap_frac = 0.38;
    if (has_mtg && moves_to_go > 0) {
        mtg = (double)(moves_to_go < 4 ? 4 : moves_to_go);
        opt_ratio = 0.78;
#if MAKHOS_EARLY_TIME_V2
    } else if (clock_off && has_tb) {
        if (pieces >= 13) {
            mtg = 6.0;
            opt_ratio = 0.90;
        } else if (pieces >= 11) {
            mtg = 5.2;
            opt_ratio = 0.88;
        } else if (pieces >= 9) {
            mtg = 4.0;
            opt_ratio = 0.88;
        } else {
            mtg = 4.4;
            opt_ratio = 0.80;
        }
        cap_frac = 0.45;
#endif
    } else if (pieces >= 11) {
        mtg = 11.0;
        opt_ratio = 0.84;
    } else if (pieces >= 9) {
        mtg = 9.5;
        opt_ratio = 0.78;
    } else if (clock_off) {
        mtg = 6.5;
        opt_ratio = 0.80;
    } else {
        mtg = 11.5;
        opt_ratio = 0.62;
    }
    double buffer_ms = my_time_ms * 0.10;
    if (buffer_ms > 140.0) buffer_ms = 140.0;
    double usable_ms = my_time_ms - buffer_ms;
    if (usable_ms < 40.0) usable_ms = 40.0;
    double target_ms = (usable_ms / mtg) + (double)my_inc_ms * 0.85;
    double opt_ms = target_ms * opt_ratio;
    double cap_a = target_ms * 2.45;
    double cap_b = usable_ms * cap_frac;
    double hard_cap = cap_a < cap_b ? cap_a : cap_b;
    int max_ms = (int)hard_cap;
    if (max_ms < 25) max_ms = 25;
    int soft_ms = (int)opt_ms;
    if (soft_ms < 15) soft_ms = 15;
#if MAKHOS_V4_CLOCK_GUARD
    {
        int ceiling = my_time_ms - 100;
        int frac_cap = my_time_ms / 8;
        if (ceiling < frac_cap) ceiling = frac_cap;
        if (ceiling < 1) ceiling = 1;
        if (max_ms > ceiling) max_ms = ceiling;
    }
#endif
    if (max_ms > MAKHOS_MAX_SEARCH_TIME_MS) max_ms = MAKHOS_MAX_SEARCH_TIME_MS;
    if (soft_ms > max_ms) soft_ms = max_ms;
    *out_soft_ms = soft_ms;
    *out_max_ms = max_ms;
}

static int compute_hash_power(const FreedTierOps *ops, int hash_mb) {
    uint64_t entry_bytes = ops->tt_entry_bytes();
    if (entry_bytes == 0U) entry_bytes = 16U;
    uint64_t max_entries = ((uint64_t)hash_mb * UINT64_C(1024) * UINT64_C(1024)) / entry_bytes;
    int power = 12;
    while (power < 24 && (UINT64_C(1) << (power + 1)) <= max_entries) {
        ++power;
    }
    return power;
}

static uint64_t compute_smp_tt_entries(const FreedTierOps *ops, int hash_mb) {
    uint64_t entry_bytes = ops->tt_entry_bytes();
    if (entry_bytes == 0U) entry_bytes = 16U;
    uint64_t entries = ((uint64_t)hash_mb * UINT64_C(1024) * UINT64_C(1024)) / entry_bytes;
    entries &= ~UINT64_C(3);
    if (entries < UINT64_C(4096)) entries = UINT64_C(4096);
    return entries;
}

static void destroy_engine_handles(FreedUciSession *s) {
    if (s->search_handle != NULL) {
        s->ops->search_destroy(s->search_handle);
        s->search_handle = NULL;
        s->search_handle_hash_power = 0;
    }
    if (s->smp_handle != NULL) {
        s->ops->smp_destroy(s->smp_handle);
        s->smp_handle = NULL;
        s->smp_handle_threads = 0;
        s->smp_handle_tt_entries = 0U;
    }
}

static void release_tbc(FreedUciSession *s) {
    if (s->tbc_set != NULL && s->ops->tbc_release != NULL) {
        s->ops->tbc_release(s->tbc_set);
    }
    s->tbc_set = NULL;
    s->tbc_loaded_dir[0] = '\0';
    s->tbc_verified = false;
}

static const char *nnue_default(void) {
    return freed_embedded_net_size() ? "<embedded>" : "<empty>";
}

/* The host resolves discovery only for external-only binaries. Explicit files
 * are never retried as embedded. Both paths verify the pin even after load. */
static int load_selected_net(const FreedTierOps *ops, const char *path, char *error, size_t size) {
    int rc;
    if (path != NULL && *path) {
        rc = ops->nnue_load_model(path);
    } else if (freed_embedded_net_size()) {
        rc = ops->nnue_load_model_memory(freed_embedded_net_data(), freed_embedded_net_size());
    } else {
        snprintf(error, size,
                 "NNUE model not loaded (run 'make net' or pass --nnue-model / NnueFile)");
        return 2;
    }
    if (rc != 0) {
        const char *hint = freed_embedded_net_size()
                               ? "omit --nnue-model or setoption name NnueFile value <embedded>"
                               : "provide the pinned file via --nnue-model or NnueFile";
        snprintf(error, size, "NNUE load failed (code %d): %s; %s", rc, ops->nnue_last_error(),
                 hint);
    }
    return rc;
}

static bool select_nnue(FreedUciSession *s, const char *path) {
    char error[512];
    s->nnue_blocked = load_selected_net(s->ops, path, error, sizeof(error)) != 0;
    if (s->nnue_blocked) {
        uci_send(s, "info string error: %s", error);
        return false;
    }
    if (!s->nnue_loaded) {
        s->nnue_loaded = true;
        uci_send(s, "info string nnue loaded %s (%s)", *path ? path : "<embedded>",
                 s->ops->nnue_feature_abi());
    } else if (*path) {
        uci_send(s, "info string nnue file verified, identical to active net");
    } else {
        uci_send(s, "info string nnue active <embedded>");
    }
    return true;
}

static bool ensure_nnue_loaded(FreedUciSession *s) {
    if (!s->ops->nnue_compiled) return true;
    if (s->nnue_blocked) {
        uci_send(s, "info string error: NNUE selection rejected; reset NnueFile to %s",
                 freed_embedded_net_size() ? "<embedded>" : "a valid pinned file");
        return false;
    }
    return s->nnue_loaded || select_nnue(s, s->nnue_model_path);
}

static bool ensure_tbc_loaded(FreedUciSession *s, bool emit_status) {
    if (s->rules != FREED_RULES_INVINCIBLE2) return true;
    if (s->clockless_tb_dir[0] == '\0') return true;
    if (!s->ops->tb_clockless_compiled || s->ops->tbc_open == NULL) return true;
    if (s->tbc_set != NULL && strcmp(s->tbc_loaded_dir, s->clockless_tb_dir) == 0) {
        return true;
    }
    release_tbc(s);
    int32_t failed_key = -1;
    void *set = NULL;
    int32_t rc = s->ops->tbc_open(s->clockless_tb_dir, 6U, &set, &failed_key);
    if (rc != MK_EG_OK || set == NULL) {
        if (emit_status) {
            uci_send(s, "info string error: clockless TB2-6 open failed (code %d key %d): %s",
                     (int)rc, (int)failed_key, s->clockless_tb_dir);
        }
        return false;
    }
    uint32_t sigs = s->ops->tbc_signature_count(set);
    if (s->skip_tb_verify) {
        s->tbc_set = set;
        snprintf(s->tbc_loaded_dir, sizeof(s->tbc_loaded_dir), "%s", s->clockless_tb_dir);
        s->tbc_verified = false;
        if (emit_status) {
            uci_send(s, "info string clockless TB2-6 ready (%u signatures, verify skipped) from %s",
                     sigs, s->clockless_tb_dir);
        }
        return true;
    }
    for (uint32_t i = 0U; i < sigs; ++i) {
        int32_t vrc = s->ops->tbc_verify(set, i);
        if (vrc != MK_EG_OK) {
            s->ops->tbc_release(set);
            if (emit_status) {
                uci_send(s,
                         "info string error: clockless TB2-6 verify failed on index %u (code %d)",
                         i, (int)vrc);
            }
            return false;
        }
    }
    s->tbc_set = set;
    snprintf(s->tbc_loaded_dir, sizeof(s->tbc_loaded_dir), "%s", s->clockless_tb_dir);
    s->tbc_verified = true;
    if (emit_status) {
        uci_send(s, "info string clockless TB2-6 ready (%u signatures) from %s", sigs,
                 s->clockless_tb_dir);
    }
    return true;
}

static bool ensure_search_handle(FreedUciSession *s, int threads, int hash_mb, void **out_handle,
                                 bool *out_is_smp) {
    if (threads > 1 && s->ops->lazy_smp_compiled && s->ops->smp_create != NULL) {
        uint64_t entries = compute_smp_tt_entries(s->ops, hash_mb);
        if (s->smp_handle == NULL || s->smp_handle_threads != threads ||
            s->smp_handle_tt_entries != entries) {
            if (s->smp_handle != NULL) {
                s->ops->smp_destroy(s->smp_handle);
                s->smp_handle = NULL;
            }
            s->smp_handle = s->ops->smp_create(threads, entries);
            if (s->smp_handle == NULL) return false;
            s->smp_handle_threads = threads;
            s->smp_handle_tt_entries = entries;
        }
        *out_handle = s->smp_handle;
        *out_is_smp = true;
        return true;
    }

    int hp = compute_hash_power(s->ops, hash_mb);
    if (s->search_handle == NULL || s->search_handle_hash_power != hp) {
        if (s->search_handle != NULL) {
            s->ops->search_destroy(s->search_handle);
            s->search_handle = NULL;
        }
        s->search_handle = s->ops->search_create(hp);
        if (s->search_handle == NULL) return false;
        s->search_handle_hash_power = hp;
    }
    *out_handle = s->search_handle;
    *out_is_smp = false;
    return true;
}

static void attach_active_tb(FreedUciSession *s, void *handle, bool is_smp,
                             FreedRulesProfile rules) {
    const MakhosTBSet *tb_set =
        (rules == FREED_RULES_INVINCIBLE2 && s->tbc_set != NULL && s->ops->tbc_probe != NULL)
            ? (const MakhosTBSet *)s->tbc_set
            : NULL;
    FreedTBProbeFn probe = tb_set != NULL ? s->ops->tbc_probe : NULL;
    uint32_t horizon = tb_set != NULL ? (uint32_t)MAKHOS_NO_PROGRESS_OFF : 0U;
    uint32_t max_pieces = tb_set != NULL ? 6U : 0U;
    if (is_smp) {
        if (s->ops->smp_attach_tb != NULL) {
            s->ops->smp_attach_tb(handle, tb_set, probe, horizon, max_pieces);
        }
    } else if (s->ops->search_attach_tb != NULL) {
        s->ops->search_attach_tb(handle, tb_set, probe, horizon, max_pieces);
    }
}

static void format_pv_line(char *dst, size_t dst_size, const MakhosPackedMove *pv,
                           uint32_t pv_len) {
    dst[0] = '\0';
    size_t off = 0U;
    for (uint32_t i = 0U; i < pv_len && off + 2U < dst_size; ++i) {
        char mv[96];
        freed_format_packed_move(&pv[i], mv, sizeof(mv));
        if (mv[0] == '\0') break;
        int n = snprintf(dst + off, dst_size - off, "%s%s", i == 0U ? "" : " ", mv);
        if (n < 0 || (size_t)n >= dst_size - off) break;
        off += (size_t)n;
    }
}

static void on_search_info(int depth, int score, uint64_t nodes, uint32_t elapsed_ms,
                           const MakhosPackedMove *pv, uint8_t pv_length, void *user_data) {
    FreedSearchJob *job = user_data;
    if (depth >= 0 && depth <= MAKHOS_SEARCH_MAX_PLY) {
        job->streamed_depths[depth] = true;
    }
    if (atomic_load_explicit(&job->session->stop_requested, memory_order_acquire) &&
        job->handle != NULL) {
        if (job->is_smp) {
            job->session->ops->smp_request_stop(job->handle);
        } else {
            job->session->ops->search_request_stop(job->handle);
        }
    }
    uint64_t denom = elapsed_ms > 0U ? (uint64_t)elapsed_ms : 1U;
    uint64_t nps = (nodes * UINT64_C(1000)) / denom;
    char pv_buf[2048];
    format_pv_line(pv_buf, sizeof(pv_buf), pv, (uint32_t)pv_length);
    if (pv_buf[0] != '\0') {
        uci_send(job->session,
                 "info depth %d score cp %d nodes %" PRIu64 " nps %" PRIu64 " time %" PRIu32
                 " pv %s",
                 depth, score, nodes, nps, elapsed_ms, pv_buf);
    } else {
        uci_send(job->session,
                 "info depth %d score cp %d nodes %" PRIu64 " nps %" PRIu64 " time %" PRIu32, depth,
                 score, nodes, nps, elapsed_ms);
    }
}

static const char *wdl_text_for_search(FreedUciSession *s, Position root, FreedRulesProfile rules,
                                       int32_t score) {
    if (rules == FREED_RULES_INVINCIBLE2 && s->tbc_set != NULL &&
        (s->ops->tbc_probe_root7 != NULL || s->ops->tbc_probe != NULL) &&
        freed_piece_count(root) <= 7) {
        MakhosEndgamePosition ep = {root.red, root.black, root.kings, root.turn, 0U};
        MakhosTBProbe pr;
        memset(&pr, 0, sizeof(pr));
        pr.struct_size = sizeof(pr);
        pr.version = MAKHOS_ENDGAME_API_V1;
        int32_t rc = s->ops->tbc_probe_root7 != NULL
                         ? s->ops->tbc_probe_root7((MakhosTBSet *)s->tbc_set, &ep, &pr)
                         : s->ops->tbc_probe((const MakhosTBSet *)s->tbc_set, &ep, &pr);
        if (rc == MK_EG_OK) {
            if (pr.outcome > 0) return "WIN";
            if (pr.outcome < 0) return "LOSS";
            return "DRAW";
        }
    }
    if (score >= 400000) return "WIN";
    if (score <= -400000) return "LOSS";
    return "UNKNOWN";
}

static MAKHOS_OS_THREAD_RET search_worker_main(void *arg) {
    FreedSearchJob *job = arg;
    FreedUciSession *s = job->session;

    if (job->rules == FREED_RULES_INVINCIBLE2 && s->clockless_tb_dir[0] != '\0' &&
        !ensure_tbc_loaded(s, true)) {
        uci_send(s, "bestmove (none)");
        free(job->history_copy);
        free(job);
        MAKHOS_OS_THREAD_RETURN_ZERO;
    }

    void *handle = NULL;
    bool is_smp = false;
    if (!ensure_search_handle(s, job->threads, job->hash_mb, &handle, &is_smp)) {
        uci_send(s, "info string error: failed to allocate search context");
        uci_send(s, "bestmove (none)");
        free(job->history_copy);
        free(job);
        MAKHOS_OS_THREAD_RETURN_ZERO;
    }

    attach_active_tb(s, handle, is_smp, job->rules);

    uint64_t before_cnt[3] = {0U, 0U, 0U};
    uint64_t before_dec = 0U;
    bool tb_attached = (job->rules == FREED_RULES_INVINCIBLE2 && s->tbc_set != NULL);
    if (tb_attached) {
        if (is_smp && s->ops->smp_tb_counters != NULL) {
            s->ops->smp_tb_counters(handle, before_cnt);
            before_dec = s->ops->smp_tb_decisive_cutoffs(handle);
        } else if (!is_smp && s->ops->search_tb_counters != NULL) {
            s->ops->search_tb_counters(handle, before_cnt);
            before_dec = s->ops->search_tb_decisive_cutoffs(handle);
        }
    }

    if (is_smp) {
        s->ops->smp_set_soft_time_ms(handle, job->limits.soft_time_ms);
        s->ops->smp_set_max_nodes(handle, job->limits.max_nodes);
        s->ops->smp_set_info_callback(handle, on_search_info, job);
    } else {
        s->ops->search_set_soft_time_ms(handle, job->limits.soft_time_ms);
        s->ops->search_set_max_nodes(handle, job->limits.max_nodes);
        s->ops->search_set_info_callback(handle, on_search_info, job);
    }

    job->handle = handle;
    job->is_smp = is_smp;
    makhos_os_mutex_lock(&s->active_lock);
    s->active_handle = handle;
    s->active_is_smp = is_smp;
    bool early_stop = atomic_load_explicit(&s->stop_requested, memory_order_acquire);
    makhos_os_mutex_unlock(&s->active_lock);
    if (early_stop) {
        /* Complete depth 1 so stop/EOF arriving before prepare_native_search
         * returns a legal bestmove immediately instead of hanging in infinite. */
        job->limits.depth = 1;
        job->limits.time_ms = 0;
        job->limits.soft_time_ms = 0;
        job->limits.max_nodes = 0U;
    }

    MakhosSearchResult result;
    memset(&result, 0, sizeof(result));
    int no_prog = freed_no_progress_plies(job->rules);
    int rep_lim = freed_repetition_limit(job->rules);
    int rc;
    if (is_smp) {
        rc = s->ops->smp_run(handle, job->root.red, job->root.black, job->root.kings,
                             (int)job->root.turn, (int)job->root.reversible_plies,
                             job->limits.depth, job->limits.time_ms, no_prog, rep_lim,
                             job->history_copy, job->history_count, &result);
    } else {
        rc = s->ops->search_run(handle, job->root.red, job->root.black, job->root.kings,
                                (int)job->root.turn, (int)job->root.reversible_plies,
                                job->limits.depth, job->limits.time_ms, no_prog, rep_lim,
                                job->history_copy, job->history_count, &result);
    }

    makhos_os_mutex_lock(&s->active_lock);
    s->active_handle = NULL;
    s->active_is_smp = false;
    makhos_os_mutex_unlock(&s->active_lock);

    if (is_smp) {
        s->ops->smp_set_info_callback(handle, NULL, NULL);
    } else {
        s->ops->search_set_info_callback(handle, NULL, NULL);
    }

    if (rc != 0) {
        uci_send(s, "info string error: native search failed (status %d)", rc);
        uci_send(s, "bestmove (none)");
    } else {
        if (result.depth > MAKHOS_SEARCH_MAX_PLY || !job->streamed_depths[result.depth]) {
            uint64_t denom = result.elapsed_ms > 0U ? (uint64_t)result.elapsed_ms : 1U;
            uint64_t nps = (result.nodes * UINT64_C(1000)) / denom;
            char pv_buf[2048];
            format_pv_line(pv_buf, sizeof(pv_buf), result.pv, result.pv_len);
            if (pv_buf[0] != '\0') {
                uci_send(s,
                         "info depth %u score cp %d nodes %" PRIu64 " nps %" PRIu64 " time %" PRIu32
                         " pv %s",
                         result.depth, result.score, result.nodes, nps, result.elapsed_ms, pv_buf);
            } else {
                uci_send(
                    s, "info depth %u score cp %d nodes %" PRIu64 " nps %" PRIu64 " time %" PRIu32,
                    result.depth, result.score, result.nodes, nps, result.elapsed_ms);
            }
        }
        if (is_smp && s->ops->smp_aggregate_nodes != NULL) {
            uint64_t agg_nodes = s->ops->smp_aggregate_nodes(handle);
            uci_send(s,
                     "info string smp_stats agg_nodes %" PRIu64 " leader_nodes %" PRIu64
                     " depth %u time %" PRIu32,
                     agg_nodes, result.nodes, result.depth, result.elapsed_ms);
        }
        uci_send(s, "info string wdl %s",
                 wdl_text_for_search(s, job->root, job->rules, result.score));
        if (tb_attached) {
            uint64_t after_cnt[3] = {0U, 0U, 0U};
            uint64_t after_dec = 0U;
            if (is_smp && s->ops->smp_tb_counters != NULL) {
                s->ops->smp_tb_counters(handle, after_cnt);
                after_dec = s->ops->smp_tb_decisive_cutoffs(handle);
            } else if (!is_smp && s->ops->search_tb_counters != NULL) {
                s->ops->search_tb_counters(handle, after_cnt);
                after_dec = s->ops->search_tb_decisive_cutoffs(handle);
            }
            uci_send(s,
                     "info string tablebase probes %" PRIu64 " draws %" PRIu64 " decisive %" PRIu64
                     " errors %" PRIu64,
                     after_cnt[0] - before_cnt[0], after_cnt[1] - before_cnt[1],
                     after_dec - before_dec, after_cnt[2] - before_cnt[2]);
        }
        char best_buf[96];
        freed_format_packed_move(&result.best_move, best_buf, sizeof(best_buf));
        uci_send(s, "bestmove %s", best_buf[0] != '\0' ? best_buf : "(none)");
    }

    free(job->history_copy);
    free(job);
    MAKHOS_OS_THREAD_RETURN_ZERO;
}

static void request_stop(FreedUciSession *s) {
    atomic_store_explicit(&s->stop_requested, true, memory_order_release);
    makhos_os_mutex_lock(&s->active_lock);
    if (s->active_handle != NULL) {
        if (s->active_is_smp) {
            s->ops->smp_request_stop(s->active_handle);
        } else {
            s->ops->search_request_stop(s->active_handle);
        }
    }
    makhos_os_mutex_unlock(&s->active_lock);
}

static void finish_search(FreedUciSession *s) {
    if (s->search_running) {
        (void)makhos_os_thread_join(&s->search_thread);
        s->search_running = false;
    }
}

static char *next_token(char **cursor) {
    char *p = *cursor;
    while (*p != '\0' && isspace((unsigned char)*p))
        ++p;
    if (*p == '\0') {
        *cursor = p;
        return NULL;
    }
    char *start = p;
    while (*p != '\0' && !isspace((unsigned char)*p))
        ++p;
    if (*p != '\0') {
        *p = '\0';
        ++p;
    }
    *cursor = p;
    return start;
}

static void trim_trailing_ws(char *s) {
    size_t n = strlen(s);
    while (n > 0U && isspace((unsigned char)s[n - 1U])) {
        s[--n] = '\0';
    }
}

static void cmd_uci(FreedUciSession *s) {
    uci_send(s, "id name Freed %s (%s)", FREED_VERSION_TEXT, s->ops->tier_name);
    uci_send(s, "id author 1112eee2");
    uci_send(s, "option name Threads type spin default %d min 1 max %d", s->threads,
             s->max_threads);
    uci_send(s, "option name Hash type spin default %d min %d max %d", s->hash_mb,
             FREED_MIN_HASH_MB, FREED_MAX_HASH_MB);
    uci_send(s, "option name Rules type combo default %s var project var invincible2",
             freed_rules_name(s->rules));
    uci_send(s, "option name OwnBook type check default %s", s->own_book ? "true" : "false");
    uci_send(s, "option name BookFile type string default <empty>");
    uci_send(s, "option name BookMode type combo default %s var safe var sharp var sharp-varied",
             freed_book_mode_name(s->book_mode));
    uci_send(s, "option name BookSeed type spin default %u min 0 max 2147483647", s->book_seed);
    uci_send(s, "option name NnueFile type string default %s", nnue_default());
    uci_send(s, "option name ClocklessTbDir type string default <empty>");
    uci_send(s, "uciok");
}

static void cmd_isready(FreedUciSession *s) {
    (void)ensure_nnue_loaded(s);
    if (s->rules == FREED_RULES_INVINCIBLE2 && s->clockless_tb_dir[0] != '\0') {
        (void)ensure_tbc_loaded(s, true);
    }
    uci_send(s, "readyok");
}

static void cmd_setoption(FreedUciSession *s, char *rest) {
    char *kw = next_token(&rest);
    if (kw == NULL || strcmp(kw, "name") != 0) {
        uci_send(s, "info string error: use setoption name <Option> value <Value>");
        return;
    }
    char *opt_name = next_token(&rest);
    char *val_kw = next_token(&rest);
    if (opt_name == NULL || val_kw == NULL || strcmp(val_kw, "value") != 0) {
        uci_send(s, "info string error: use setoption name <Option> value <Value>");
        return;
    }
    char orig_name[128];
    snprintf(orig_name, sizeof(orig_name), "%s", opt_name);
    str_tolower_inplace(opt_name);

    while (*rest != '\0' && isspace((unsigned char)*rest))
        ++rest;
    trim_trailing_ws(rest);

    if (strcmp(opt_name, "bookfile") == 0 || strcmp(opt_name, "bookpath") == 0) {
        char lowered[128];
        snprintf(lowered, sizeof(lowered), "%s", rest);
        str_tolower_inplace(lowered);
        if (rest[0] == '\0' || strcmp(lowered, "none") == 0 || strcmp(lowered, "<empty>") == 0) {
            freed_book_free(s->book);
            s->book = NULL;
            uci_send(s, "info string book unloaded");
            return;
        }
        char err[256] = "";
        FreedBook *loaded = freed_book_load(rest, err, sizeof(err));
        freed_book_free(s->book);
        s->book = loaded;
        if (loaded == NULL) {
            uci_send(s, "info string error: BookFile load failed: %s", err);
        } else {
            uci_send(s, "info string book loaded %zu positions from %s",
                     freed_book_entry_count(loaded), freed_book_path(loaded));
        }
        return;
    }
    if (strcmp(opt_name, "nnuefile") == 0) {
        if (!s->ops->nnue_compiled) {
            uci_send(s, "info string error: NNUE not compiled");
            return;
        }
        char lowered[16];
        snprintf(lowered, sizeof(lowered), "%s", rest);
        str_tolower_inplace(lowered);
        bool reset = !*rest || strcmp(lowered, "none") == 0 || strcmp(lowered, "<empty>") == 0 ||
                     strcmp(lowered, "\"\"") == 0 ||
                     (freed_embedded_net_size() && strcmp(lowered, "<embedded>") == 0);
        if (reset && !freed_embedded_net_size()) {
            snprintf(s->nnue_model_path, sizeof(s->nnue_model_path), "%s",
                     s->startup_nnue_model_path);
            s->nnue_blocked = false;
            if (s->nnue_model_path[0] != '\0') {
                uci_send(s, "info string nnue path restored to %s", s->nnue_model_path);
            } else {
                uci_send(s, "info string nnue path cleared");
            }
        } else {
            (void)select_nnue(s, reset ? "" : rest);
        }
        return;
    }
    if (strcmp(opt_name, "clocklesstbdir") == 0) {
        char lowered[128];
        snprintf(lowered, sizeof(lowered), "%s", rest);
        str_tolower_inplace(lowered);
        if (rest[0] == '\0' || strcmp(lowered, "none") == 0 || strcmp(lowered, "<empty>") == 0) {
            release_tbc(s);
            s->clockless_tb_dir[0] = '\0';
            uci_send(s, "info string clockless TB2-6 unloaded");
        } else {
            snprintf(s->clockless_tb_dir, sizeof(s->clockless_tb_dir), "%s", rest);
            uci_send(s, "info string clockless TB2-6 dir %s", s->clockless_tb_dir);
        }
        return;
    }

    char *val = next_token(&rest);
    if (val == NULL || next_token(&rest) != NULL) {
        uci_send(s, "info string error: invalid value for option %s", orig_name);
        return;
    }
    if (strcmp(opt_name, "threads") == 0) {
        int64_t v = 0;
        if (!parse_int_strict(val, 1, s->max_threads, &v)) {
            uci_send(s, "info string error: Threads must be an integer in 1..%d", s->max_threads);
            return;
        }
        s->threads = (int)v;
        return;
    }
    if (strcmp(opt_name, "hash") == 0) {
        int64_t v = 0;
        if (!parse_int_strict(val, FREED_MIN_HASH_MB, FREED_MAX_HASH_MB, &v)) {
            uci_send(s, "info string error: Hash must be an integer in %d..%d", FREED_MIN_HASH_MB,
                     FREED_MAX_HASH_MB);
            return;
        }
        s->hash_mb = (int)v;
        return;
    }
    if (strcmp(opt_name, "rules") == 0) {
        str_tolower_inplace(val);
        if (strcmp(val, "project") == 0) {
            s->rules = FREED_RULES_PROJECT;
            uci_send(s, "info string rules project");
        } else if (strcmp(val, "invincible2") == 0) {
            s->rules = FREED_RULES_INVINCIBLE2;
            uci_send(s, "info string rules invincible2");
        } else {
            uci_send(s, "info string error: Rules must be one of project, invincible2");
        }
        return;
    }
    if (strcmp(opt_name, "ownbook") == 0) {
        str_tolower_inplace(val);
        if (strcmp(val, "true") == 0) {
            s->own_book = true;
            uci_send(s, "info string ownbook true");
        } else if (strcmp(val, "false") == 0) {
            s->own_book = false;
            uci_send(s, "info string ownbook false");
        } else {
            uci_send(s, "info string error: OwnBook must be true or false");
        }
        return;
    }
    if (strcmp(opt_name, "bookmode") == 0) {
        str_tolower_inplace(val);
        FreedBookMode mode;
        if (!freed_book_parse_mode(val, &mode)) {
            uci_send(s, "info string error: BookMode must be one of safe, sharp, sharp-varied");
            return;
        }
        s->book_mode = mode;
        uci_send(s, "info string bookmode %s", val);
        return;
    }
    if (strcmp(opt_name, "bookseed") == 0) {
        int64_t v = 0;
        if (!parse_int_strict(val, 0, 2147483647, &v)) {
            uci_send(s, "info string error: BookSeed must be a non-negative integer");
            return;
        }
        s->book_seed = (uint32_t)v;
        s->book_rng_state = v > 0 ? (uint64_t)v : freed_seed_now();
        uci_send(s, "info string bookseed %" PRId64, v);
        return;
    }
    uci_send(s, "info string error: unknown option %s", orig_name);
}

static void cmd_ucinewgame(FreedUciSession *s) {
    if (s->search_handle != NULL) s->ops->search_clear(s->search_handle);
    if (s->smp_handle != NULL) s->ops->smp_clear(s->smp_handle);
    s->state = freed_initial_position();
    s->state_valid = true;
    history_clear(&s->history);
    (void)history_add(&s->history, s->state);
}

static void cmd_position(FreedUciSession *s, char *rest) {
    char *kind = next_token(&rest);
    Position pos;
    if (kind != NULL && strcmp(kind, "startpos") == 0) {
        pos = freed_initial_position();
    } else if (kind != NULL && strcmp(kind, "fen") == 0) {
        char *fen = next_token(&rest);
        if (fen == NULL || !parse_position(fen, &pos)) {
            s->state_valid = false;
            uci_send(s, "info string error: invalid position");
            return;
        }
    } else {
        s->state_valid = false;
        uci_send(s, "info string error: expected position startpos|fen <position> [moves ...]");
        return;
    }

    FreedHistory next_hist = {NULL, 0U, 0U};
    if (!history_add(&next_hist, pos)) {
        s->state_valid = false;
        uci_send(s, "info string error: out of memory");
        return;
    }

    char *tok = next_token(&rest);
    if (tok != NULL) {
        if (strcmp(tok, "moves") != 0) {
            history_free(&next_hist);
            s->state_valid = false;
            uci_send(s, "info string error: expected moves, got %s", tok);
            return;
        }
        MoveList *moves = calloc(1U, sizeof(*moves));
        if (moves == NULL) {
            history_free(&next_hist);
            s->state_valid = false;
            uci_send(s, "info string error: out of memory");
            return;
        }
        while ((tok = next_token(&rest)) != NULL) {
            str_tolower_inplace(tok);
            s->ops->legal_moves(pos, moves);
            bool found = false;
            char mv_text[96];
            for (uint32_t i = 0U; i < moves->count; ++i) {
                freed_format_move(&moves->moves[i], mv_text, sizeof(mv_text));
                if (strcmp(mv_text, tok) == 0) {
                    pos = moves->moves[i].next;
                    found = true;
                    break;
                }
            }
            if (!found || !history_add(&next_hist, pos)) {
                free(moves);
                history_free(&next_hist);
                s->state_valid = false;
                uci_send(s, "info string error: illegal move %s", tok);
                return;
            }
        }
        free(moves);
    }

    history_free(&s->history);
    s->history = next_hist;
    s->state = pos;
    s->state_valid = true;
}

static bool parse_go_limits(FreedUciSession *s, char *rest, FreedGoLimits *out, char *err,
                            size_t err_size) {
    memset(out, 0, sizeof(*out));
    bool has_depth = false, has_movetime = false, has_btime = false, has_wtime = false;
    bool has_binc = false, has_winc = false, has_mtg = false, has_nodes = false;
    int64_t depth = 0, movetime = 0, btime = 0, wtime = 0, binc = 0, winc = 0, mtg = 0, nodes = 0;

    char *tok;
    while ((tok = next_token(&rest)) != NULL) {
        if (strcmp(tok, "infinite") == 0) {
            out->is_infinite = true;
            continue;
        }
        char *arg = next_token(&rest);
        int64_t v = 0;
        if (strcmp(tok, "depth") == 0) {
            if (!parse_int_strict(arg, 0, 1000000, &v)) {
                snprintf(err, err_size, "depth needs a non-negative integer");
                return false;
            }
            has_depth = true;
            depth = v;
        } else if (strcmp(tok, "movetime") == 0) {
            if (!parse_int_strict(arg, 0, MAKHOS_MAX_SEARCH_TIME_MS, &v)) {
                snprintf(err, err_size, "movetime needs a non-negative integer");
                return false;
            }
            has_movetime = true;
            movetime = v;
        } else if (strcmp(tok, "btime") == 0) {
            if (!parse_int_strict(arg, 0, 86400000, &v)) {
                snprintf(err, err_size, "btime needs a non-negative integer");
                return false;
            }
            has_btime = true;
            btime = v;
        } else if (strcmp(tok, "wtime") == 0) {
            if (!parse_int_strict(arg, 0, 86400000, &v)) {
                snprintf(err, err_size, "wtime needs a non-negative integer");
                return false;
            }
            has_wtime = true;
            wtime = v;
        } else if (strcmp(tok, "binc") == 0) {
            if (!parse_int_strict(arg, 0, 86400000, &v)) {
                snprintf(err, err_size, "binc needs a non-negative integer");
                return false;
            }
            has_binc = true;
            binc = v;
        } else if (strcmp(tok, "winc") == 0) {
            if (!parse_int_strict(arg, 0, 86400000, &v)) {
                snprintf(err, err_size, "winc needs a non-negative integer");
                return false;
            }
            has_winc = true;
            winc = v;
        } else if (strcmp(tok, "movestogo") == 0) {
            if (!parse_int_strict(arg, 0, 10000, &v)) {
                snprintf(err, err_size, "movestogo needs a non-negative integer");
                return false;
            }
            has_mtg = true;
            mtg = v;
        } else if (strcmp(tok, "nodes") == 0) {
            if (!parse_int_strict(arg, 0, INT64_MAX, &v)) {
                snprintf(err, err_size, "nodes needs a non-negative integer");
                return false;
            }
            has_nodes = true;
            nodes = v;
        } else {
            snprintf(err, err_size, "unsupported go parameter: %s", tok);
            return false;
        }
    }

    if (out->is_infinite) {
        if (has_depth && (depth < 1 || depth > FREED_MAX_SEARCH_DEPTH)) {
            snprintf(err, err_size, "depth must be in 1..%d", FREED_MAX_SEARCH_DEPTH);
            return false;
        }
        out->depth = has_depth ? (int)depth : FREED_MAX_SEARCH_DEPTH;
        out->has_depth = has_depth;
        out->max_nodes = has_nodes ? (uint64_t)nodes : 0U;
        return true;
    }

    if (has_depth && (depth < 1 || depth > FREED_MAX_SEARCH_DEPTH)) {
        snprintf(err, err_size, "depth must be in 1..%d", FREED_MAX_SEARCH_DEPTH);
        return false;
    }
    if (has_movetime && movetime == 0) {
        snprintf(err, err_size, "movetime must be positive");
        return false;
    }
    if (has_nodes && nodes == 0) {
        snprintf(err, err_size, "nodes must be positive");
        return false;
    }

    bool is_black = s->state.turn == BLACK;
    bool has_own_time = is_black ? has_btime : has_wtime;
    int own_time = (int)(is_black ? btime : wtime);
    int own_inc = (int)(is_black ? (has_binc ? binc : 0) : (has_winc ? winc : 0));

    int time_ms = 0;
    int soft_ms = 0;
    if (has_movetime) {
        time_ms = (int)movetime;
    } else if (has_own_time) {
        allocate_smart_time_v2(own_time, own_inc, has_mtg, (int)mtg, freed_piece_count(s->state),
                               s->rules == FREED_RULES_INVINCIBLE2, s->tbc_set != NULL, &soft_ms,
                               &time_ms);
    }

    if (!has_depth && time_ms == 0 && !has_nodes) {
        snprintf(err, err_size, "go needs depth, movetime, nodes or %s",
                 is_black ? "btime" : "wtime");
        return false;
    }
    out->depth = has_depth ? (int)depth : FREED_GUI_SEARCH_DEPTH;
    out->has_depth = has_depth;
    out->time_ms = time_ms;
    out->soft_time_ms = soft_ms;
    out->max_nodes = has_nodes ? (uint64_t)nodes : 0U;
    return true;
}

static int clockless_child_value(FreedUciSession *s, Position child, int rep_limit,
                                 MoveList *scratch_moves, int *out_outcome, int *out_distance,
                                 uint64_t *probes) {
    uint32_t rep = history_lookup(&s->history, child) + 1U;
    if (rep_limit > 0 && rep >= (uint32_t)rep_limit) {
        *out_outcome = 0;
        *out_distance = 0;
        return 0;
    }
    scratch_moves->count = 0U;
    s->ops->legal_moves(child, scratch_moves);
    if (scratch_moves->count == 0U) {
        *out_outcome = 1;
        *out_distance = 1;
        return 0;
    }
    MakhosEndgamePosition ep = {child.red, child.black, child.kings, child.turn, 0U};
    MakhosTBProbe pr;
    memset(&pr, 0, sizeof(pr));
    pr.struct_size = sizeof(pr);
    pr.version = MAKHOS_ENDGAME_API_V1;
    int32_t rc = s->ops->tbc_probe_root7 != NULL
                     ? s->ops->tbc_probe_root7((MakhosTBSet *)s->tbc_set, &ep, &pr)
                     : s->ops->tbc_probe((const MakhosTBSet *)s->tbc_set, &ep, &pr);
    ++(*probes);
    if (rc != MK_EG_OK) return -1;
    if (pr.outcome == 0) {
        *out_outcome = 0;
        *out_distance = 0;
    } else {
        *out_outcome = pr.outcome > 0 ? -1 : 1;
        *out_distance = (int)pr.distance + 1;
    }
    return 0;
}

static bool clockless_root_choose(FreedUciSession *s, const MoveList *legal, int rep_limit,
                                  char *best_notation, size_t best_size, int *best_score,
                                  int *best_outcome, int *best_dist, uint64_t *out_probes) {
    MoveList *child_moves = calloc(1U, sizeof(*child_moves));
    MoveList *reply_moves = calloc(1U, sizeof(*reply_moves));
    if (child_moves == NULL || reply_moves == NULL) {
        free(child_moves);
        free(reply_moves);
        return false;
    }
    uint64_t probes = 0U;
    bool have_best = false;
    int b_tier = -1;
    int b_sub = 0;
    int b_chances = -1;
    int b_outcome = 0;
    int b_dist = 0;
    char b_mv[96] = "";

    for (uint32_t i = 0U; i < legal->count; ++i) {
        const Move *m = &legal->moves[i];
        int outcome = 0;
        int dist = 0;
        if (clockless_child_value(s, m->next, rep_limit, child_moves, &outcome, &dist, &probes) !=
            0) {
            free(child_moves);
            free(reply_moves);
            return false;
        }
        int chances = 0;
        if (outcome != 1 && child_moves->count > 0U) {
            uint32_t child_rep = history_lookup(&s->history, m->next) + 1U;
            bool child_term = (rep_limit > 0 && child_rep >= (uint32_t)rep_limit);
            if (!child_term) {
                for (uint32_t j = 0U; j < child_moves->count; ++j) {
                    int r_outcome = 0;
                    int r_dist = 0;
                    if (clockless_child_value(s, child_moves->moves[j].next, rep_limit, reply_moves,
                                              &r_outcome, &r_dist, &probes) != 0) {
                        free(child_moves);
                        free(reply_moves);
                        return false;
                    }
                    if (r_outcome == -1 || (outcome == -1 && r_outcome == 0)) {
                        ++chances;
                    }
                }
            }
        }
        int tier = outcome == 1 ? 2 : (outcome == 0 ? 1 : 0);
        int sub = outcome == 1 ? -dist : (outcome == -1 ? dist : 0);
        char mv_text[96];
        freed_format_move(m, mv_text, sizeof(mv_text));
        bool better = !have_best;
        if (!better) {
            if (tier != b_tier) {
                better = tier > b_tier;
            } else if (sub != b_sub) {
                better = sub > b_sub;
            } else if (chances != b_chances) {
                better = chances > b_chances;
            } else {
                better = strcmp(mv_text, b_mv) > 0;
            }
        }
        if (better) {
            have_best = true;
            b_tier = tier;
            b_sub = sub;
            b_chances = chances;
            b_outcome = outcome;
            b_dist = dist;
            snprintf(b_mv, sizeof(b_mv), "%s", mv_text);
        }
    }

    free(child_moves);
    free(reply_moves);
    if (!have_best || b_mv[0] == '\0') return false;
    snprintf(best_notation, best_size, "%s", b_mv);
    *best_outcome = b_outcome;
    *best_dist = b_dist;
    *best_score = b_outcome == 1 ? (1000000 - b_dist) : (b_outcome == -1 ? (-1000000 + b_dist) : 0);
    *out_probes = probes;
    return true;
}

static void cmd_go(FreedUciSession *s, char *rest) {
    if (!s->state_valid) {
        uci_send(s, "info string error: no valid position");
        uci_send(s, "bestmove (none)");
        return;
    }
    MoveList *legal = calloc(1U, sizeof(*legal));
    if (legal == NULL) {
        uci_send(s, "info string error: out of memory");
        uci_send(s, "bestmove (none)");
        return;
    }
    s->ops->legal_moves(s->state, legal);
    if (legal->count == 0U) {
        free(legal);
        uci_send(s, "info string error: game over: no_legal_move");
        uci_send(s, "bestmove (none)");
        return;
    }
    int rep_limit = freed_repetition_limit(s->rules);
    if (rep_limit > 0 && (int)history_lookup(&s->history, s->state) >= rep_limit) {
        free(legal);
        uci_send(s, "info string error: game over: repetition");
        uci_send(s, "bestmove (none)");
        return;
    }
    if (s->rules == FREED_RULES_PROJECT && s->state.reversible_plies >= 80U) {
        free(legal);
        uci_send(s, "info string error: game over: no_progress_limit");
        uci_send(s, "bestmove (none)");
        return;
    }

    FreedGoLimits limits;
    char err[256] = "";
    if (!parse_go_limits(s, rest, &limits, err, sizeof(err))) {
        free(legal);
        uci_send(s, "info string error: %s", err);
        uci_send(s, "bestmove (none)");
        return;
    }

    /* Reject invalid overrides before book, forced-move or tablebase shortcuts. */
    if (!ensure_nnue_loaded(s)) {
        free(legal);
        uci_send(s, "bestmove (none)");
        return;
    }

    if (!limits.is_infinite && s->own_book && s->book != NULL) {
        FreedBookProbeResult hit;
        if (freed_book_probe(s->book, s->state, legal, s->history.items, s->history.count,
                             rep_limit, s->book_mode, &s->book_rng_state, &hit)) {
            free(legal);
            uci_send(s, "info depth %d score cp %d nodes 0 nps 0 time 0 pv %s", hit.depth,
                     hit.minimax_cp, hit.notation);
            uci_send(s, "info string book hit mode %s sharp %.1f candidates %u", hit.mode_name,
                     hit.sharp_pressure, hit.candidates);
            uci_send(s, "bestmove %s", hit.notation);
            return;
        }
    }

    if (!limits.is_infinite && !limits.has_depth && limits.time_ms > 0 && limits.max_nodes == 0U &&
        legal->count == 1U) {
        char mv_buf[96];
        freed_format_move(&legal->moves[0], mv_buf, sizeof(mv_buf));
        free(legal);
        uci_send(s, "info depth 1 score cp 0 nodes 1 nps 0 time 0 pv %s", mv_buf);
        uci_send(s, "bestmove %s", mv_buf);
        return;
    }

    if (!limits.is_infinite && s->rules == FREED_RULES_INVINCIBLE2 &&
        freed_piece_count(s->state) <= 7 && s->clockless_tb_dir[0] != '\0') {
        if (ensure_tbc_loaded(s, true) && s->tbc_set != NULL &&
            (s->ops->tbc_probe_root7 != NULL || s->ops->tbc_probe != NULL)) {
            char best_mv[96] = "";
            int best_score = 0;
            int best_outcome = 0;
            int best_dist = 0;
            uint64_t probes = 0U;
            if (clockless_root_choose(s, legal, rep_limit, best_mv, sizeof(best_mv), &best_score,
                                      &best_outcome, &best_dist, &probes)) {
                (void)best_dist;
                const char *wdl = best_outcome > 0 ? "WIN" : (best_outcome < 0 ? "LOSS" : "DRAW");
                free(legal);
                uci_send(s, "info depth 1 score cp %d nodes %" PRIu64 " nps 0 time 0 pv %s",
                         best_score, probes, best_mv);
                uci_send(s, "info string wdl %s", wdl);
                uci_send(s, "bestmove %s", best_mv);
                return;
            }
        }
    }
    free(legal);

    FreedSearchJob *job = calloc(1U, sizeof(*job));
    if (job == NULL) {
        uci_send(s, "info string error: out of memory");
        uci_send(s, "bestmove (none)");
        return;
    }
    if (s->history.count > 0U) {
        job->history_copy = malloc((size_t)s->history.count * sizeof(*job->history_copy));
        if (job->history_copy == NULL) {
            free(job);
            uci_send(s, "info string error: out of memory");
            uci_send(s, "bestmove (none)");
            return;
        }
        memcpy(job->history_copy, s->history.items,
               (size_t)s->history.count * sizeof(*job->history_copy));
    }
    job->session = s;
    job->root = s->state;
    job->history_count = s->history.count;
    job->limits = limits;
    job->threads = s->threads;
    job->hash_mb = s->hash_mb;
    job->rules = s->rules;

    atomic_store_explicit(&s->stop_requested, false, memory_order_release);
    if (!makhos_os_thread_create(&s->search_thread, search_worker_main, job)) {
        free(job->history_copy);
        free(job);
        uci_send(s, "info string error: failed to start search thread");
        uci_send(s, "bestmove (none)");
        return;
    }
    s->search_running = true;
}

static void init_session(FreedUciSession *s, const FreedTierOps *ops, const FreedUciConfig *cfg) {
    memset(s, 0, sizeof(*s));
    s->ops = ops;
    makhos_os_mutex_init(&s->out_lock);
    makhos_os_mutex_init(&s->active_lock);
    atomic_init(&s->stop_requested, false);

    int cpus = freed_cpu_count();
    s->max_threads = cpus < 12 ? 12 : (cpus > 1024 ? 1024 : cpus);
    s->threads = cfg->threads > 0 ? cfg->threads : FREED_DEFAULT_THREADS;
    if (s->threads > s->max_threads) s->threads = s->max_threads;
    s->hash_mb = cfg->hash_mb > 0 ? cfg->hash_mb : FREED_DEFAULT_HASH_MB;
    if (s->hash_mb < FREED_MIN_HASH_MB) s->hash_mb = FREED_MIN_HASH_MB;
    if (s->hash_mb > FREED_MAX_HASH_MB) s->hash_mb = FREED_MAX_HASH_MB;

    if (cfg->rules_profile != NULL && strcmp(cfg->rules_profile, "invincible2") == 0) {
        s->rules = FREED_RULES_INVINCIBLE2;
    } else {
        s->rules = FREED_RULES_PROJECT;
    }
    s->own_book = cfg->own_book;
    s->skip_tb_verify = cfg->skip_tb_verify;
    s->book_mode = FREED_BOOK_SHARP_VARIED;
    if (cfg->book_mode != NULL) {
        (void)freed_book_parse_mode(cfg->book_mode, &s->book_mode);
    }
    s->book_seed = cfg->book_seed;
    s->book_rng_state = cfg->book_seed > 0U ? (uint64_t)cfg->book_seed : freed_seed_now();
    if (cfg->nnue_model_path != NULL) {
        snprintf(s->nnue_model_path, sizeof(s->nnue_model_path), "%s", cfg->nnue_model_path);
        snprintf(s->startup_nnue_model_path, sizeof(s->startup_nnue_model_path), "%s",
                 cfg->nnue_model_path);
    }
    if (cfg->clockless_tb_dir != NULL) {
        snprintf(s->clockless_tb_dir, sizeof(s->clockless_tb_dir), "%s", cfg->clockless_tb_dir);
    }
    if (cfg->book_path != NULL && cfg->book_path[0] != '\0') {
        char err[256] = "";
        s->book = freed_book_load(cfg->book_path, err, sizeof(err));
        if (s->book == NULL) {
            fprintf(stderr, "warning: failed to load opening book %s: %s\n", cfg->book_path, err);
        }
    }

    s->state = freed_initial_position();
    s->state_valid = true;
    (void)history_add(&s->history, s->state);
}

static void destroy_session(FreedUciSession *s) {
    request_stop(s);
    finish_search(s);
    destroy_engine_handles(s);
    release_tbc(s);
    freed_book_free(s->book);
    history_free(&s->history);
    makhos_os_mutex_destroy(&s->active_lock);
    makhos_os_mutex_destroy(&s->out_lock);
}

int freed_uci_run(const FreedTierOps *ops, const FreedUciConfig *config) {
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    FreedUciSession s;
    init_session(&s, ops, config);

    size_t cap = 65536U;
    char *line = malloc(cap);
    if (line == NULL) {
        destroy_session(&s);
        return 2;
    }

    while (fgets(line, (int)cap, stdin) != NULL) {
        trim_trailing_ws(line);
        char *cursor = line;
        char *cmd = next_token(&cursor);
        if (cmd == NULL) continue;

        if (strcmp(cmd, "isready") == 0 && s.search_running) {
            uci_send(&s, "readyok");
            continue;
        }
        if (strcmp(cmd, "stop") == 0) {
            request_stop(&s);
            finish_search(&s);
            continue;
        }
        if (strcmp(cmd, "quit") == 0) {
            request_stop(&s);
            finish_search(&s);
            break;
        }

        finish_search(&s);
        if (strcmp(cmd, "uci") == 0) {
            cmd_uci(&s);
        } else if (strcmp(cmd, "isready") == 0) {
            cmd_isready(&s);
        } else if (strcmp(cmd, "setoption") == 0) {
            cmd_setoption(&s, cursor);
        } else if (strcmp(cmd, "ucinewgame") == 0) {
            cmd_ucinewgame(&s);
        } else if (strcmp(cmd, "position") == 0) {
            cmd_position(&s, cursor);
        } else if (strcmp(cmd, "go") == 0) {
            cmd_go(&s, cursor);
        } else {
            uci_send(&s, "info string unknown command: %s", cmd);
        }
    }

    free(line);
    destroy_session(&s);
    return 0;
}

int freed_cli_bench(const FreedTierOps *ops, const FreedUciConfig *config, int depth) {
    if (ops->nnue_compiled) {
        char error[512];
        int rc = load_selected_net(ops, config->nnue_model_path, error, sizeof(error));
        if (rc != 0) {
            fprintf(stderr, "bench: %s\n", error);
            return rc;
        }
        if (config->nnue_model_path == NULL || !*config->nnue_model_path) {
            printf("info string nnue loaded <embedded> (%s)\n", ops->nnue_feature_abi());
        }
    }
    const size_t case_count = sizeof(FREED_BENCH_CASES) / sizeof(FREED_BENCH_CASES[0]);
    uint64_t total_nodes = 0U;
    makhos_os_monotonic_init();
    int64_t freq = makhos_os_monotonic_freq();
    int64_t suite_t0 = makhos_os_monotonic_ticks();

    for (size_t i = 0U; i < case_count; ++i) {
        const FreedBenchCase *entry = &FREED_BENCH_CASES[i];
        Position pos;
        if (!parse_position(entry->position, &pos)) {
            fprintf(stderr, "bench: invalid position %s\n", entry->label);
            return 1;
        }
        MakhosSearchResult res;
        int64_t t0 = makhos_os_monotonic_ticks();
        int rc = ops->search_one_shot(pos.red, pos.black, pos.kings, (int)pos.turn,
                                      (int)pos.reversible_plies, depth, 0, 80, 3,
                                      FREED_BENCH_HASH_POWER, NULL, 0U, &res);
        int64_t t1 = makhos_os_monotonic_ticks();
        if (rc != 0) {
            fprintf(stderr, "bench: search failed on %s (status %d)\n", entry->label, rc);
            return rc;
        }
        double sec = freq > 0 ? (double)(t1 - t0) / (double)freq : 0.0;
        if (sec < 0.0) sec = 0.0;
        uint64_t ms = (uint64_t)(sec * 1000.0 + 0.5);
        uint64_t nps = sec > 0.0 ? (uint64_t)((double)res.nodes / sec) : 0U;
        total_nodes += res.nodes;
        printf("Position %zu/%zu (%s): depth %u score %d nodes %" PRIu64 " time %" PRIu64
               "ms nps %" PRIu64 "\n",
               i + 1U, case_count, entry->label, res.depth, res.score, res.nodes, ms, nps);
    }

    int64_t suite_t1 = makhos_os_monotonic_ticks();
    double total_sec = freq > 0 ? (double)(suite_t1 - suite_t0) / (double)freq : 0.0;
    if (total_sec < 0.0) total_sec = 0.0;
    uint64_t total_ms = (uint64_t)(total_sec * 1000.0 + 0.5);
    uint64_t total_nps = total_sec > 0.0 ? (uint64_t)((double)total_nodes / total_sec) : 0U;
    printf("===========================\n");
    printf("ISA tier        : %s\n", ops->tier_name);
    printf("Total time (ms) : %" PRIu64 "\n", total_ms);
    printf("Nodes searched  : %" PRIu64 "\n", total_nodes);
    printf("Nodes/second    : %" PRIu64 "\n", total_nps);
    return 0;
}
