/* Search defaults, tuning parameters, platform helpers and configuration checks. */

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
