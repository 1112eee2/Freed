/*
 * Tournament search core
 * ----------------------
 *
 * This search deliberately reuses generate_moves() above.  That generator is
 * independently checked against the Python reference by perft, so the fast
 * search cannot silently acquire a second interpretation of the rules.
 */
#define MAKHOS_SEARCH_INFINITY 2000000
#define MAKHOS_SEARCH_MATE 1000000
#ifndef MAKHOS_HISTORY_GRAVITY
#define MAKHOS_HISTORY_GRAVITY 0
#endif
#define MAKHOS_HISTORY_GRAVITY_MAX 16384
#ifndef MAKHOS_HISTORY_MALUS
#define MAKHOS_HISTORY_MALUS 0
#endif
#if MAKHOS_HISTORY_MALUS && !MAKHOS_HISTORY_GRAVITY
#error "the history malus uses the bounded history-gravity update"
#endif
/* Tunable search parameters (SPSA builds only, default off): the values
 * below become variables read once per process from "<this DLL>.tune"
 * ("name value" lines).  Without the switch they are the constants. */
#ifndef MAKHOS_TUNABLE
#define MAKHOS_TUNABLE 0
#endif
#if MAKHOS_TUNABLE
static int tune_lmr_base = 75; /* LMR: floor(base/100 + ln d ln m / (div/100)) */
static int tune_lmr_div = 223;
static int tune_null_deep_reduction = 5;
static int tune_null_deep_depth = 6;
static int tune_history_bonus = 32; /* quiet history bonus per depth squared */
static int tune_rfp_margin = 130;
static int tune_deep_nmp_div = 180;
static int tune_singular_margin = 2;
static int tune_probcut_margin = 180;
static int tune_razor_margin = 220;
#define NULL_DEEP_REDUCTION tune_null_deep_reduction
#define NULL_DEEP_DEPTH tune_null_deep_depth
#define HISTORY_BONUS_SCALE tune_history_bonus
#define HISTORY_MALUS_SCALE tune_history_bonus
#define RFP_MARGIN_VAL tune_rfp_margin
#define DEEP_NMP_DIV_VAL tune_deep_nmp_div
#define SINGULAR_MARGIN_VAL tune_singular_margin
#define PROBCUT_MARGIN_VAL tune_probcut_margin
#define RAZOR_MARGIN_VAL tune_razor_margin
#else
#define NULL_DEEP_REDUCTION MAKHOS_NULL_DEEP_REDUCTION
#define NULL_DEEP_DEPTH 6
#if MAKHOS_V4_SPSA60K
#define HISTORY_BONUS_SCALE 27
#define HISTORY_MALUS_SCALE 34
#else
#define HISTORY_BONUS_SCALE 32
#define HISTORY_MALUS_SCALE 32
#endif
#define RFP_MARGIN_VAL MAKHOS_RFP_MARGIN
#define DEEP_NMP_DIV_VAL MAKHOS_DEEP_NMP_EVAL_DIV
#define SINGULAR_MARGIN_VAL MAKHOS_SINGULAR_MARGIN
#define PROBCUT_MARGIN_VAL MAKHOS_PROBCUT_MARGIN
#define RAZOR_MARGIN_VAL MAKHOS_RAZOR_MARGIN
#endif
#ifndef MAKHOS_SEARCH_TELEMETRY
#define MAKHOS_SEARCH_TELEMETRY 0
#endif
#ifndef MAKHOS_SMP_FRONTIER_VOTE
#define MAKHOS_SMP_FRONTIER_VOTE 0
#endif
#ifndef MAKHOS_NMP_TAINT_VERIFY
#define MAKHOS_NMP_TAINT_VERIFY 0
#endif
#ifndef MAKHOS_NMP_TAINT_SMP_ONLY
#define MAKHOS_NMP_TAINT_SMP_ONLY 0
#endif
#if MAKHOS_NMP_TAINT_VERIFY && (!MAKHOS_TT_CLUSTER16 || !MAKHOS_LOCKLESS_TT)
#error "MAKHOS_NMP_TAINT_VERIFY requires MAKHOS_TT_CLUSTER16 and MAKHOS_LOCKLESS_TT"
#endif
#ifndef MAKHOS_TAINT_DRAW_BAND
#define MAKHOS_TAINT_DRAW_BAND 32
#endif
#ifndef MAKHOS_NMP_TAINT_MIN_DEPTH
#define MAKHOS_NMP_TAINT_MIN_DEPTH 22
#endif
#ifndef MAKHOS_NMP_TAINT_REDUCE
#define MAKHOS_NMP_TAINT_REDUCE 5
#endif
#ifndef MAKHOS_NMP_TAINT_MAX_VDEPTH
#define MAKHOS_NMP_TAINT_MAX_VDEPTH 30
#endif
#ifndef MAKHOS_NMP_TAINT_MIN_PIECES
#define MAKHOS_NMP_TAINT_MIN_PIECES 10U
#endif
#ifndef MAKHOS_NMP_TAINT_LOCK_PLY
#define MAKHOS_NMP_TAINT_LOCK_PLY 14
#endif
#ifndef MAKHOS_NMP_TAINT_COOLDOWN
#define MAKHOS_NMP_TAINT_COOLDOWN 4
#endif
#define MAKHOS_ROOT_VERIFY_SLOTS 32U
#ifndef MAKHOS_PERSISTENT_SMP_POOL
#define MAKHOS_PERSISTENT_SMP_POOL 0
#endif
#ifndef MAKHOS_USE_PEXT
#if defined(__BMI2__)
#define MAKHOS_USE_PEXT 1
#else
#define MAKHOS_USE_PEXT 0
#endif
#endif
#if MAKHOS_USE_PEXT && !defined(__BMI2__)
#error "MAKHOS_USE_PEXT=1 requires a BMI2 target (-mbmi2)"
#endif
#if MAKHOS_PERSISTENT_SMP_POOL && !MAKHOS_NATIVE_LAZY_SMP
#error "MAKHOS_PERSISTENT_SMP_POOL requires MAKHOS_NATIVE_LAZY_SMP"
#endif
#ifndef MAKHOS_NNUE_ALLOW_NON_AVX2
#define MAKHOS_NNUE_ALLOW_NON_AVX2 0
#endif
#if (defined(__clang__) || defined(__GNUC__))
#define MAKHOS_LIKELY(x) __builtin_expect(!!(x), 1)
#define MAKHOS_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define MAKHOS_COLD __attribute__((cold))
#define MAKHOS_NOINLINE __attribute__((noinline))
#define MAKHOS_RESTRICT restrict
#else
#define MAKHOS_LIKELY(x) (x)
#define MAKHOS_UNLIKELY(x) (x)
#define MAKHOS_COLD
#define MAKHOS_NOINLINE
#define MAKHOS_RESTRICT
#endif
static void *makhos_aligned_calloc64(size_t count, size_t elem_size) {
    if (elem_size != 0U && count > SIZE_MAX / elem_size) return NULL;
    size_t bytes = count * elem_size;
    if (bytes == 0U) bytes = 64U;
#if defined(_WIN32)
    void *ptr = _aligned_malloc(bytes, 64U);
    if (ptr != NULL) memset(ptr, 0, bytes);
    return ptr;
#else
    size_t aligned_bytes = (bytes + 63U) & ~(size_t)63U;
    void *ptr = NULL;
    if (posix_memalign(&ptr, 64U, aligned_bytes) != 0) return NULL;
    memset(ptr, 0, bytes);
    return ptr;
#endif
}

static void makhos_aligned_free64(void *ptr) {
    if (ptr == NULL) return;
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    free(ptr);
#endif
}
#ifndef MAKHOS_IIR_CENSUS
#define MAKHOS_IIR_CENSUS 0
#endif
#ifndef MAKHOS_IIR
#define MAKHOS_IIR 0
#endif
#ifndef MAKHOS_IIR_MIN_DEPTH
#define MAKHOS_IIR_MIN_DEPTH 4
#endif
#ifndef MAKHOS_DEEP_NMP_EVAL
#define MAKHOS_DEEP_NMP_EVAL 0
#endif
#ifndef MAKHOS_DEEP_NMP_EVAL_DIV
#define MAKHOS_DEEP_NMP_EVAL_DIV 180
#endif
#ifndef MAKHOS_REPETITION_CENSUS
#define MAKHOS_REPETITION_CENSUS 0
#endif
#ifndef MAKHOS_LMR_LOG
#define MAKHOS_LMR_LOG 0
#endif
/* Singular extension (default off): when the TT move's lower bound holds and
 * every other move fails low against tt_score - margin * depth at half depth,
 * the TT move is searched one ply deeper. */
#ifndef MAKHOS_SINGULAR
#define MAKHOS_SINGULAR 0
#endif
#ifndef MAKHOS_SINGULAR_MIN_DEPTH
#define MAKHOS_SINGULAR_MIN_DEPTH 6
#endif
#ifndef MAKHOS_SINGULAR_MARGIN
#define MAKHOS_SINGULAR_MARGIN 2
#endif
/* Verified null move (default off): from depth 3, a null-move fail high
 * counts only when a reduced null-window search of the real moves, without
 * null move, also reaches beta (zugzwang guard). */
#ifndef MAKHOS_NULL_VERIFY
#define MAKHOS_NULL_VERIFY 0
#endif
#ifndef MAKHOS_NULL_VERIFY_MIN_DEPTH
#define MAKHOS_NULL_VERIFY_MIN_DEPTH 3
#endif
/* Clockless TT key (default off): while the clock rule is off
 * (MAKHOS_NO_PROGRESS_OFF) the line clock leaves the TT key except for its
 * zero / non-zero bit, so entries survive from one root to the next. */
#ifndef MAKHOS_TT_CLOCKLESS_KEY
#define MAKHOS_TT_CLOCKLESS_KEY 0
#endif
#ifndef MAKHOS_TT_CLUSTER16
#define MAKHOS_TT_CLUSTER16 0
#endif
#ifndef MAKHOS_NULL_EVAL_GUARD
#define MAKHOS_NULL_EVAL_GUARD 0
#endif
#ifndef MAKHOS_NULL_DEEP_REDUCTION
#define MAKHOS_NULL_DEEP_REDUCTION 5
#endif
#ifndef MAKHOS_SHARED_TT
#define MAKHOS_SHARED_TT 0
#endif
#ifndef MAKHOS_LOCKLESS_TT
#define MAKHOS_LOCKLESS_TT 0
#endif
#if MAKHOS_LOCKLESS_TT && !MAKHOS_SHARED_TT
#error "MAKHOS_LOCKLESS_TT publishes the shared compact/cluster TT entry"
#endif
#ifndef MAKHOS_ENDGAME_KING_VALUE
#define MAKHOS_ENDGAME_KING_VALUE 330
#endif
#ifndef MAKHOS_ENDGAME_KING_EDGE
#define MAKHOS_ENDGAME_KING_EDGE -12
#endif
#ifndef MAKHOS_STRICT_SEARCH_POSITION_KEY
#define MAKHOS_STRICT_SEARCH_POSITION_KEY 0
#endif
#ifndef MAKHOS_SEARCH_KEY_TEST_API
#define MAKHOS_SEARCH_KEY_TEST_API 0
#endif
#ifndef MAKHOS_SEARCH_TB_DRAW
#define MAKHOS_SEARCH_TB_DRAW 0
#endif
/* Strength candidate (default off, needs MAKHOS_SEARCH_TB_DRAW): the main
 * search also returns an exact tablebase WIN or LOSS, as a score band well
 * above every evaluation and below every mate score, at non-root nodes whose
 * no-progress clock is 0.  Such a node follows a capture or a promotion, so
 * no earlier position can recur and the history-free result is exact. */
#ifndef MAKHOS_SEARCH_TB_WDL
#define MAKHOS_SEARCH_TB_WDL 0
#endif
#if MAKHOS_SEARCH_TB_WDL && !MAKHOS_SEARCH_TB_DRAW
#error "MAKHOS_SEARCH_TB_WDL extends MAKHOS_SEARCH_TB_DRAW"
#endif
#define MAKHOS_SEARCH_TB_BAND 500000
/* The invincible2 profile (clock off) can attach the clockless WDL + distance
 * tables (makhos_tbc_probe.c) instead of the clock-layered ones.  Attached
 * with the limit sentinel MAKHOS_NO_PROGRESS_OFF as their horizon, they are
 * probed only by clock-off searches, and a WIN or LOSS scores
 * +-(MAKHOS_SEARCH_TB_BAND - ply - distance): the shortest win and the
 * longest loss, counted in plies from the root, inside the same band.  Such
 * scores are stored in the TT relative to the node like mate scores. */
#ifndef MAKHOS_SEARCH_TB_CLOCKLESS
#define MAKHOS_SEARCH_TB_CLOCKLESS 0
#endif
#if MAKHOS_SEARCH_TB_CLOCKLESS && !MAKHOS_SEARCH_TB_WDL
#error "MAKHOS_SEARCH_TB_CLOCKLESS extends MAKHOS_SEARCH_TB_WDL"
#endif
#define MAKHOS_SEARCH_TB_PLY_WINDOW 2000
#ifndef MAKHOS_REVERSE_FUTILITY
#define MAKHOS_REVERSE_FUTILITY 0
#endif
#ifndef MAKHOS_RFP_CENSUS
#define MAKHOS_RFP_CENSUS 0
#endif
#if MAKHOS_REVERSE_FUTILITY || MAKHOS_RFP_CENSUS || MAKHOS_RAZORING
#ifndef MAKHOS_RFP_MAX_DEPTH
#define MAKHOS_RFP_MAX_DEPTH 3
#endif
#ifndef MAKHOS_RFP_MARGIN
#define MAKHOS_RFP_MARGIN 48
#endif
#ifndef MAKHOS_RFP_MIN_PIECES
#define MAKHOS_RFP_MIN_PIECES 11
#endif
#ifndef MAKHOS_RFP_NO_PROGRESS_MARGIN
#define MAKHOS_RFP_NO_PROGRESS_MARGIN 16
#endif
#endif
#ifndef MAKHOS_PROBCUT
#define MAKHOS_PROBCUT 0
#endif
#ifndef MAKHOS_PROBCUT_MARGIN
#define MAKHOS_PROBCUT_MARGIN 180
#endif
#ifndef MAKHOS_RAZORING
#define MAKHOS_RAZORING 0
#endif
#ifndef MAKHOS_RAZOR_MARGIN
#define MAKHOS_RAZOR_MARGIN 220
#endif
#ifndef MAKHOS_NULL_VERIFY_V2
#define MAKHOS_NULL_VERIFY_V2 0
#endif
#ifndef MAKHOS_LAZY_SMP_V3
#define MAKHOS_LAZY_SMP_V3 0
#endif
#ifndef MAKHOS_ITERATIVE_SESSION
#define MAKHOS_ITERATIVE_SESSION 0
#endif
#ifndef MAKHOS_NATIVE_LAZY_SMP
#define MAKHOS_NATIVE_LAZY_SMP 0
#endif
/* Helpers diversify by one rule: rotate the root order (the striped-lock
 * prototype) or skip iterations by worker index (the lockless track). */
#ifndef MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH
#define MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH 0
#endif
#ifndef MAKHOS_NATIVE_LAZY_SMP_ROOT_ROTATION
#define MAKHOS_NATIVE_LAZY_SMP_ROOT_ROTATION (!MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH)
#endif
#if MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH && MAKHOS_NATIVE_LAZY_SMP_ROOT_ROTATION
#error "Lazy SMP helpers use one diversification rule"
#endif
#if MAKHOS_NATIVE_LAZY_SMP && !MAKHOS_SHARED_TT
#error "MAKHOS_NATIVE_LAZY_SMP workers share one TT"
#endif
#if MAKHOS_SEARCH_TB_DRAW
/* The probe and set are borrowed from an already loaded endgame tablebase
 * library.  Its owner keeps one set reference and the library loaded for as
 * long as any search context stays attached. */
#include "../makhos_endgame_tb.h"
typedef int32_t (*NativeSearchTBProbe)(const MakhosTBSet *set,
                                       const MakhosEndgamePosition *position,
                                       MakhosTBProbe *output);
#endif
#if MAKHOS_REVERSE_FUTILITY && MAKHOS_RFP_CENSUS
#error "MAKHOS_RFP_CENSUS measures the unpruned search"
#endif

#if MAKHOS_LMR_LOG
/*
 * Late-move reduction by depth and move number:
 * floor(0.75 + ln(depth) * ln(move number) / 2.23).  The integers are
 * precomputed so every platform reduces identically.
 */
static const uint8_t lmr_log_table[64][32] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
     1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1},
    {0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2,
     2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2},
    {0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2,
     2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2},
    {0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
     2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3},
    {0, 0, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
     2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3},
    {0, 0, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3,
     3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3},
    {0, 0, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3,
     3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3},
    {0, 0, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3,
     3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4},
    {0, 0, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3,
     3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3,
     3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3,
     3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3,
     3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3,
     4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 4,
     4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 4,
     4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4,
     4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4,
     4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4,
     4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4,
     4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,
     4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,
     4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,
     4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
     4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
     4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
     4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
     4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
     4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
     4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
     4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5,
     5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5,
     5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5,
     5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5,
     5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5,
     5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5,
     5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5,
     5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5,
     5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5,
     5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5,
     5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5,
     5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 2, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5,
     5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 2, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5,
     5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5,
     5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5,
     5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5,
     5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5,
     5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7, 7},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5,
     5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7, 7},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5,
     5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7, 7, 7},
};
#if MAKHOS_TUNABLE
static uint8_t lmr_tuned_table[64][32];
static bool lmr_tuned;
#define LMR_TABLE (lmr_tuned ? (const uint8_t (*)[32])lmr_tuned_table : lmr_log_table)
#else
#define LMR_TABLE lmr_log_table
#endif
#if MAKHOS_V4_SPSA60K
static const uint16_t v4_lmr_x100_table[64][32] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0,  77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77,
     77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77, 77},
    {0,   77,  100, 113, 123, 130, 136, 141, 146, 150, 153, 156, 159, 162, 164, 167,
     169, 171, 173, 175, 176, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 191},
    {0,   77,  113, 135, 150, 162, 171, 179, 186, 193, 198, 203, 208, 212, 216, 220,
     223, 226, 229, 232, 235, 237, 240, 242, 244, 247, 249, 251, 253, 254, 256, 258},
    {0,   77,  123, 150, 169, 184, 196, 206, 215, 223, 230, 236, 242, 247, 252, 257,
     261, 265, 269, 273, 276, 279, 283, 285, 288, 291, 294, 296, 299, 301, 303, 305},
    {0,   77,  130, 162, 184, 201, 215, 227, 237, 247, 255, 262, 269, 275, 281, 286,
     291, 296, 300, 304, 308, 312, 316, 319, 322, 326, 329, 332, 334, 337, 340, 342},
    {0,   77,  136, 171, 196, 215, 231, 244, 256, 266, 275, 283, 291, 297, 304, 310,
     315, 321, 325, 330, 335, 339, 343, 347, 350, 354, 357, 360, 364, 367, 369, 372},
    {0,   77,  141, 179, 206, 227, 244, 259, 271, 282, 292, 301, 309, 316, 323, 330,
     336, 342, 347, 352, 357, 361, 366, 370, 374, 378, 381, 385, 388, 392, 395, 398},
    {0,   77,  146, 186, 215, 237, 256, 271, 284, 296, 307, 316, 325, 333, 340, 347,
     354, 360, 365, 371, 376, 381, 386, 390, 394, 398, 402, 406, 410, 413, 417, 420},
    {0,   77,  150, 193, 223, 247, 266, 282, 296, 309, 320, 330, 339, 347, 355, 363,
     369, 376, 382, 388, 393, 398, 403, 408, 412, 417, 421, 425, 429, 432, 436, 439},
    {0,   77,  153, 198, 230, 255, 275, 292, 307, 320, 331, 342, 352, 360, 369, 376,
     383, 390, 396, 402, 408, 414, 419, 424, 428, 433, 437, 441, 445, 449, 453, 457},
    {0,   77,  156, 203, 236, 262, 283, 301, 316, 330, 342, 353, 363, 372, 381, 389,
     396, 403, 410, 416, 422, 427, 433, 438, 443, 448, 452, 456, 461, 465, 469, 472},
    {0,   77,  159, 208, 242, 269, 291, 309, 325, 339, 352, 363, 373, 383, 392, 400,
     408, 415, 422, 428, 434, 440, 446, 451, 456, 461, 466, 470, 475, 479, 483, 487},
    {0,   77,  162, 212, 247, 275, 297, 316, 333, 347, 360, 372, 383, 393, 402, 410,
     418, 426, 433, 440, 446, 452, 458, 463, 468, 473, 478, 483, 487, 492, 496, 500},
    {0,   77,  164, 216, 252, 281, 304, 323, 340, 355, 369, 381, 392, 402, 411, 420,
     428, 436, 443, 450, 457, 463, 469, 474, 480, 485, 490, 495, 499, 504, 508, 512},
    {0,   77,  167, 220, 257, 286, 310, 330, 347, 363, 376, 389, 400, 410, 420, 429,
     437, 445, 453, 460, 467, 473, 479, 485, 490, 496, 501, 506, 510, 515, 519, 524},
    {0,   77,  169, 223, 261, 291, 315, 336, 354, 369, 383, 396, 408, 418, 428, 437,
     446, 454, 462, 469, 476, 482, 489, 494, 500, 506, 511, 516, 521, 525, 530, 534},
    {0,   77,  171, 226, 265, 296, 321, 342, 360, 376, 390, 403, 415, 426, 436, 445,
     454, 462, 470, 478, 485, 491, 498, 504, 509, 515, 520, 525, 530, 535, 540, 544},
    {0,   77,  173, 229, 269, 300, 325, 347, 365, 382, 396, 410, 422, 433, 443, 453,
     462, 470, 478, 486, 493, 500, 506, 512, 518, 524, 529, 534, 540, 544, 549, 554},
    {0,   77,  175, 232, 273, 304, 330, 352, 371, 388, 402, 416, 428, 440, 450, 460,
     469, 478, 486, 493, 501, 507, 514, 520, 526, 532, 538, 543, 548, 553, 558, 563},
    {0,   77,  176, 235, 276, 308, 335, 357, 376, 393, 408, 422, 434, 446, 457, 467,
     476, 485, 493, 501, 508, 515, 522, 528, 534, 540, 546, 551, 556, 561, 566, 571},
    {0,   77,  178, 237, 279, 312, 339, 361, 381, 398, 414, 427, 440, 452, 463, 473,
     482, 491, 500, 507, 515, 522, 529, 535, 542, 548, 553, 559, 564, 569, 574, 579},
    {0,   77,  180, 240, 283, 316, 343, 366, 386, 403, 419, 433, 446, 458, 469, 479,
     489, 498, 506, 514, 522, 529, 536, 542, 549, 555, 561, 566, 572, 577, 582, 587},
    {0,   77,  181, 242, 285, 319, 347, 370, 390, 408, 424, 438, 451, 463, 474, 485,
     494, 504, 512, 520, 528, 535, 542, 549, 556, 562, 568, 573, 579, 584, 589, 594},
    {0,   77,  182, 244, 288, 322, 350, 374, 394, 412, 428, 443, 456, 468, 480, 490,
     500, 509, 518, 526, 534, 542, 549, 556, 562, 568, 574, 580, 586, 591, 596, 601},
    {0,   77,  184, 247, 291, 326, 354, 378, 398, 417, 433, 448, 461, 473, 485, 496,
     506, 515, 524, 532, 540, 548, 555, 562, 568, 575, 581, 587, 592, 598, 603, 608},
    {0,   77,  185, 249, 294, 329, 357, 381, 402, 421, 437, 452, 466, 478, 490, 501,
     511, 520, 529, 538, 546, 553, 561, 568, 574, 581, 587, 593, 598, 604, 609, 614},
    {0,   77,  186, 251, 296, 332, 360, 385, 406, 425, 441, 456, 470, 483, 495, 506,
     516, 525, 534, 543, 551, 559, 566, 573, 580, 587, 593, 599, 605, 610, 615, 621},
    {0,   77,  188, 253, 299, 334, 364, 388, 410, 429, 445, 461, 475, 487, 499, 510,
     521, 530, 540, 548, 556, 564, 572, 579, 586, 592, 598, 605, 610, 616, 621, 627},
    {0,   77,  189, 254, 301, 337, 367, 392, 413, 432, 449, 465, 479, 492, 504, 515,
     525, 535, 544, 553, 561, 569, 577, 584, 591, 598, 604, 610, 616, 622, 627, 632},
    {0,   77,  190, 256, 303, 340, 369, 395, 417, 436, 453, 469, 483, 496, 508, 519,
     530, 540, 549, 558, 566, 574, 582, 589, 596, 603, 609, 615, 621, 627, 633, 638},
    {0,   77,  191, 258, 305, 342, 372, 398, 420, 439, 457, 472, 487, 500, 512, 524,
     534, 544, 554, 563, 571, 579, 587, 594, 601, 608, 614, 621, 627, 632, 638, 643},
    {0,   77,  192, 260, 307, 345, 375, 401, 423, 443, 460, 476, 491, 504, 516, 528,
     538, 549, 558, 567, 576, 584, 592, 599, 606, 613, 619, 626, 632, 638, 643, 649},
    {0,   77,  193, 261, 310, 347, 378, 404, 426, 446, 464, 480, 494, 508, 520, 532,
     543, 553, 562, 571, 580, 588, 596, 604, 611, 618, 624, 631, 637, 643, 648, 654},
    {0,   77,  194, 263, 312, 349, 380, 406, 429, 449, 467, 483, 498, 511, 524, 536,
     547, 557, 567, 576, 584, 593, 601, 608, 615, 622, 629, 635, 641, 647, 653, 659},
    {0,   77,  195, 264, 313, 352, 383, 409, 432, 452, 470, 486, 501, 515, 528, 539,
     550, 561, 571, 580, 589, 597, 605, 612, 620, 627, 633, 640, 646, 652, 658, 663},
    {0,   77,  196, 266, 315, 354, 385, 412, 435, 455, 473, 490, 505, 518, 531, 543,
     554, 565, 574, 584, 593, 601, 609, 617, 624, 631, 638, 644, 651, 657, 662, 668},
    {0,   77,  197, 267, 317, 356, 388, 414, 437, 458, 476, 493, 508, 522, 535, 547,
     558, 568, 578, 588, 597, 605, 613, 621, 628, 635, 642, 649, 655, 661, 667, 673},
    {0,   77,  198, 269, 319, 358, 390, 417, 440, 461, 479, 496, 511, 525, 538, 550,
     561, 572, 582, 591, 600, 609, 617, 625, 632, 639, 646, 653, 659, 665, 671, 677},
    {0,   77,  199, 270, 321, 360, 392, 419, 443, 464, 482, 499, 514, 528, 541, 553,
     565, 576, 586, 595, 604, 613, 621, 629, 636, 643, 650, 657, 663, 670, 676, 681},
    {0,   77,  199, 271, 322, 362, 394, 422, 445, 466, 485, 502, 517, 531, 545, 557,
     568, 579, 589, 599, 608, 616, 625, 633, 640, 647, 654, 661, 667, 674, 680, 686},
    {0,   77,  200, 273, 324, 364, 396, 424, 448, 469, 488, 505, 520, 534, 548, 560,
     572, 582, 593, 602, 611, 620, 628, 636, 644, 651, 658, 665, 671, 678, 684, 690},
    {0,   77,  201, 274, 326, 366, 398, 426, 450, 471, 490, 507, 523, 537, 551, 563,
     575, 586, 596, 606, 615, 624, 632, 640, 648, 655, 662, 669, 675, 682, 688, 694},
    {0,   77,  202, 275, 327, 368, 400, 428, 453, 474, 493, 510, 526, 540, 554, 566,
     578, 589, 599, 609, 618, 627, 635, 643, 651, 659, 666, 672, 679, 685, 692, 697},
    {0,   77,  203, 276, 329, 369, 402, 431, 455, 476, 495, 513, 529, 543, 557, 569,
     581, 592, 602, 612, 622, 630, 639, 647, 655, 662, 669, 676, 683, 689, 695, 701},
    {0,   77,  203, 278, 330, 371, 404, 433, 457, 479, 498, 515, 531, 546, 559, 572,
     584, 595, 605, 615, 625, 634, 642, 650, 658, 666, 673, 680, 686, 693, 699, 705},
    {0,   77,  204, 279, 332, 373, 406, 435, 459, 481, 500, 518, 534, 549, 562, 575,
     587, 598, 609, 618, 628, 637, 645, 654, 661, 669, 676, 683, 690, 696, 703, 709},
    {0,   77,  205, 280, 333, 374, 408, 437, 461, 483, 503, 520, 536, 551, 565, 578,
     590, 601, 612, 622, 631, 640, 649, 657, 665, 672, 680, 687, 693, 700, 706, 712},
    {0,   77,  206, 281, 335, 376, 410, 439, 464, 485, 505, 523, 539, 554, 568, 581,
     593, 604, 614, 625, 634, 643, 652, 660, 668, 676, 683, 690, 697, 703, 710, 716},
    {0,   77,  206, 282, 336, 378, 412, 441, 466, 488, 507, 525, 541, 556, 570, 583,
     595, 607, 617, 627, 637, 646, 655, 663, 671, 679, 686, 693, 700, 707, 713, 719},
    {0,   77,  207, 283, 337, 379, 413, 442, 468, 490, 510, 527, 544, 559, 573, 586,
     598, 609, 620, 630, 640, 649, 658, 666, 674, 682, 689, 696, 703, 710, 716, 722},
    {0,   77,  208, 284, 339, 381, 415, 444, 470, 492, 512, 530, 546, 561, 575, 588,
     601, 612, 623, 633, 643, 652, 661, 669, 677, 685, 692, 700, 706, 713, 719, 726},
    {0,   77,  208, 285, 340, 382, 417, 446, 472, 494, 514, 532, 549, 564, 578, 591,
     603, 615, 626, 636, 646, 655, 664, 672, 680, 688, 695, 703, 709, 716, 723, 729},
    {0,   77,  209, 286, 341, 384, 419, 448, 473, 496, 516, 534, 551, 566, 580, 593,
     606, 617, 628, 639, 648, 658, 667, 675, 683, 691, 698, 706, 713, 719, 726, 732},
    {0,   77,  209, 287, 342, 385, 420, 450, 475, 498, 518, 536, 553, 568, 583, 596,
     608, 620, 631, 641, 651, 660, 669, 678, 686, 694, 701, 709, 716, 722, 729, 735},
    {0,   77,  210, 288, 344, 387, 422, 451, 477, 500, 520, 538, 555, 571, 585, 598,
     611, 622, 633, 644, 654, 663, 672, 681, 689, 697, 704, 711, 718, 725, 732, 738},
    {0,   77,  211, 289, 345, 388, 423, 453, 479, 502, 522, 541, 557, 573, 587, 601,
     613, 625, 636, 646, 656, 666, 675, 683, 692, 699, 707, 714, 721, 728, 735, 741},
    {0,   77,  211, 290, 346, 389, 425, 455, 481, 504, 524, 543, 560, 575, 589, 603,
     615, 627, 638, 649, 659, 668, 677, 686, 694, 702, 710, 717, 724, 731, 738, 744},
    {0,   77,  212, 291, 347, 391, 426, 456, 482, 505, 526, 545, 562, 577, 592, 605,
     618, 630, 641, 651, 661, 671, 680, 689, 697, 705, 713, 720, 727, 734, 740, 747},
    {0,   77,  212, 292, 348, 392, 428, 458, 484, 507, 528, 547, 564, 579, 594, 607,
     620, 632, 643, 654, 664, 673, 682, 691, 700, 708, 715, 723, 730, 737, 743, 750},
    {0,   77,  213, 293, 349, 393, 429, 460, 486, 509, 530, 549, 566, 581, 596, 610,
     622, 634, 645, 656, 666, 676, 685, 694, 702, 710, 718, 725, 732, 739, 746, 752},
    {0,   77,  213, 294, 350, 395, 431, 461, 487, 511, 532, 550, 568, 583, 598, 612,
     624, 636, 648, 658, 669, 678, 687, 696, 705, 713, 720, 728, 735, 742, 749, 755},
    {0,   77,  214, 294, 352, 396, 432, 463, 489, 512, 533, 552, 570, 585, 600, 614,
     627, 639, 650, 661, 671, 681, 690, 699, 707, 715, 723, 730, 738, 745, 751, 758},
    {0,   77,  215, 295, 353, 397, 433, 464, 491, 514, 535, 554, 571, 587, 602, 616,
     629, 641, 652, 663, 673, 683, 692, 701, 710, 718, 725, 733, 740, 747, 754, 761},
};
#endif
#endif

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
    MakhosPackedMove killers[MAKHOS_SEARCH_MAX_PLY][2];
    uint8_t killer_count[MAKHOS_SEARCH_MAX_PLY];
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
#if MAKHOS_NNUE_U2
    _Alignas(64) int32_t nnue_psqt[MAKHOS_SEARCH_MAX_PLY + 1][2][OUTPUT_BUCKETS];
    uint8_t nnue_pc[MAKHOS_SEARCH_MAX_PLY + 1][2];
#if MAKHOS_NNUE_V4
    uint8_t nnue_hk[MAKHOS_SEARCH_MAX_PLY + 1];
#endif
#endif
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
#if MAKHOS_NNUE_U3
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
#else
enum {
    MAKHOS_NNUE_INPUT_DIMENSIONS = 137,
    MAKHOS_NNUE_MAX_ACTIVE = 17,
    MAKHOS_NNUE_CLOCK_OFFSET = 128,
    MAKHOS_NNUE_CP_CLIP = 2000
};
#endif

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
#if MAKHOS_NNUE_U3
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
#else
    for (int square = 0; square < 32; ++square) {
        if ((occupied_bits & (UINT32_C(1) << square)) == 0U) continue;
        if (used >= MAKHOS_NNUE_MAX_ACTIVE - 1U) {
            set_error("NNUE active feature count exceeds v1 contract");
            return false;
        }
        output[used++] = native_nnue_piece_feature(position, square, perspective);
    }
    uint16_t bucket = pin_clock_zero ? 0U
                                     : (position.reversible_plies == 0
                                            ? 0U
                                            : (uint16_t)(1U + position.reversible_plies / 10U));
    output[used++] = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + bucket);
#endif
    *count = used;
    return true;
}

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
#if MAKHOS_NNUE_U2
    memcpy(context->nnue_psqt[0], root_acc.psqt, sizeof(context->nnue_psqt[0]));
    context->nnue_pc[0][0] = root_acc.piece_count[0];
    context->nnue_pc[0][1] = root_acc.piece_count[1];
#if MAKHOS_NNUE_V4
    context->nnue_hk[0] = (root_acc.king_count[0] != 0U) ? 1U : 0U;
#endif
#endif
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
#if MAKHOS_NNUE_U3
    uint32_t changed_orig = changed;
#endif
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
#if MAKHOS_NNUE_U3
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
#endif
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
#if MAKHOS_NNUE_U2
        memset(context->nnue_psqt[child_ply], 0, sizeof(context->nnue_psqt[child_ply]));
        context->nnue_pc[child_ply][0] = 0U;
        context->nnue_pc[child_ply][1] = 0U;
#endif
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
#if MAKHOS_NNUE_U2
    const int32_t *parent_psqt_r = context->nnue_psqt[parent_slot][0];
    const int32_t *parent_psqt_b = context->nnue_psqt[parent_slot][1];
    int32_t *child_psqt_r = context->nnue_psqt[child_ply][0];
    int32_t *child_psqt_b = context->nnue_psqt[child_ply][1];
#endif
    Position parent = context->line[child_ply - 1];
#if MAKHOS_NNUE_U3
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
#if MAKHOS_NNUE_V4
    context->nnue_hk[child_ply] = (child.kings != 0U) ? 1U : 0U;
#endif
#else
    uint16_t removed[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t added[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t removed_count;
    uint32_t added_count;
    if (!native_nnue_perspective_delta(parent, child, RED, removed, &removed_count, added,
                                       &added_count, pin_clock_zero)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    update_accumulator_sums_fast_avx2(&native_nnue_model->scalar, parent_sums_r, child_sums_r,
                                      removed, removed_count, added, added_count);
#if MAKHOS_NNUE_U2
    {
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            int32_t psqt0 = parent_psqt_r[b];
            for (uint32_t i = 0U; i < removed_count; ++i)
                if (removed[i] < PSQT_DIMS)
                    psqt0 -= native_nnue_model->scalar.psqt_weights[removed[i]][b];
            for (uint32_t i = 0U; i < added_count; ++i)
                if (added[i] < PSQT_DIMS)
                    psqt0 += native_nnue_model->scalar.psqt_weights[added[i]][b];
            child_psqt_r[b] = psqt0;
        }
        context->nnue_pc[child_ply][0] = (uint8_t)((int)context->nnue_pc[parent_slot][0] +
                                                   (int)added_count - (int)removed_count);
    }
#endif
    if (!native_nnue_perspective_delta(parent, child, BLACK, removed, &removed_count, added,
                                       &added_count, pin_clock_zero)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    update_accumulator_sums_fast_avx2(&native_nnue_model->scalar, parent_sums_b, child_sums_b,
                                      removed, removed_count, added, added_count);
#if MAKHOS_NNUE_U2
    {
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            int32_t psqt1 = parent_psqt_b[b];
            for (uint32_t i = 0U; i < removed_count; ++i)
                if (removed[i] < PSQT_DIMS)
                    psqt1 -= native_nnue_model->scalar.psqt_weights[removed[i]][b];
            for (uint32_t i = 0U; i < added_count; ++i)
                if (added[i] < PSQT_DIMS)
                    psqt1 += native_nnue_model->scalar.psqt_weights[added[i]][b];
            child_psqt_b[b] = psqt1;
        }
        context->nnue_pc[child_ply][1] = (uint8_t)((int)context->nnue_pc[parent_slot][1] +
                                                   (int)added_count - (int)removed_count);
    }
#endif
#endif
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

#if MAKHOS_NNUE_V4
static inline void native_nnue_init_atanh_lut(void) {
}

#ifndef MAKHOS_NNUE_V4_CP_SCALE
#define MAKHOS_NNUE_V4_CP_SCALE 280
#endif

static inline int native_nnue_score_from_sum(int32_t output_sum) {
    /* Direct-CP logit output: output_sum is Q14 normalized by MAKHOS_NNUE_V4_CP_SCALE. */
    const int64_t scaled = (int64_t)output_sum * MAKHOS_NNUE_V4_CP_SCALE;
    const int cp = (int)(scaled >= 0 ? (scaled + 8192) >> 14 : -((-scaled + 8192) >> 14));
    if (cp >= MAKHOS_NNUE_CP_CLIP) return MAKHOS_NNUE_CP_CLIP;
    if (cp <= -MAKHOS_NNUE_CP_CLIP) return -MAKHOS_NNUE_CP_CLIP;
    return cp;
}
#elif MAKHOS_NNUE_FAST_AVX2
#if MAKHOS_NNUE_U2
enum { MAKHOS_NNUE_ATANH_LUT_SIZE = 16343 };
#define MAKHOS_NNUE_OUTPUT_DENOM 16384.0
#else
enum { MAKHOS_NNUE_ATANH_LUT_SIZE = 24323 };
#define MAKHOS_NNUE_OUTPUT_DENOM (127.0 * 192.0)
#endif
static int16_t native_nnue_atanh_lut[MAKHOS_NNUE_ATANH_LUT_SIZE];

static void native_nnue_init_atanh_lut(void) {
    for (int s = 0; s < MAKHOS_NNUE_ATANH_LUT_SIZE; ++s) {
        const double normalized = (double)s / MAKHOS_NNUE_OUTPUT_DENOM;
        const double centipawns = 600.0 * atanh(normalized);
        native_nnue_atanh_lut[s] = (int16_t)floor(centipawns + 0.5);
    }
}

static inline int native_nnue_score_from_sum(int32_t output_sum) {
    if (output_sum >= MAKHOS_NNUE_ATANH_LUT_SIZE) return MAKHOS_NNUE_CP_CLIP;
    if (output_sum <= -MAKHOS_NNUE_ATANH_LUT_SIZE) return -MAKHOS_NNUE_CP_CLIP;
    return output_sum >= 0 ? (int)native_nnue_atanh_lut[output_sum]
                           : -(int)native_nnue_atanh_lut[-output_sum];
}
#else
static int native_nnue_score_from_sum(int32_t output_sum) {
#if MAKHOS_NNUE_U2
    const double normalized = (double)output_sum / 16384.0;
#else
    const double normalized = (double)output_sum / (127.0 * 192.0);
#endif
    const double normalized_clip = 0.9974579674738373; /* tanh(2000 / 600) */
    if (normalized >= normalized_clip) return MAKHOS_NNUE_CP_CLIP;
    if (normalized <= -normalized_clip) return -MAKHOS_NNUE_CP_CLIP;
    const double centipawns = 600.0 * atanh(normalized);
    return centipawns >= 0.0 ? (int)floor(centipawns + 0.5) : (int)ceil(centipawns - 0.5);
}
#endif

static int native_nnue_evaluate(NativeSearchContext *context, Position position,
                                uint8_t perspective, int ply) {
    const bool pin_clock_zero = context != NULL && search_clock_off(context);
    if (!pin_clock_zero && position.reversible_plies >= 80) return 0;
    int32_t output_sum = 0;
#if MAKHOS_NNUE_FAST_AVX2
    if (MAKHOS_UNLIKELY(context == NULL || ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY ||
                        (perspective != RED && perspective != BLACK) ||
                        !native_nnue_ensure_accumulator(context, ply))) {
        if (context != NULL) {
            context->allocation_failed = true;
            context->stopped = true;
        }
        return 0;
    }
    const int first = perspective == RED ? 0 : 1;
    const int second = first ^ 1;
    const uint8_t eval_slot = context->nnue_slot[ply];
#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_V4
    const size_t bucket =
        v4_piece_king_bucket(context->nnue_pc[eval_slot][first], context->nnue_hk[eval_slot] != 0U);
#else
    const size_t bucket = u2_piece_bucket(context->nnue_pc[eval_slot][first]);
#endif
#endif
#if MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2
    output_sum = evaluate_accumulator_sums_sparse_avx2(
        native_nnue_model, context->nnue_sums[eval_slot][first],
        context->nnue_sums[eval_slot][second], bucket, context->nnue_psqt[eval_slot][first][bucket],
        context->nnue_psqt[eval_slot][second][bucket]);
#else
    output_sum = evaluate_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar, context->nnue_sums[eval_slot][first],
        context->nnue_sums[eval_slot][second]
#if MAKHOS_NNUE_U2
        ,
        bucket, context->nnue_psqt[eval_slot][first][bucket],
        context->nnue_psqt[eval_slot][second][bucket]
#endif
    );
#endif
#else
    if (context == NULL || ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY ||
        !native_nnue_ensure_accumulator(context, ply) ||
        !makhos_nnue_avx2_eval(native_nnue_model, &context->nnue_stack[ply], perspective,
                               &output_sum)) {
        if (context != NULL) {
            context->allocation_failed = true;
            context->stopped = true;
        }
        return 0;
    }
#endif
#if MAKHOS_NNUE_PARITY_GUARD
    uint16_t red[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t black[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t red_count = 0U;
    uint32_t black_count = 0U;
    int32_t refreshed_sum = 0;
    if (!native_nnue_features(position, RED, red, &red_count, pin_clock_zero) ||
        !native_nnue_features(position, BLACK, black, &black_count, pin_clock_zero) ||
        !makhos_nnue_incremental_eval_full(native_nnue_model, red, red_count, black, black_count,
                                           perspective, &refreshed_sum) ||
        refreshed_sum != output_sum) {
        set_error("NNUE search accumulator differs from full refresh");
        context->allocation_failed = true;
        context->stopped = true;
        return 0;
    }
#endif
    ++context->nnue_evaluations;
    return native_nnue_score_from_sum(output_sum);
}

static int native_nnue_evaluate_leaf_ptr(NativeSearchContext *context, const Position *position,
                                         uint8_t perspective, int ply) {
#if defined(MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL) && MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL &&                 \
    MAKHOS_NNUE_FAST_AVX2 && MAKHOS_NNUE_U3 && MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1
    const bool pin_clock_zero = context != NULL && search_clock_off(context);
    if (!pin_clock_zero && position->reversible_plies >= 80) return 0;
    if (MAKHOS_UNLIKELY(context == NULL || ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY ||
                        (perspective != RED && perspective != BLACK))) {
        if (context != NULL) {
            context->allocation_failed = true;
            context->stopped = true;
        }
        return 0;
    }
    const int first = perspective == RED ? 0 : 1;
    const int second = first ^ 1;
    int32_t output_sum = 0;
    if (context->nnue_valid[ply]) {
        const uint8_t slot = context->nnue_slot[ply];
#if MAKHOS_NNUE_V4
        const size_t bucket =
            v4_piece_king_bucket(context->nnue_pc[slot][first], context->nnue_hk[slot] != 0U);
#else
        const size_t bucket = u2_piece_bucket(context->nnue_pc[slot][first]);
#endif
        output_sum = evaluate_accumulator_sums_sparse_avx2(
            native_nnue_model, context->nnue_sums[slot][first], context->nnue_sums[slot][second],
            bucket, context->nnue_psqt[slot][first][bucket],
            context->nnue_psqt[slot][second][bucket]);
    } else {
        int parent_ply = ply - 1;
#if defined(MAKHOS_SPEEDPACK_V4_NNUE) && MAKHOS_SPEEDPACK_V4_NNUE && MAKHOS_V4_S2_CHAIN
        /* Capture replies often erase the preceding mover's new features.
         * On clockless lines, fold missing capture parents directly into this
         * leaf's exact board-to-board delta while preserving quiet branch points. */
        if (pin_clock_zero) {
            const Position *after = position;
            while (parent_ply > 0 && !context->nnue_valid[parent_ply]) {
                const Position *before = &context->line[parent_ply];
                if (before->turn == RED ? before->black == after->black : before->red == after->red)
                    break;
                after = before;
                --parent_ply;
            }
        }
#endif
        if (MAKHOS_UNLIKELY(ply == 0 || !native_nnue_ensure_accumulator(context, parent_ply))) {
            context->allocation_failed = true;
            context->stopped = true;
            return 0;
        }
        const Position *parent = &context->line[parent_ply];
        if (MAKHOS_UNLIKELY(!pin_clock_zero && parent->reversible_plies >= 80)) {
            set_error("NNUE delta position cannot be encoded");
            context->allocation_failed = true;
            context->stopped = true;
            return 0;
        }
#if defined(MAKHOS_SPEEDPACK_V4_NNUE) && MAKHOS_SPEEDPACK_V4_NNUE
        U3DualDelta delta;
        u3_compute_dual_delta_v4(parent, position, &delta, pin_clock_zero);
        const uint8_t pslot = context->nnue_slot[parent_ply];
        const size_t bucket =
            v4_piece_king_bucket((uint8_t)count_bits(delta.child_occ), position->kings != 0U);
        if (delta.rc == 0U && delta.ac == 0U) {
            output_sum = evaluate_accumulator_sums_sparse_avx2(
                native_nnue_model, context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second], bucket, context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]);
        } else {
            const uint16_t *rem_first = first == 0 ? delta.rem_r : delta.rem_b;
            const uint16_t *add_first = first == 0 ? delta.add_r : delta.add_b;
            const uint16_t *rem_second = first == 0 ? delta.rem_b : delta.rem_r;
            const uint16_t *add_second = first == 0 ? delta.add_b : delta.add_r;
            output_sum = evaluate_leaf_delta_fast_v4(
                native_nnue_model, context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second], rem_first, delta.rc_base, delta.rc, add_first,
                delta.ac_base, delta.ac, rem_second, delta.rc_base, delta.rc, add_second,
                delta.ac_base, delta.ac, bucket, context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]);
            ++context->nnue_updates;
        }
#else
        uint16_t rem_r[MAKHOS_NNUE_MAX_ACTIVE];
        uint16_t add_r[MAKHOS_NNUE_MAX_ACTIVE];
        uint16_t rem_b[MAKHOS_NNUE_MAX_ACTIVE];
        uint16_t add_b[MAKHOS_NNUE_MAX_ACTIVE];
        uint32_t rc = 0U;
        uint32_t ac = 0U;
        uint32_t child_occ = 0U;
        u3_compute_dual_delta(parent, position, rem_r, rem_b, &rc, add_r, add_b, &ac, &child_occ,
                              pin_clock_zero);
        const uint8_t pslot = context->nnue_slot[ply - 1];
#if MAKHOS_NNUE_V4
        const size_t bucket =
            v4_piece_king_bucket((uint8_t)count_bits(child_occ), position->kings != 0U);
#else
        const size_t bucket = u2_piece_bucket((uint8_t)count_bits(child_occ));
#endif
        if (rc == 0U && ac == 0U) {
            output_sum = evaluate_accumulator_sums_sparse_avx2(
                native_nnue_model, context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second], bucket, context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]);
        } else {
            const uint16_t *rem_first = first == 0 ? rem_r : rem_b;
            const uint16_t *add_first = first == 0 ? add_r : add_b;
            const uint16_t *rem_second = first == 0 ? rem_b : rem_r;
            const uint16_t *add_second = first == 0 ? add_b : add_r;
            output_sum = evaluate_leaf_delta_fast_avx2(
                native_nnue_model, context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second], rem_first, rc, add_first, ac, rem_second, rc,
                add_second, ac, bucket, context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]);
            ++context->nnue_updates;
        }
#endif
    }
#if MAKHOS_NNUE_PARITY_GUARD
    uint16_t red[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t black[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t red_count = 0U;
    uint32_t black_count = 0U;
    int32_t refreshed_sum = 0;
    if (!native_nnue_features(*position, RED, red, &red_count, pin_clock_zero) ||
        !native_nnue_features(*position, BLACK, black, &black_count, pin_clock_zero) ||
        !makhos_nnue_incremental_eval_full(native_nnue_model, red, red_count, black, black_count,
                                           perspective, &refreshed_sum) ||
        refreshed_sum != output_sum) {
        set_error("NNUE leaf evaluator differs from full refresh");
        context->allocation_failed = true;
        context->stopped = true;
        return 0;
    }
#endif
    ++context->nnue_evaluations;
    return native_nnue_score_from_sum(output_sum);
#else
    return native_nnue_evaluate(context, *position, perspective, ply);
#endif
}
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

static inline size_t native_tt_index(const NativeSearchContext *context, uint64_t key) {
#if MAKHOS_TT_CLUSTER16
    size_t clusters = context->tt_count >> 2;
    size_t cluster;
#if MAKHOS_NATIVE_LAZY_SMP
    if (!context->tt_power_of_two) {
        cluster = (size_t)(((unsigned __int128)key * (unsigned __int128)clusters) >> 64);
    } else
#endif
    {
        cluster = (size_t)(key & (clusters - 1U));
    }
    return cluster << 2;
#else
#if MAKHOS_NATIVE_LAZY_SMP
    /* A free-size Hash maps the key by its multiply-high product; a
     * power-of-two Hash keeps the mask, so one thread replays the private-TT
     * search node for node. */
    if (!context->tt_power_of_two) {
        return (size_t)(((unsigned __int128)key * (unsigned __int128)context->tt_count) >> 64);
    }
#endif
    return (size_t)(key & (context->tt_count - 1));
#endif
}

#if MAKHOS_TT_CLUSTER16
static inline uint16_t encode_tt16_move(const Move *move) {
    if (move == NULL || move->path_len == 0) return 0U;
    uint32_t from = (uint32_t)(move->path[0] & 31U);
    uint32_t to = (uint32_t)(move->path[move->path_len - 1] & 31U);
    uint32_t cap = move->capture_count < 7U ? (uint32_t)move->capture_count : 7U;
    uint32_t h = (uint32_t)(move->promotes != 0);
    for (uint8_t i = 0; i < move->capture_count; ++i) {
        h = h * 33U + (uint32_t)(move->captured[i] + 1U);
    }
    uint16_t sig = (uint16_t)(from | (to << 5) | (cap << 10) | ((h & 7U) << 13));
    return sig == 0U ? 0x2000U : sig;
}
#endif

#if defined(_WIN32)
static INIT_ONCE makhos_lp_once = INIT_ONCE_STATIC_INIT;
static size_t makhos_lp_min_bytes = 0U;

static BOOL CALLBACK makhos_init_large_pages_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    SIZE_T min_lp = GetLargePageMinimum();
    if (min_lp == 0U) return TRUE;
    /* Load advapi32 dynamically so static DLL imports stay KERNEL32.dll-only. */
    HMODULE advapi = LoadLibraryA("advapi32.dll");
    if (advapi == NULL) return TRUE;
    typedef BOOL(WINAPI * OpenProcessTokenFn)(HANDLE, DWORD, PHANDLE);
    typedef BOOL(WINAPI * LookupPrivilegeValueAFn)(LPCSTR, LPCSTR, PLUID);
    typedef BOOL(WINAPI * AdjustTokenPrivilegesFn)(HANDLE, BOOL, PTOKEN_PRIVILEGES, DWORD,
                                                   PTOKEN_PRIVILEGES, PDWORD);
    OpenProcessTokenFn pOpenProcessToken = NULL;
    LookupPrivilegeValueAFn pLookupPrivilegeValueA = NULL;
    AdjustTokenPrivilegesFn pAdjustTokenPrivileges = NULL;
    FARPROC fp_open = GetProcAddress(advapi, "OpenProcessToken");
    FARPROC fp_lookup = GetProcAddress(advapi, "LookupPrivilegeValueA");
    FARPROC fp_adjust = GetProcAddress(advapi, "AdjustTokenPrivileges");
    memcpy(&pOpenProcessToken, &fp_open, sizeof(pOpenProcessToken));
    memcpy(&pLookupPrivilegeValueA, &fp_lookup, sizeof(pLookupPrivilegeValueA));
    memcpy(&pAdjustTokenPrivileges, &fp_adjust, sizeof(pAdjustTokenPrivileges));
    if (pOpenProcessToken && pLookupPrivilegeValueA && pAdjustTokenPrivileges) {
        HANDLE token = NULL;
        if (pOpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
            TOKEN_PRIVILEGES tp;
            memset(&tp, 0, sizeof(tp));
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            if (pLookupPrivilegeValueA(NULL, "SeLockMemoryPrivilege", &tp.Privileges[0].Luid)) {
                SetLastError(0);
                if (pAdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL) &&
                    GetLastError() == ERROR_SUCCESS) {
                    makhos_lp_min_bytes = (size_t)min_lp;
                }
            }
            CloseHandle(token);
        }
    }
    FreeLibrary(advapi);
    return TRUE;
}

static void *alloc_tt_large_or_aligned64(size_t count, size_t elem_size, bool *used_large_pages) {
    *used_large_pages = false;
    if (elem_size != 0U && count > SIZE_MAX / elem_size) return NULL;
    size_t bytes = count * elem_size;
    if (bytes == 0U) return NULL;
    InitOnceExecuteOnce(&makhos_lp_once, makhos_init_large_pages_cb, NULL, NULL);
    if (makhos_lp_min_bytes != 0U && bytes >= makhos_lp_min_bytes) {
        size_t lp = makhos_lp_min_bytes;
        if (bytes <= SIZE_MAX - (lp - 1U)) {
            size_t rounded = ((bytes + lp - 1U) / lp) * lp;
            void *ptr = VirtualAlloc(NULL, rounded, MEM_RESERVE | MEM_COMMIT | MEM_LARGE_PAGES,
                                     PAGE_READWRITE);
            if (ptr != NULL) {
                *used_large_pages = true;
                return ptr;
            }
        }
    }
    void *ptr = _aligned_malloc(bytes, 64U);
    if (ptr != NULL) memset(ptr, 0, bytes);
    return ptr;
}

static void free_tt_large_or_aligned64(void *ptr, bool used_large_pages) {
    if (ptr == NULL) return;
    if (used_large_pages) {
        VirtualFree(ptr, 0, MEM_RELEASE);
    } else {
        _aligned_free(ptr);
    }
}
#else
static void *alloc_tt_large_or_aligned64(size_t count, size_t elem_size, bool *used_large_pages) {
    *used_large_pages = false;
    if (elem_size != 0U && count > SIZE_MAX / elem_size) return NULL;
    size_t bytes = count * elem_size;
    if (bytes == 0U) return NULL;
    const size_t hp = (size_t)2U << 20;
    void *ptr = NULL;
    if (bytes >= hp && bytes <= SIZE_MAX - (hp - 1U)) {
        size_t rounded = ((bytes + hp - 1U) / hp) * hp;
        if (posix_memalign(&ptr, hp, rounded) == 0 && ptr != NULL) {
#if defined(MADV_HUGEPAGE)
            if (madvise(ptr, rounded, MADV_HUGEPAGE) == 0) {
                *used_large_pages = true;
            }
#endif
            memset(ptr, 0, bytes);
            return ptr;
        }
        ptr = NULL;
    }
    if (posix_memalign(&ptr, 64U, bytes) != 0) return NULL;
    memset(ptr, 0, bytes);
    return ptr;
}

static void free_tt_large_or_aligned64(void *ptr, bool used_large_pages) {
    (void)used_large_pages;
    free(ptr);
}
#endif

#if MAKHOS_TT_CLUSTER16
static void *alloc_tt_aligned64(size_t count, size_t elem_size) {
    size_t bytes = count * elem_size;
    if (count != 0 && bytes / count != elem_size) return NULL;
#if defined(_WIN32)
    void *ptr = _aligned_malloc(bytes, 64);
    if (ptr != NULL) memset(ptr, 0, bytes);
    return ptr;
#else
    void *ptr = NULL;
    if (posix_memalign(&ptr, 64, bytes) != 0) return NULL;
    memset(ptr, 0, bytes);
    return ptr;
#endif
}

static void free_tt_aligned64(void *ptr) {
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    free(ptr);
#endif
}
#endif

#if MAKHOS_LOCKLESS_TT
/*
 * Lockless shared TT.  Every entry is NATIVE_TT_WORDS 64-bit words that threads
 * read and write only with relaxed atomics, so concurrent access is not a data
 * race. Word 0 stores the key XOR the payload words. A reader that mixes words
 * from two stores decodes a key no probe asks for, so a torn entry is a miss.
 */
_Static_assert(sizeof(NativeTTEntry) == NATIVE_TT_WORDS * sizeof(uint64_t),
               "lockless TT entry must be exact 64-bit words");

static inline uint64_t native_tt_load_word(const NativeTTEntry *slot, size_t word) {
#if defined(__clang__) || defined(__GNUC__)
    return __atomic_load_n(&slot->words[word], __ATOMIC_RELAXED);
#elif defined(_MSC_VER)
    return (uint64_t)ReadNoFence64((const volatile LONG64 *)&slot->words[word]);
#else
    return atomic_load_explicit(&slot->atomic_words[word], memory_order_relaxed);
#endif
}

static inline void native_tt_store_word(NativeTTEntry *slot, size_t word, uint64_t value) {
#if defined(__clang__) || defined(__GNUC__)
    __atomic_store_n(&slot->words[word], value, __ATOMIC_RELAXED);
#elif defined(_MSC_VER)
    WriteNoFence64((volatile LONG64 *)&slot->words[word], (LONG64)value);
#else
    atomic_store_explicit(&slot->atomic_words[word], value, memory_order_relaxed);
#endif
}

static void load_native_tt_entry(NativeSearchContext *context, size_t index,
                                 NativeTTEntry *output) {
    const NativeTTEntry *slot = &context->tt[index];
    uint64_t w0 = native_tt_load_word(slot, 0);
    for (size_t word = 1; word < NATIVE_TT_WORDS; ++word) {
        uint64_t wi = native_tt_load_word(slot, word);
        output->words[word] = wi;
        w0 ^= wi;
    }
    output->words[0] = w0;
}

static void publish_native_tt_entry(NativeSearchContext *context, size_t index,
                                    const NativeTTEntry *entry) {
    NativeTTEntry *slot = &context->tt[index];
    uint64_t w0 = entry->words[0];
    for (size_t word = 1; word < NATIVE_TT_WORDS; ++word) {
        uint64_t wi = entry->words[word];
        native_tt_store_word(slot, word, wi);
        w0 ^= wi;
    }
    native_tt_store_word(slot, 0, w0);
}
#elif MAKHOS_SHARED_TT
static void lock_native_tt(NativeSearchContext *context, size_t index) {
    if (!context->tt_requires_lock) return;
    atomic_flag *lock = &context->shared_tt->locks[index & (MAKHOS_SHARED_TT_LOCKS - 1)].flag;
    while (atomic_flag_test_and_set_explicit(lock, memory_order_acquire)) {
        /* TT critical sections only copy or replace one 40-byte entry. */
    }
}

static void unlock_native_tt(NativeSearchContext *context, size_t index) {
    if (!context->tt_requires_lock) return;
    atomic_flag_clear_explicit(
        &context->shared_tt->locks[index & (MAKHOS_SHARED_TT_LOCKS - 1)].flag,
        memory_order_release);
}

static void load_native_tt_entry(NativeSearchContext *context, size_t index,
                                 NativeTTEntry *output) {
    lock_native_tt(context, index);
    *output = context->tt[index];
    unlock_native_tt(context, index);
}
#endif

static int native_count_bits(uint32_t bits) {
#if (defined(__clang__) || defined(__GNUC__))
    return __builtin_popcount(bits);
#elif defined(_MSC_VER)
    return (int)__popcnt(bits);
#else
    return __builtin_popcount(bits);
#endif
}

static bool same_search_position(Position left, Position right) {
    return left.red == right.red && left.black == right.black && left.kings == right.kings &&
           left.turn == right.turn;
}

static inline bool same_search_position_ptr(const Position *left, const Position *right) {
    return left->red == right->red && left->black == right->black && left->kings == right->kings &&
           left->turn == right->turn;
}

static inline bool same_history_entry_ptr(const MakhosHistoryEntry *entry,
                                          const Position *position) {
    return entry->red == position->red && entry->black == position->black &&
           entry->kings == position->kings && entry->turn == position->turn;
}

/* The clock rule is off for this search (MAKHOS_NO_PROGRESS_OFF). */
static inline bool search_clock_off(const NativeSearchContext *context) {
    return context->no_progress_plies == MAKHOS_NO_PROGRESS_OFF;
}

/* Draw by the rules of this search besides repetition: the no-progress clock.
 * With the clock off (MAKHOS_NO_PROGRESS_OFF, 255) no line reaches it, because
 * the clock-horizon leaf (search_clock_horizon) comes first.
 * One king against one king is an ordinary position under both rules. */
static inline bool search_rules_draw(const NativeSearchContext *context, Position position) {
    return position.reversible_plies >= context->no_progress_plies;
}

/* Clock off: a line this many quiet plies deep ends as a leaf. */
static inline bool search_clock_horizon(const NativeSearchContext *context, Position position) {
    return search_clock_off(context) &&
           position.reversible_plies >= MAKHOS_NO_PROGRESS_OFF_LINE_HORIZON;
}

static inline bool search_rules_draw_ptr(const NativeSearchContext *context,
                                         const Position *position) {
    return position->reversible_plies >= context->no_progress_plies;
}

static inline bool search_clock_horizon_ptr(const NativeSearchContext *context,
                                            const Position *position) {
    return search_clock_off(context) &&
           position->reversible_plies >= MAKHOS_NO_PROGRESS_OFF_LINE_HORIZON;
}

static bool same_move(const Move *left, const Move *right) {
    return left->path_len == right->path_len && left->capture_count == right->capture_count &&
           left->promotes == right->promotes &&
           memcmp(left->path, right->path, left->path_len) == 0 &&
           memcmp(left->captured, right->captured, left->capture_count) == 0;
}

static bool same_packed_killer(const Move *move, const MakhosPackedMove *packed) {
    return move->path_len == packed->path_len && move->capture_count == packed->capture_count &&
           move->promotes == packed->promotes &&
           memcmp(move->path, packed->path, move->path_len) == 0 &&
           memcmp(move->captured, packed->captured, move->capture_count) == 0;
}

static void compact_tt_move(NativeCompactMove *output, const Move *move) {
    memset(output, 0, sizeof(*output));
    uint8_t low_path_count = move->path_len < 12 ? move->path_len : 12;
    for (uint8_t index = 0; index < low_path_count; ++index) {
        output->path_low |= (uint64_t)(move->path[index] & 31) << (index * 5);
    }
    for (uint8_t index = 12; index < move->path_len; ++index) {
        output->path_high_meta |= (uint32_t)(move->path[index] & 31) << ((index - 12) * 5);
    }
    uint8_t low_capture_count = move->capture_count < 12 ? move->capture_count : 12;
    for (uint8_t index = 0; index < low_capture_count; ++index) {
        output->captured_low |= (uint64_t)(move->captured[index] & 31) << (index * 5);
    }
    for (uint8_t index = 12; index < move->capture_count; ++index) {
        output->captured_high_meta |= (uint32_t)(move->captured[index] & 31) << ((index - 12) * 5);
    }
    output->path_high_meta |= (uint32_t)move->path_len << 25;
    output->path_high_meta |= (uint32_t)(move->promotes != 0) << 30;
    output->captured_high_meta |= (uint32_t)move->capture_count << 20;
}

static bool same_compact_tt_move(const Move *move, const NativeCompactMove *compact) {
    uint8_t path_len = (uint8_t)((compact->path_high_meta >> 25) & 31);
    uint8_t capture_count = (uint8_t)((compact->captured_high_meta >> 20) & 31);
    uint8_t promotes = (uint8_t)((compact->path_high_meta >> 30) & 1);
    if (move->path_len != path_len || move->capture_count != capture_count ||
        move->promotes != promotes) {
        return false;
    }
    for (uint8_t index = 0; index < move->path_len; ++index) {
        uint8_t square = index < 12
                             ? (uint8_t)((compact->path_low >> (index * 5)) & 31)
                             : (uint8_t)((compact->path_high_meta >> ((index - 12) * 5)) & 31);
        if (move->path[index] != square) return false;
    }
    for (uint8_t index = 0; index < move->capture_count; ++index) {
        uint8_t square = index < 12
                             ? (uint8_t)((compact->captured_low >> (index * 5)) & 31)
                             : (uint8_t)((compact->captured_high_meta >> ((index - 12) * 5)) & 31);
        if (move->captured[index] != square) return false;
    }
    return true;
}

static void expand_compact_tt_move(Move *output, const NativeCompactMove *compact) {
    memset(&output->next, 0, sizeof(output->next));
    output->path_len = (uint8_t)((compact->path_high_meta >> 25) & 31);
    output->capture_count = (uint8_t)((compact->captured_high_meta >> 20) & 31);
    output->promotes = (uint8_t)((compact->path_high_meta >> 30) & 1);
    uint8_t low_path_count = output->path_len < 12 ? output->path_len : 12;
    for (uint8_t index = 0; index < low_path_count; ++index) {
        output->path[index] = (uint8_t)((compact->path_low >> (index * 5)) & 31);
    }
    for (uint8_t index = 12; index < output->path_len; ++index) {
        output->path[index] = (uint8_t)((compact->path_high_meta >> ((index - 12) * 5)) & 31);
    }
    uint8_t low_capture_count = output->capture_count < 12 ? output->capture_count : 12;
    for (uint8_t index = 0; index < low_capture_count; ++index) {
        output->captured[index] = (uint8_t)((compact->captured_low >> (index * 5)) & 31);
    }
    for (uint8_t index = 12; index < output->capture_count; ++index) {
        output->captured[index] =
            (uint8_t)((compact->captured_high_meta >> ((index - 12) * 5)) & 31);
    }
}
