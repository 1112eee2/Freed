/*
 * Tournament search core
 * ----------------------
 *
 * This search deliberately reuses generate_moves() above.  That generator is
 * independently checked against the Python reference by perft, so the fast
 * search cannot silently acquire a second interpretation of the rules.
 */
#include "search_config.h"
#include "search_lmr.h"

enum { SEARCH_TT_EMPTY = 0, SEARCH_TT_EXACT = 1, SEARCH_TT_LOWER = 2, SEARCH_TT_UPPER = 3 };

#if MAKHOS_TT_CLUSTER16
#define NATIVE_TT_WORDS 2
#define MAKHOS_TT_EVAL_NONE ((int16_t)(-32768))
typedef union {
    struct {
        uint64_t key;
        int16_t score;
        int16_t static_eval;
        uint16_t move_sig;
        int8_t depth;
        uint8_t flag_gen;
    };
    uint64_t words[NATIVE_TT_WORDS];
#if !defined(__clang__) && !defined(__GNUC__) && !defined(_MSC_VER)
    _Atomic uint64_t atomic_words[NATIVE_TT_WORDS];
#endif
} NativeTTEntry;
_Static_assert(sizeof(NativeTTEntry) == 16, "NativeTTEntry must be 16 bytes");
#else
#define NATIVE_TT_WORDS 5
typedef union {
    struct {
        uint64_t key;
        int32_t score;
        int16_t depth;
        uint8_t flag;
        uint8_t generation;
        NativeCompactMove best_move;
    };
    uint64_t words[NATIVE_TT_WORDS];
#if !defined(__clang__) && !defined(__GNUC__) && !defined(_MSC_VER)
    _Atomic uint64_t atomic_words[NATIVE_TT_WORDS];
#endif
} NativeTTEntry;
#endif

/* The striped-lock shared TT; the lockless one has no locks and keeps the
 * generation in each search context, exactly like a private TT. */

#if MAKHOS_SHARED_TT
#if MAKHOS_NMP_TAINT_VERIFY
typedef struct {
    _Alignas(64) _Atomic uint64_t key;
    _Atomic uint64_t val;
    _Atomic uint64_t claim;
} NativeRootVerifySlot;
#endif
typedef struct {
    _Alignas(64) NativeTTEntry *entries;
    size_t count;
    atomic_uint references;
    bool large_pages;
#if MAKHOS_NMP_TAINT_VERIFY
    _Alignas(64) NativeRootVerifySlot root_verify[MAKHOS_ROOT_VERIFY_SLOTS];
#endif
} NativeSharedTT;
#endif

typedef struct {
    uint64_t qnodes;
    uint64_t movegen_calls;
    uint64_t moves_generated;
    uint64_t ordering_calls;
    uint64_t moves_ordered;
    uint64_t tt_probes;
    uint64_t tt_hits;
    uint64_t tt_cutoffs;
    uint64_t tt_collisions;
    uint64_t tt_stores;
    uint64_t tt_replacements;
    uint64_t null_attempts;
    uint64_t null_cutoffs;
    uint64_t beta_cutoffs;
    uint64_t beta_cutoff_first;
    uint64_t beta_cutoff_index_sum;
    uint64_t q_beta_cutoffs;
    uint64_t pvs_researches;
    uint64_t lmr_researches;
} MakhosSearchTelemetry;

#if MAKHOS_IIR_CENSUS
/*
 * Measurement-only census for deciding whether internal iterative reduction
 * has enough scope to justify a behavioral experiment.  The counters are
 * recorded only after a normal node survives its TT cutoff and terminal-move
 * checks, matching the point where an IIR candidate would be applied.
 */
typedef struct {
    uint64_t post_tt_nodes;
    uint64_t eligible_nodes;
    uint64_t depth_ge6_nodes;
    uint64_t full_window_nodes;
    uint64_t null_window_nodes;
    uint64_t capture_nodes;
    uint64_t quiet_nodes;
    uint64_t with_tt_move;
    uint64_t without_tt_move;
    uint64_t missing_full_window;
    uint64_t missing_null_window;
    uint64_t missing_capture;
    uint64_t missing_quiet;
    uint64_t missing_depth4;
    uint64_t missing_depth5;
    uint64_t missing_depth6_plus;
    uint64_t missing_depth_sum;
} MakhosIirCensusTelemetry;
#endif

#if MAKHOS_REPETITION_CENSUS
/*
 * Measurement-only census for the exact history/line scans used to adjudicate
 * threefold repetition.  It changes no comparison, cutoff, or search state.
 */
typedef struct {
    uint64_t calls;
    uint64_t normal_calls;
    uint64_t qsearch_calls;
    uint64_t initial_linear_calls;
    uint64_t initial_linear_entries;
    uint64_t initial_hash_calls;
    uint64_t initial_hash_probes;
    uint64_t initial_hits;
    uint64_t line_entries;
    uint64_t line_matches;
    uint64_t draw_hits;
    uint64_t span_zero;
    uint64_t span_1_4;
    uint64_t span_5_16;
    uint64_t span_17_plus;
} MakhosRepetitionCensusTelemetry;
#endif

#if MAKHOS_RFP_CENSUS
#define MAKHOS_RFP_CENSUS_DEPTHS 4
#define MAKHOS_RFP_CENSUS_REASONS 8
#define MAKHOS_RFP_CENSUS_BINS 128
#define MAKHOS_RFP_CENSUS_BIN_WIDTH 8
/*
 * Measurement-only census for a reverse futility candidate.  At null-window
 * nodes of depth 1..4 it records which guard rejected the node, and for
 * guarded nodes the static evaluation minus beta against the node's real
 * outcome.  The search itself is unchanged.
 */
typedef struct {
    uint64_t rejected[MAKHOS_RFP_CENSUS_DEPTHS][MAKHOS_RFP_CENSUS_REASONS];
    uint64_t below_beta[MAKHOS_RFP_CENSUS_DEPTHS][2];
    uint64_t fail_low[MAKHOS_RFP_CENSUS_DEPTHS][MAKHOS_RFP_CENSUS_BINS];
    uint64_t fail_high[MAKHOS_RFP_CENSUS_DEPTHS][MAKHOS_RFP_CENSUS_BINS];
} MakhosRfpCensusTelemetry;
#endif

/*
 * PV lines never need Move.next.  MakhosPackedMove keeps the path bytes in a
 * directly copyable form, avoiding the bit-packing cost that is worthwhile in
 * the much larger TT but repeatably slowed the hot PV update path.
 */
typedef MakhosPackedMove NativePVMove;

typedef void (*MakhosSearchInfoCallback)(int depth, int score, uint64_t nodes, uint32_t elapsed_ms,
                                         const MakhosPackedMove *pv, uint8_t pv_length,
                                         void *user_data);

#if MAKHOS_TT_CLUSTER16
_Static_assert(sizeof(NativeTTEntry) == 16, "TT16 cluster entry must be 16 bytes");
#else
_Static_assert(sizeof(NativeTTEntry) == 40, "TT entry layout drifted");
#endif

#if MAKHOS_NATIVE_LAZY_SMP
typedef struct NativeLazySmpControl NativeLazySmpControl;
#endif

#if MAKHOS_NNUE_SEARCH_CANDIDATE && MAKHOS_NNUE_U3 && (MAKHOS_V4_S1_MEMO_BITS > 0)
typedef struct {
    uint64_t board;
    uint32_t kings;
    uint16_t view;
    int16_t score;
} NativeNnueMemo;
_Static_assert(sizeof(NativeNnueMemo) == 16, "NNUE memo must be 16 bytes");
#endif

typedef struct {
    _Alignas(64) NativeTTEntry *tt;
    size_t tt_count;
#if !MAKHOS_SHARED_TT
    bool tt_is_large_pages;
#endif
#if MAKHOS_NATIVE_LAZY_SMP
    bool tt_power_of_two;
#endif
#if MAKHOS_SHARED_TT
    NativeSharedTT *shared_tt;
    bool owns_shared_tt;
#endif
    MoveList *workspace[MAKHOS_SEARCH_MAX_PLY];
    size_t workspace_count;
    Move *move_arena;
    uint32_t move_arena_top;
    uint64_t *order_keys_overflow;
    uint64_t nodes;
#if MAKHOS_SEARCH_TELEMETRY
    MakhosSearchTelemetry telemetry;
#endif
#if MAKHOS_IIR_CENSUS
    MakhosIirCensusTelemetry iir_census_telemetry;
#endif
#if MAKHOS_REPETITION_CENSUS
    MakhosRepetitionCensusTelemetry repetition_census_telemetry;
#endif
#if MAKHOS_RFP_CENSUS
    MakhosRfpCensusTelemetry rfp_census_telemetry;
#endif
    double start;
    double deadline;
    int64_t deadline_ticks;
    bool has_deadline;
    int pending_soft_time_ms;
    double soft_time_sec;
    uint64_t pending_max_nodes;
    uint64_t max_nodes;
    bool stopped;
    _Atomic bool external_stop;
    MakhosSearchInfoCallback info_callback;
    void *info_user_data;
    bool allocation_failed;
#if MAKHOS_NATIVE_LAZY_SMP
    NativeLazySmpControl *lazy_smp_control;
#if MAKHOS_PERSISTENT_SMP_POOL
    uint32_t lazy_worker_index;
#endif
#endif
    uint8_t no_progress_plies;
    uint8_t repetition_limit;
    uint8_t generation;
#if MAKHOS_NMP_TAINT_VERIFY
    int verify_nmp_min_ply;
    uint8_t verify_nmp_side;
    bool verify_nmp_draw;
    uint8_t nmp_tainted[MAKHOS_SEARCH_MAX_PLY];
#endif
    const MakhosHistoryEntry *initial_history;
    uint32_t initial_history_count;
    NativeHistoryLookupEntry *history_lookup;
    size_t history_lookup_capacity;
    bool history_lookup_ready;
    MakhosHistoryEntry *filtered_history;
    uint32_t filtered_history_count;
    size_t filtered_history_capacity;
    bool filtered_history_ready;
    bool has_sub_root_history;
    Position line[MAKHOS_SEARCH_MAX_PLY + 1];
    uint16_t killers[MAKHOS_SEARCH_MAX_PLY][2];
    int32_t history[3][32][32];
    uint64_t cached_root_key;
    Move cached_root_best;
    bool has_cached_root_best;
    int last_root_score;
    uint8_t last_root_turn;
    bool has_last_root_score;
#if MAKHOS_NATIVE_LAZY_SMP && MAKHOS_LAZY_SMP_V3
    MakhosPackedMove smp_pre_zero_move;
    bool smp_pre_zero_valid;
    bool smp_warmup_active;
    int smp_warmup_score;
    bool smp_has_warmup_score;
#endif
#if MAKHOS_ITERATIVE_SESSION
    bool session_active;
    Position session_root;
    uint64_t session_root_key;
    uint32_t session_completed_depth;
    Move session_completed_move;
    int session_completed_score;
    NativePVMove session_completed_pv[MAKHOS_SEARCH_MAX_PLY];
    uint8_t session_completed_pv_length;
    Move session_previous_best;
    bool session_has_previous_best;
    MakhosHistoryEntry *session_history;
    uint32_t session_history_count;
    size_t session_history_capacity;
#endif
    uint8_t pv_length[MAKHOS_SEARCH_MAX_PLY];
    uint8_t repetition_dependent[MAKHOS_SEARCH_MAX_PLY];
#if MAKHOS_SEARCH_TB_DRAW
    const MakhosTBSet *tb_set;
    NativeSearchTBProbe tb_probe;
    uint32_t tb_no_progress_plies;
    uint32_t tb_max_pieces;
    uint64_t tb_probes;
    uint64_t tb_draw_cutoffs;
    uint64_t tb_errors;
    uint64_t tb_decisive_cutoffs;
#endif
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    uint8_t nnue_valid[MAKHOS_SEARCH_MAX_PLY + 1];
#if MAKHOS_NNUE_FAST_AVX2
    uint8_t nnue_slot[MAKHOS_SEARCH_MAX_PLY + 1];
#endif
    uint64_t nnue_refreshes;
    uint64_t nnue_updates;
    uint64_t nnue_evaluations;
#if MAKHOS_NNUE_FAST_AVX2
    _Alignas(64) int16_t nnue_sums[MAKHOS_SEARCH_MAX_PLY + 1][2][FEATURE_WIDTH];
    _Alignas(64) int32_t nnue_psqt[MAKHOS_SEARCH_MAX_PLY + 1][2][OUTPUT_BUCKETS];
    uint8_t nnue_pc[MAKHOS_SEARCH_MAX_PLY + 1][2];
    uint8_t nnue_hk[MAKHOS_SEARCH_MAX_PLY + 1];
#else
    _Alignas(64) MakhosNnueAccumulator nnue_stack[MAKHOS_SEARCH_MAX_PLY + 1];
#endif
#endif
    /* Cold bulk arrays placed after hot search + NNUE state. */
    NativePVMove pv[MAKHOS_SEARCH_MAX_PLY][MAKHOS_SEARCH_MAX_PLY];
    int32_t order_scores[MAX_MOVES];
#if MAKHOS_NNUE_SEARCH_CANDIDATE && MAKHOS_NNUE_U3 && (MAKHOS_V4_S1_MEMO_BITS > 0)
    _Alignas(64) NativeNnueMemo nnue_memo[1U << MAKHOS_V4_S1_MEMO_BITS];
#endif
} NativeSearchContext;

#if MAKHOS_NNUE_SEARCH_CANDIDATE
/* Private to this tier: features feed the per-ply stack, then the evaluator. */
#include "search_nnue_features.h"
#include "search_nnue_accumulator.h"
#include "search_nnue_eval.h"
#endif

#if MAKHOS_NATIVE_LAZY_SMP
struct NativeLazySmpControl {
#if MAKHOS_PERSISTENT_SMP_POOL
    _Alignas(64) atomic_bool stop;
#else
    atomic_bool stop;
#endif
    double deadline;
    int64_t deadline_ticks;
    bool has_deadline;
};
#endif

#if MAKHOS_NATIVE_LAZY_SMP
/* Server-class limits: Threads up to 1024 and any Hash from 4096 entries
 * to 2^36 entries (2.5 TiB of 40-byte entries). */
#define MAKHOS_NATIVE_LAZY_SMP_MAX_THREADS 1024
#define MAKHOS_NATIVE_LAZY_SMP_MIN_TT_ENTRIES ((uint64_t)1 << 12)
#define MAKHOS_NATIVE_LAZY_SMP_MAX_TT_ENTRIES ((uint64_t)1 << 36)
/* A TT at least this large is zeroed by several threads. */
#define MAKHOS_NATIVE_LAZY_SMP_PARALLEL_CLEAR_BYTES ((size_t)64 << 20)
#define MAKHOS_NATIVE_LAZY_SMP_MAX_CLEAR_THREADS 64

/* Per-worker counters come from makhos_lazy_smp_worker_stats. */
typedef struct {
    uint32_t requested_threads;
    uint32_t completed_threads;
    uint64_t aggregate_nodes;
    uint64_t leader_nodes;
    uint32_t leader_depth;
} MakhosLazySmpStats;

typedef struct NativeLazySmpJob NativeLazySmpJob;

typedef struct {
    NativeLazySmpControl control;
    NativeSearchContext *workers;
    NativeLazySmpJob *jobs;
    MakhosOsThread *thread_handles;
    uint64_t *worker_nodes;
    uint32_t *worker_depth;
    MakhosLazySmpStats stats;
    uint32_t threads;
    bool running;
#if MAKHOS_PERSISTENT_SMP_POOL
    MakhosOsMutex pool_lock;
    MakhosOsCond pool_wake_cv;
    MakhosOsCond pool_done_cv;
    bool pool_sync_initialized;
    uint64_t pool_epoch;
    uint32_t pool_active_helpers;
    uint32_t pool_created_helpers;
    bool pool_shutdown;
    Position pool_root;
#if MAKHOS_LAZY_SMP_V3
    int pool_start_depth;
#endif
    int pool_max_depth;
    int pool_no_progress_plies;
    int pool_repetition_limit;
    const MakhosHistoryEntry *pool_history;
    uint32_t pool_history_count;
    double pool_common_start;
    uint8_t pool_generation;
#endif
} NativeLazySmpHandle;
#endif

#if MAKHOS_SEARCH_TELEMETRY
#define SEARCH_TELEMETRY_INC(context, field) (++(context)->telemetry.field)
#define SEARCH_TELEMETRY_ADD(context, field, value)                                                \
    ((context)->telemetry.field += (uint64_t)(value))
#else
#define SEARCH_TELEMETRY_INC(context, field) ((void)0)
#define SEARCH_TELEMETRY_ADD(context, field, value) ((void)0)
#endif

#if MAKHOS_IIR_CENSUS
static void record_iir_census(NativeSearchContext *context, int depth, int alpha, int beta, int ply,
                              const Move *tt_move, bool has_capture) {
    MakhosIirCensusTelemetry *telemetry = &context->iir_census_telemetry;
    ++telemetry->post_tt_nodes;
    if (ply <= 0 || depth < 4) return;

    bool full_window = beta - alpha > 1;
    ++telemetry->eligible_nodes;
    telemetry->depth_ge6_nodes += depth >= 6;
    telemetry->full_window_nodes += full_window;
    telemetry->null_window_nodes += !full_window;
    telemetry->capture_nodes += has_capture;
    telemetry->quiet_nodes += !has_capture;
    if (tt_move != NULL) {
        ++telemetry->with_tt_move;
        return;
    }

    ++telemetry->without_tt_move;
    telemetry->missing_full_window += full_window;
    telemetry->missing_null_window += !full_window;
    telemetry->missing_capture += has_capture;
    telemetry->missing_quiet += !has_capture;
    telemetry->missing_depth4 += depth == 4;
    telemetry->missing_depth5 += depth == 5;
    telemetry->missing_depth6_plus += depth >= 6;
    telemetry->missing_depth_sum += (uint64_t)depth;
}
#endif

#include "search_tt.h"
#include "search_position.h"
