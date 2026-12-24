/*
 * Freed V3 Multi-TU Static Dispatch Interface.
 *
 * Each x86-64 ISA tier compiles native/freed_tier_tu.c with its own target
 * flags and MAKHOS_API=static so all engine symbols remain TU-local (zero
 * cross-tier symbol collisions, 100% full cross-module inlining and PGO).
 * Each object file exports exactly one entry symbol returning FreedTierOps.
 */
#ifndef FREED_DISPATCH_H
#define FREED_DISPATCH_H

#include <stdint.h>

#include "makhos_endgame_tb.h"
#include "makhos_types.h"

typedef int32_t (*FreedTBProbeFn)(const MakhosTBSet *set, const MakhosEndgamePosition *position,
                                  MakhosTBProbe *output);

typedef void (*FreedInfoCallback)(int depth, int score, uint64_t nodes, uint32_t elapsed_ms,
                                  const MakhosPackedMove *pv, uint8_t pv_length, void *user_data);

typedef struct {
    const char *tier_name;
    int isa_tier_id;
    int nnue_compiled;
    int lazy_smp_compiled;
    int tb_clockless_compiled;
    int smart_time_v2_compiled;
    int smart_time_v4_compiled;
    int (*smart_time_v4_budget)(int time_ms, int inc_ms, int moves_to_go, int piece_count,
                                int clock_off, int *out_opt_ms, int *out_max_ms);

    /* NNUE */
    int (*nnue_load_model)(const char *path);
    int (*nnue_ready)(void);
    const char *(*nnue_feature_abi)(void);
    const char *(*nnue_model_sha256)(void);
    const char *(*nnue_source_model_sha256)(void);
    const char *(*nnue_last_error)(void);

    /* Metadata & rules helpers */
    int (*search_abi_version)(void);
    uint64_t (*tt_entry_bytes)(void);
    int (*evaluate)(uint32_t red, uint32_t black, uint32_t kings, int turn, int reversible_plies,
                    int *score);
    int (*legal_moves)(Position pos, MoveList *out);
    int (*search_one_shot)(uint32_t red, uint32_t black, uint32_t kings, int turn,
                           int reversible_plies, int max_depth, int time_ms, int no_progress_plies,
                           int repetition_limit, int hash_power, const MakhosHistoryEntry *history,
                           uint32_t history_count, MakhosSearchResult *result);

    /* Persistent 1T search */
    void *(*search_create)(int hash_power);
    void (*search_destroy)(void *handle);
    int (*search_clear)(void *handle);
    int (*search_set_soft_time_ms)(void *handle, int soft_time_ms);
    int (*search_set_max_nodes)(void *handle, uint64_t max_nodes);
    int (*search_set_info_callback)(void *handle, FreedInfoCallback cb, void *user_data);
    int (*search_request_stop)(void *handle);
    int (*search_attach_tb)(void *handle, const MakhosTBSet *set, FreedTBProbeFn probe,
                            uint32_t no_progress_plies, uint32_t max_pieces);
    int (*search_tb_counters)(void *handle, uint64_t *output);
    uint64_t (*search_tb_decisive_cutoffs)(void *handle);
    int (*search_run)(void *handle, uint32_t red, uint32_t black, uint32_t kings, int turn,
                      int reversible_plies, int max_depth, int time_ms, int no_progress_plies,
                      int repetition_limit, const MakhosHistoryEntry *history,
                      uint32_t history_count, MakhosSearchResult *result);

    /* Persistent Lazy SMP */
    void *(*smp_create)(int threads, uint64_t tt_entries);
    void (*smp_destroy)(void *handle);
    int (*smp_clear)(void *handle);
    int (*smp_set_soft_time_ms)(void *handle, int soft_time_ms);
    int (*smp_set_max_nodes)(void *handle, uint64_t max_nodes);
    int (*smp_set_info_callback)(void *handle, FreedInfoCallback cb, void *user_data);
    int (*smp_request_stop)(void *handle);
    int (*smp_attach_tb)(void *handle, const MakhosTBSet *set, FreedTBProbeFn probe,
                         uint32_t no_progress_plies, uint32_t max_pieces);
    int (*smp_tb_counters)(void *handle, uint64_t *output);
    uint64_t (*smp_tb_decisive_cutoffs)(void *handle);
    int (*smp_run)(void *handle, uint32_t red, uint32_t black, uint32_t kings, int turn,
                   int reversible_plies, int max_depth, int time_ms, int no_progress_plies,
                   int repetition_limit, const MakhosHistoryEntry *history, uint32_t history_count,
                   MakhosSearchResult *result);

    /* Clockless TB2-6 */
    int32_t (*tbc_open)(const char *directory, uint32_t max_pieces, void **output,
                        int32_t *failed_key);
    void (*tbc_release)(void *set);
    uint32_t (*tbc_signature_count)(const void *set);
    int32_t (*tbc_verify)(void *set, uint32_t index);
    int32_t (*tbc_probe)(const MakhosTBSet *set, const MakhosEndgamePosition *p,
                         MakhosTBProbe *out);
    int32_t (*tbc_probe_root7)(MakhosTBSet *set, const MakhosEndgamePosition *p,
                               MakhosTBProbe *out);

    /* CLI utilities */
    int (*cmd_perft)(int depth);
    int (*cmd_position_perft)(const char *pos, int depth);
    int (*cmd_moves)(const char *pos);
    int (*cmd_move_states)(const char *pos, int clock);
} FreedTierOps;

const FreedTierOps *freed_tier_ops_x86_64(void);
const FreedTierOps *freed_tier_ops_sse41_popcnt(void);
const FreedTierOps *freed_tier_ops_avx2(void);
const FreedTierOps *freed_tier_ops_bmi2(void);
const FreedTierOps *freed_tier_ops_avxvnni(void);
const FreedTierOps *freed_tier_ops_avx512vnni(void);
const FreedTierOps *freed_tier_ops_arm64_neon(void);
const FreedTierOps *freed_tier_ops_arm64_dotprod(void);
const FreedTierOps *freed_tier_ops_native(void);

#endif /* FREED_DISPATCH_H */
