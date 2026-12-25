/*
 * Freed V3.0.0 Single-Source Champion Build Configuration.
 *
 * Included by native/freed_tier_tu.c (and standalone C tests) so Makefile,
 * build.ps1, CI workflows, and release packaging share one authoritative set
 * of search, SMP, tablebase, and MKNNUE9 defines with zero drift.
 */
#ifndef FREED_CONFIG_H
#define FREED_CONFIG_H

/* Release binaries bake exact champion parameters and ignore stray .tune files. */
#ifndef MAKHOS_TUNABLE
#define MAKHOS_TUNABLE 0
#endif

/* Core TT, SMP, rules, and tablebase capabilities */
#ifndef MAKHOS_SHARED_TT
#define MAKHOS_SHARED_TT 1
#endif
#ifndef MAKHOS_LOCKLESS_TT
#define MAKHOS_LOCKLESS_TT 1
#endif
#ifndef MAKHOS_TT_CLUSTER16
#define MAKHOS_TT_CLUSTER16 1
#endif
#ifndef MAKHOS_NATIVE_LAZY_SMP
#define MAKHOS_NATIVE_LAZY_SMP 1
#endif
#ifndef MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH
#define MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH 1
#endif
#ifndef MAKHOS_PERSISTENT_SMP_POOL
#define MAKHOS_PERSISTENT_SMP_POOL 1
#endif
#ifndef MAKHOS_STRICT_SEARCH_POSITION_KEY
#define MAKHOS_STRICT_SEARCH_POSITION_KEY 1
#endif
#ifndef MAKHOS_TT_CLOCKLESS_KEY
#define MAKHOS_TT_CLOCKLESS_KEY 1
#endif
#ifndef MAKHOS_SEARCH_TB_DRAW
#define MAKHOS_SEARCH_TB_DRAW 1
#endif
#ifndef MAKHOS_SEARCH_TB_WDL
#define MAKHOS_SEARCH_TB_WDL 1
#endif
#ifndef MAKHOS_SEARCH_TB_CLOCKLESS
#define MAKHOS_SEARCH_TB_CLOCKLESS 1
#endif

/* V2 + V3 Search & SMP champion features */
#ifndef MAKHOS_NULL_EVAL_GUARD
#define MAKHOS_NULL_EVAL_GUARD 1
#endif
#ifndef MAKHOS_LMR_LOG
#define MAKHOS_LMR_LOG 1
#endif
#ifndef MAKHOS_HISTORY_GRAVITY
#define MAKHOS_HISTORY_GRAVITY 1
#endif
#ifndef MAKHOS_HISTORY_MALUS
#define MAKHOS_HISTORY_MALUS 1
#endif
#ifndef MAKHOS_SINGULAR
#define MAKHOS_SINGULAR 1
#endif
#ifndef MAKHOS_NULL_VERIFY
#define MAKHOS_NULL_VERIFY 1
#endif
#ifndef MAKHOS_NULL_VERIFY_V2
#define MAKHOS_NULL_VERIFY_V2 1
#endif
#ifndef MAKHOS_SMP_FRONTIER_VOTE
#define MAKHOS_SMP_FRONTIER_VOTE 1
#endif
#ifndef MAKHOS_NMP_TAINT_VERIFY
#define MAKHOS_NMP_TAINT_VERIFY 1
#endif
#ifndef MAKHOS_NMP_TAINT_SMP_ONLY
#define MAKHOS_NMP_TAINT_SMP_ONLY 1
#endif
#ifndef MAKHOS_LAZY_SMP_V3
#define MAKHOS_LAZY_SMP_V3 1
#endif
#ifndef MAKHOS_SPEEDPACK_V3
#define MAKHOS_SPEEDPACK_V3 1
#endif
#ifndef MAKHOS_SPEEDPACK_V3B
#define MAKHOS_SPEEDPACK_V3B 1
#endif
#ifndef MAKHOS_IIR
#define MAKHOS_IIR 1
#endif
#ifndef MAKHOS_IIR_MIN_DEPTH
#define MAKHOS_IIR_MIN_DEPTH 4
#endif
#ifndef MAKHOS_REVERSE_FUTILITY
#define MAKHOS_REVERSE_FUTILITY 1
#endif
#ifndef MAKHOS_RFP_MARGIN
#define MAKHOS_RFP_MARGIN 130
#endif
#ifndef MAKHOS_DEEP_NMP_EVAL
#define MAKHOS_DEEP_NMP_EVAL 1
#endif
#ifndef MAKHOS_DEEP_NMP_EVAL_DIV
#define MAKHOS_DEEP_NMP_EVAL_DIV 180
#endif
#ifndef MAKHOS_PROBCUT
#define MAKHOS_PROBCUT 1
#endif
#ifndef MAKHOS_PROBCUT_MARGIN
#define MAKHOS_PROBCUT_MARGIN 180
#endif
#ifndef MAKHOS_RAZORING
#define MAKHOS_RAZORING 1
#endif
#ifndef MAKHOS_RAZOR_MARGIN
#define MAKHOS_RAZOR_MARGIN 220
#endif
#ifndef MAKHOS_NULL_DEEP_REDUCTION
#define MAKHOS_NULL_DEEP_REDUCTION 5
#endif
#ifndef MAKHOS_SINGULAR_MARGIN
#define MAKHOS_SINGULAR_MARGIN 2
#endif

/* NNUE champion defaults (MKNNUE9 B=8 FT=384 H=32 s285 SpeedPackV4-NNUE) */
#ifndef MAKHOS_NNUE_SEARCH_CANDIDATE
#define MAKHOS_NNUE_SEARCH_CANDIDATE 1
#endif

#if MAKHOS_NNUE_SEARCH_CANDIDATE
#ifndef MAKHOS_NNUE_V9
#define MAKHOS_NNUE_V9 1
#endif
#ifndef MAKHOS_NNUE_BUCKETS
#define MAKHOS_NNUE_BUCKETS 8
#endif
#ifndef MAKHOS_NNUE_FEATURE_WIDTH
#define MAKHOS_NNUE_FEATURE_WIDTH 384
#endif
#ifndef MAKHOS_NNUE_HIDDEN_WIDTH
#define MAKHOS_NNUE_HIDDEN_WIDTH 32
#endif
#ifndef MAKHOS_NNUE_V4_CP_SCALE
#define MAKHOS_NNUE_V4_CP_SCALE 285
#endif
#ifndef MAKHOS_NNUE_FAST_AVX2
#define MAKHOS_NNUE_FAST_AVX2 1
#endif
#ifndef MAKHOS_NNUE_SPARSE_L1
#define MAKHOS_NNUE_SPARSE_L1 1
#endif
#ifndef MAKHOS_SPEEDPACK_V4_NNUE
#define MAKHOS_SPEEDPACK_V4_NNUE 1
#endif
#include "freed_v3_model_pin.h"
#endif

/* Compile-time champion contract guards (fail loudly on any config drift) */
#if MAKHOS_TUNABLE != 0
#error "Freed V3 champion requires MAKHOS_TUNABLE == 0"
#endif
#if MAKHOS_PROBCUT != 1 || MAKHOS_RAZORING != 1 || MAKHOS_SINGULAR != 1 || MAKHOS_LMR_LOG != 1
#error "Freed V3 champion requires PROBCUT=1, RAZORING=1, SINGULAR=1, LMR_LOG=1"
#endif
#if MAKHOS_NULL_DEEP_REDUCTION != 5
#error "Freed V3 champion requires MAKHOS_NULL_DEEP_REDUCTION == 5"
#endif
#if MAKHOS_RFP_MARGIN != 130
#error "Freed V3 champion requires MAKHOS_RFP_MARGIN == 130"
#endif
#if MAKHOS_DEEP_NMP_EVAL_DIV != 180
#error "Freed V3 champion requires MAKHOS_DEEP_NMP_EVAL_DIV == 180"
#endif
#if MAKHOS_PROBCUT_MARGIN != 180 || MAKHOS_RAZOR_MARGIN != 220
#error "Freed V3 champion requires PROBCUT=180 and RAZOR=220"
#endif
#if !MAKHOS_NULL_VERIFY_V2 || !MAKHOS_LAZY_SMP_V3 || !MAKHOS_SMP_FRONTIER_VOTE ||                  \
    !MAKHOS_NMP_TAINT_VERIFY || !MAKHOS_NMP_TAINT_SMP_ONLY
#error "Freed V3 champion requires NULL_VERIFY_V2, LAZY_SMP_V3, FrontierVote, and SMP NmpTaint"
#endif
#if MAKHOS_NNUE_SEARCH_CANDIDATE
#if !MAKHOS_NNUE_V9 || MAKHOS_NNUE_BUCKETS != 8 || MAKHOS_NNUE_FEATURE_WIDTH != 384 ||             \
    MAKHOS_NNUE_HIDDEN_WIDTH != 32 || MAKHOS_NNUE_V4_CP_SCALE != 285 || !MAKHOS_SPEEDPACK_V4_NNUE
#error "Freed V3 champion NNUE requires MKNNUE9 B=8 FT=384 H=32 s285 SpeedPackV4-NNUE"
#endif
#define FREED_CONFIG_FINGERPRINT                                                                   \
    "v3.0.0-mknnue9-b8-ft384-h32-s285-sp4-c3c6d-nv2-smpv3-lmr75_223-nmp5-rfp130-notune"
#else
#define FREED_CONFIG_FINGERPRINT "v3.0.0-hce-c3c6d-nv2-smpv3-lmr75_223-nmp5-rfp130-notune"
#endif

#endif /* FREED_CONFIG_H */
