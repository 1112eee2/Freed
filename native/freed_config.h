/*
 * Freed V3.1.0 Single-Source Champion Build Configuration.
 *
 * Included by native/freed_tier_tu.c (and standalone C tests) so Makefile,
 * build.ps1, CI workflows, and release packaging share one authoritative set
 * of search, SMP, tablebase, and MKNNUE9 defines with zero drift.
 */
#ifndef FREED_CONFIG_H
#define FREED_CONFIG_H

#include "freed_v4_time.h"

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
#ifndef MAKHOS_V4_HELPER_DEADLINE
#define MAKHOS_V4_HELPER_DEADLINE 1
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
#ifndef MAKHOS_V4_SPSA60K
#define MAKHOS_V4_SPSA60K 1
#endif
#ifndef MAKHOS_V4_ASP_WINDOW
#define MAKHOS_V4_ASP_WINDOW 50
#endif
#ifndef MAKHOS_V4_S1_MEMO_BITS
#define MAKHOS_V4_S1_MEMO_BITS 14
#endif
#ifndef MAKHOS_V4_S2_CHAIN
#define MAKHOS_V4_S2_CHAIN 1
#endif
#ifndef MAKHOS_V4_RESEARCH_FIX
#define MAKHOS_V4_RESEARCH_FIX 1
#endif
#ifndef MAKHOS_V4_DEEP_STAGED_TT
#define MAKHOS_V4_DEEP_STAGED_TT 1
#endif
#ifndef MAKHOS_RFP_MARGIN
#if MAKHOS_V4_SPSA60K
#define MAKHOS_RFP_MARGIN 131
#else
#define MAKHOS_RFP_MARGIN 130
#endif
#endif
#ifndef MAKHOS_DEEP_NMP_EVAL
#define MAKHOS_DEEP_NMP_EVAL 1
#endif
#ifndef MAKHOS_DEEP_NMP_EVAL_DIV
#if MAKHOS_V4_SPSA60K
#define MAKHOS_DEEP_NMP_EVAL_DIV 129
#else
#define MAKHOS_DEEP_NMP_EVAL_DIV 180
#endif
#endif
#ifndef MAKHOS_PROBCUT
#define MAKHOS_PROBCUT 1
#endif
#ifndef MAKHOS_PROBCUT_MARGIN
#if MAKHOS_V4_SPSA60K
#define MAKHOS_PROBCUT_MARGIN 149
#else
#define MAKHOS_PROBCUT_MARGIN 180
#endif
#endif
#ifndef MAKHOS_RAZORING
#define MAKHOS_RAZORING 1
#endif
#ifndef MAKHOS_RAZOR_MARGIN
#if MAKHOS_V4_SPSA60K
#define MAKHOS_RAZOR_MARGIN 175
#else
#define MAKHOS_RAZOR_MARGIN 220
#endif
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
#if MAKHOS_V4_SPSA60K
#if MAKHOS_RFP_MARGIN != 131 || MAKHOS_DEEP_NMP_EVAL_DIV != 129 || MAKHOS_PROBCUT_MARGIN != 149 || \
    MAKHOS_RAZOR_MARGIN != 175
#error "Freed V4 requires SPSA-60K margins (RFP=131, NMP_DIV=129, PROBCUT=149, RAZOR=175)"
#endif
#else
#if MAKHOS_RFP_MARGIN != 130 || MAKHOS_DEEP_NMP_EVAL_DIV != 180 || MAKHOS_PROBCUT_MARGIN != 180 || \
    MAKHOS_RAZOR_MARGIN != 220
#error "Freed V3 requires RFP=130, NMP_DIV=180, PROBCUT=180, RAZOR=220"
#endif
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
#if MAKHOS_V4_S1_MEMO_BITS == 14
#define FREED_FP_S1 "-s1_14"
#elif MAKHOS_V4_S1_MEMO_BITS > 0
#define FREED_FP_S1 "-s1_custom"
#else
#define FREED_FP_S1 "-s1_0"
#endif
#if MAKHOS_V4_S2_CHAIN
#define FREED_FP_S2S3 "-s2s3"
#else
#define FREED_FP_S2S3 "-s3"
#endif
#if MAKHOS_EARLY_TIME
#define FREED_FP_B1 "-b1"
#else
#define FREED_FP_B1 "-nob1"
#endif
#if MAKHOS_V4_ASP_WINDOW == 50
#define FREED_FP_ASP "-asp50"
#elif MAKHOS_V4_ASP_WINDOW > 0
#define FREED_FP_ASP "-asp"
#else
#define FREED_FP_ASP "-noasp"
#endif
#if MAKHOS_V4_SPSA60K
#define FREED_FP_SPSA "-spsa60k"
#else
#define FREED_FP_SPSA "-v3s"
#endif
#if MAKHOS_V4_CLOCK_GUARD
#define FREED_FP_CLK "-clkguard"
#else
#define FREED_FP_CLK "-noclkguard"
#endif
#define FREED_CONFIG_FINGERPRINT                                                                   \
    "v3.1.0-mknnue9-b8-ft384" FREED_FP_S1 FREED_FP_S2S3 FREED_FP_B1 FREED_FP_ASP                   \
        FREED_FP_SPSA FREED_FP_CLK "-et2k-notune"
#else
#if MAKHOS_EARLY_TIME
#define FREED_FP_B1 "-b1"
#else
#define FREED_FP_B1 "-nob1"
#endif
#if MAKHOS_V4_ASP_WINDOW == 50
#define FREED_FP_ASP "-asp50"
#elif MAKHOS_V4_ASP_WINDOW > 0
#define FREED_FP_ASP "-asp"
#else
#define FREED_FP_ASP "-noasp"
#endif
#if MAKHOS_V4_SPSA60K
#define FREED_FP_SPSA "-spsa60k"
#else
#define FREED_FP_SPSA "-v3s"
#endif
#if MAKHOS_V4_CLOCK_GUARD
#define FREED_FP_CLK "-clkguard"
#else
#define FREED_FP_CLK "-noclkguard"
#endif
#define FREED_CONFIG_FINGERPRINT                                                                   \
    "v3.1.0-hce-s3" FREED_FP_B1 FREED_FP_ASP FREED_FP_SPSA FREED_FP_CLK "-et2k-notune"
#endif

#endif /* FREED_CONFIG_H */
