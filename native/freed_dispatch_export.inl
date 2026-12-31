/*
 * Included strictly at the end of native/freed_tier_tu.c to expose a single
 * FreedTierOps descriptor for this ISA translation unit.
 */
#ifndef FREED_TIER_ENTRY
#error "FREED_TIER_ENTRY must be defined when compiling freed_tier_tu.c"
#endif
#ifndef FREED_TIER_NAME
#error "FREED_TIER_NAME must be defined when compiling freed_tier_tu.c"
#endif
#ifndef FREED_TIER_ID
#define FREED_TIER_ID 0
#endif
#define FREED_TIER_STR_(x) #x
#define FREED_TIER_STR(x) FREED_TIER_STR_(x)

static int freed_wrap_legal_moves(Position pos, MoveList *out) {
    if (out == NULL) return 1;
    generate_moves(pos, out);
    return 0;
}

#if MAKHOS_SEARCH_TB_CLOCKLESS
static int32_t freed_wrap_tbc_open(const char *directory, uint32_t max_pieces, void **output,
                                   int32_t *failed_key) {
    MakhosTBCSet *set = NULL;
    int32_t rc = makhos_tbc_set_open(directory, max_pieces, &set, failed_key);
    if (output != NULL) *output = set;
    return rc;
}

static void freed_wrap_tbc_release(void *set) {
    makhos_tbc_set_release((MakhosTBCSet *)set);
}

static uint32_t freed_wrap_tbc_signature_count(const void *set) {
    return makhos_tbc_set_signature_count((const MakhosTBCSet *)set);
}

static int32_t freed_wrap_tbc_verify(void *set, uint32_t index) {
    return makhos_tbc_set_verify((MakhosTBCSet *)set, index);
}
#endif

static const FreedTierOps FREED_TIER_OPS_INSTANCE = {
    .tier_name = FREED_TIER_STR(FREED_TIER_NAME),
    .config_fingerprint = FREED_CONFIG_FINGERPRINT,
    .isa_tier_id = FREED_TIER_ID,
    .nnue_compiled = MAKHOS_NNUE_SEARCH_CANDIDATE ? 1 : 0,
    .lazy_smp_compiled = MAKHOS_NATIVE_LAZY_SMP ? 1 : 0,
    .tb_clockless_compiled = MAKHOS_SEARCH_TB_CLOCKLESS ? 1 : 0,
    .smart_time_v2_compiled = 1,

#if MAKHOS_NNUE_SEARCH_CANDIDATE
    .nnue_load_model = makhos_search_nnue_load_model,
    .nnue_load_model_memory = makhos_search_nnue_load_model_memory,
    .nnue_ready = makhos_search_nnue_ready,
    .nnue_feature_abi = makhos_search_nnue_feature_abi,
    .nnue_model_sha256 = makhos_search_nnue_model_sha256,
    .nnue_source_model_sha256 = makhos_search_nnue_source_model_sha256,
    .nnue_last_error = makhos_search_nnue_last_error,
#else
    .nnue_load_model = NULL,
    .nnue_load_model_memory = NULL,
    .nnue_ready = NULL,
    .nnue_feature_abi = NULL,
    .nnue_model_sha256 = NULL,
    .nnue_source_model_sha256 = NULL,
    .nnue_last_error = NULL,
#endif

    .search_abi_version = makhos_search_abi_version,
    .tt_entry_bytes = makhos_search_tt_entry_bytes,
    .evaluate = makhos_evaluate,
    .legal_moves = freed_wrap_legal_moves,
    .search_one_shot = makhos_search,

    .search_create = makhos_search_create,
    .search_destroy = makhos_search_destroy,
    .search_clear = makhos_search_clear,
    .search_set_soft_time_ms = makhos_search_set_soft_time_ms,
    .search_set_max_nodes = makhos_search_set_max_nodes,
    .search_set_info_callback = makhos_search_set_info_callback,
    .search_request_stop = makhos_search_request_stop,
#if MAKHOS_SEARCH_TB_DRAW
    .search_attach_tb = makhos_search_attach_tablebase,
    .search_tb_counters = makhos_search_tablebase_counters,
    .search_tb_decisive_cutoffs = makhos_search_tablebase_decisive_cutoffs,
#else
    .search_attach_tb = NULL,
    .search_tb_counters = NULL,
    .search_tb_decisive_cutoffs = NULL,
#endif
    .search_run = makhos_search_run,

#if MAKHOS_NATIVE_LAZY_SMP
    .smp_create = makhos_lazy_smp_create,
    .smp_destroy = makhos_lazy_smp_destroy,
    .smp_clear = makhos_lazy_smp_clear,
    .smp_set_soft_time_ms = makhos_lazy_smp_set_soft_time_ms,
    .smp_set_max_nodes = makhos_lazy_smp_set_max_nodes,
    .smp_set_info_callback = makhos_lazy_smp_set_info_callback,
    .smp_request_stop = makhos_lazy_smp_request_stop,
#if MAKHOS_SEARCH_TB_DRAW
    .smp_attach_tb = makhos_lazy_smp_attach_tablebase,
    .smp_tb_counters = makhos_lazy_smp_tablebase_counters,
    .smp_tb_decisive_cutoffs = makhos_lazy_smp_tablebase_decisive_cutoffs,
#else
    .smp_attach_tb = NULL,
    .smp_tb_counters = NULL,
    .smp_tb_decisive_cutoffs = NULL,
#endif
    .smp_aggregate_nodes = makhos_lazy_smp_aggregate_nodes,
    .smp_run = makhos_lazy_smp_run,
#else
    .smp_create = NULL,
    .smp_destroy = NULL,
    .smp_clear = NULL,
    .smp_set_soft_time_ms = NULL,
    .smp_set_max_nodes = NULL,
    .smp_set_info_callback = NULL,
    .smp_request_stop = NULL,
    .smp_attach_tb = NULL,
    .smp_tb_counters = NULL,
    .smp_tb_decisive_cutoffs = NULL,
    .smp_aggregate_nodes = NULL,
    .smp_run = NULL,
#endif

#if MAKHOS_SEARCH_TB_CLOCKLESS
    .tbc_open = freed_wrap_tbc_open,
    .tbc_release = freed_wrap_tbc_release,
    .tbc_signature_count = freed_wrap_tbc_signature_count,
    .tbc_verify = freed_wrap_tbc_verify,
    .tbc_probe = makhos_tbc_set_probe,
    .tbc_probe_root7 = makhos_tbc_probe_root7,
#else
    .tbc_open = NULL,
    .tbc_release = NULL,
    .tbc_signature_count = NULL,
    .tbc_verify = NULL,
    .tbc_probe = NULL,
    .tbc_probe_root7 = NULL,
#endif

    .cmd_perft = command_perft,
    .cmd_position_perft = command_position_perft,
    .cmd_moves = command_moves,
    .cmd_move_states = command_move_states,
};

const FreedTierOps *FREED_TIER_ENTRY(void) {
    v3b_ensure_king_tables();
    return &FREED_TIER_OPS_INSTANCE;
}
