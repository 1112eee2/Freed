#ifndef MAKHOS_API
#if defined(_WIN32)
#define MAKHOS_API __declspec(dllexport)
#else
#define MAKHOS_API __attribute__((visibility("default")))
#endif
#endif

#if MAKHOS_TUNABLE
/* The value a search uses for ``name`` after reading the .tune file; the
 * name "unknown" gives the number of unrecognised names in that file. */
MAKHOS_API int makhos_tune_get(const char *name, int *value) {
    if (name == NULL || value == NULL) return 1;
    ensure_tunables();
    if (strcmp(name, "unknown") == 0) {
        *value = tune_unknown_names;
        return 0;
    }
    int *slot = tunable_slot(name);
    if (slot == NULL) return 1;
    *value = *slot;
    return 0;
}
#endif

#if MAKHOS_NNUE_SEARCH_CANDIDATE
/* Verify even after publication: a subsequent request must match the active pin.
 * The caller owns data and keeps it immutable for this synchronous call. */
static int verify_nnue_pin(const uint8_t *data, size_t length) {
    if (data == NULL || length == 0U) {
        set_error("NNUE search model buffer is null or empty");
        return 1;
    }
    uint8_t digest[32];
    sha256_bytes(data, length, digest);
    if (memcmp(digest, native_nnue_binary_sha256, sizeof(digest)) != 0) {
        set_error("NNUE search model SHA-256 differs from active pin");
        return 3;
    }
    return 0;
}

MAKHOS_API int makhos_search_nnue_load_model_memory(const uint8_t *data, size_t length) {
    last_error[0] = '\0';
    int rc = verify_nnue_pin(data, length);
    if (rc != 0) return rc;
    if (atomic_load_explicit(&native_nnue_model_published, memory_order_acquire) != NULL) {
        return 0;
    }
    makhos_os_mutex_lock(&native_nnue_model_lock);
    if (atomic_load_explicit(&native_nnue_model_published, memory_order_acquire) != NULL) {
        makhos_os_mutex_unlock(&native_nnue_model_lock);
        return 0;
    }
    MakhosNnueIncrementalModel *loaded =
        makhos_nnue_incremental_load_memory(data, length, native_nnue_source_model_sha256);
    if (loaded == NULL) {
        makhos_os_mutex_unlock(&native_nnue_model_lock);
        return 4;
    }
    if (!MAKHOS_NNUE_HOST_READY()) {
        makhos_nnue_incremental_free_model(loaded);
        set_error("NNUE search candidate requires compatible host ISA");
        makhos_os_mutex_unlock(&native_nnue_model_lock);
        return 5;
    }
#if MAKHOS_NNUE_FAST_AVX2
    native_nnue_init_atanh_lut();
#endif
    native_nnue_model = loaded;
    atomic_store_explicit(&native_nnue_model_published, loaded, memory_order_release);
    makhos_os_mutex_unlock(&native_nnue_model_lock);
    return 0;
}

MAKHOS_API int makhos_search_nnue_load_model(const char *path) {
    last_error[0] = '\0';
    if (path == NULL || path[0] == '\0') {
        set_error("NNUE search model path is null or empty");
        return 1;
    }
    uint8_t *data = NULL;
    size_t length = 0U;
    if (!read_file(path, &data, &length)) return 2;
    int rc = makhos_search_nnue_load_model_memory(data, length);
    free(data);
    return rc;
}

MAKHOS_API int makhos_search_nnue_ready(void) {
    return atomic_load_explicit(&native_nnue_model_published, memory_order_acquire) != NULL &&
           MAKHOS_NNUE_HOST_READY();
}

MAKHOS_API const char *makhos_search_nnue_feature_abi(void) {
#if MAKHOS_NNUE_U3
    return "thai-makhos-pair-921-v3";
#else
    return "thai-makhos-shared-137-v1";
#endif
}

MAKHOS_API const char *makhos_search_nnue_model_sha256(void) {
    return MAKHOS_NNUE_MODEL_SHA256_TEXT;
}

MAKHOS_API const char *makhos_search_nnue_source_model_sha256(void) {
    return MAKHOS_NNUE_SOURCE_MODEL_SHA256_TEXT;
}

MAKHOS_API const char *makhos_search_nnue_last_error(void) {
    return makhos_nnue_scalar_last_error();
}

MAKHOS_API int makhos_search_nnue_raw_to_cp(int32_t output_sum) {
    return native_nnue_score_from_sum(output_sum);
}

MAKHOS_API int makhos_search_nnue_telemetry(const void *handle, uint64_t *refreshes,
                                            uint64_t *updates, uint64_t *evaluations) {
    if (handle == NULL || refreshes == NULL || updates == NULL || evaluations == NULL) {
        return 1;
    }
    const NativeSearchContext *context = handle;
    *refreshes = context->nnue_refreshes;
    *updates = context->nnue_updates;
    *evaluations = context->nnue_evaluations;
    return 0;
}
#endif

MAKHOS_API int makhos_search_abi_version(void) {
#if MAKHOS_SEARCH_TELEMETRY
    return 6;
#else
    return 5;
#endif
}

/* 1: this build implements the clock-off rules selected by passing
 * MAKHOS_NO_PROGRESS_OFF as no_progress_plies. A DLL without this export does
 * not, and must never be given that value. */
MAKHOS_API int makhos_search_clock_off_version(void) {
    return 1;
}

MAKHOS_API int makhos_evaluate(uint32_t red, uint32_t black, uint32_t kings, int turn,
                               int reversible_plies, int *score) {
    uint32_t all = red | black;
    if (score == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) || reversible_plies < 0 || reversible_plies > 255) {
        return 1;
    }
    Position position;
    position.red = red;
    position.black = black;
    position.kings = kings;
    position.turn = (uint8_t)turn;
    position.reversible_plies = (uint8_t)reversible_plies;
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    if (native_nnue_model == NULL || !MAKHOS_NNUE_HOST_READY()) return 2;
    if (red == 0U || black == 0U) {
        *score = native_evaluate(position, position.turn);
        return 0;
    }
    if (position.reversible_plies >= 80) {
        *score = 0;
        return 0;
    }
    MakhosNnueAccumulator accumulator;
    memset(&accumulator, 0, sizeof(accumulator));
    accumulator.magic = INCREMENTAL_ACCUMULATOR_MAGIC;
    uint16_t red_features[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t black_features[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t red_count = 0U;
    uint32_t black_count = 0U;
    int32_t output_sum = 0;
    if (!native_nnue_features(position, RED, red_features, &red_count, false) ||
        !native_nnue_features(position, BLACK, black_features, &black_count, false) ||
        !makhos_nnue_incremental_refresh(native_nnue_model, &accumulator, red_features, red_count,
                                         black_features, black_count) ||
#if MAKHOS_NNUE_ALLOW_NON_AVX2 || (defined(MAKHOS_ISA_TIER) && (MAKHOS_ISA_TIER <= 1))
        !makhos_nnue_incremental_eval(native_nnue_model, &accumulator, position.turn, &output_sum)
#else
        !makhos_nnue_avx2_eval(native_nnue_model, &accumulator, position.turn, &output_sum)
#endif
    ) {
        return 3;
    }
    *score = native_nnue_score_from_sum(output_sum);
#else
    *score = native_evaluate(position, position.turn);
#endif
    return 0;
}

#if MAKHOS_SEARCH_KEY_TEST_API
/* Candidate-only regression hook.  It makes the search-TT key observable so
 * tests can prove that every packed king/clock state remains distinguishable.
 * Production DLLs are built with this disabled. */
MAKHOS_API int makhos_search_debug_position_key(uint32_t red, uint32_t black, uint32_t kings,
                                                int turn, int reversible_plies, uint64_t *out_key) {
    uint32_t all = red | black;
    if (out_key == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) || reversible_plies < 0 || reversible_plies > 255) {
        return 1;
    }
    Position position;
    position.red = red;
    position.black = black;
    position.kings = kings;
    position.turn = (uint8_t)turn;
    position.reversible_plies = (uint8_t)reversible_plies;
    *out_key = search_position_key(position);
    return 0;
}

#if MAKHOS_TT_CLOCKLESS_KEY
/* Same hook for the context-aware key: clock_off selects the clock-off key a
 * search with no_progress_plies == MAKHOS_NO_PROGRESS_OFF stores under. */
MAKHOS_API int makhos_search_debug_position_key_clock(uint32_t red, uint32_t black, uint32_t kings,
                                                      int turn, int reversible_plies, int clock_off,
                                                      uint64_t *out_key) {
    uint32_t all = red | black;
    if (out_key == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) || reversible_plies < 0 || reversible_plies > 255) {
        return 1;
    }
    Position position;
    position.red = red;
    position.black = black;
    position.kings = kings;
    position.turn = (uint8_t)turn;
    position.reversible_plies = (uint8_t)reversible_plies;
    *out_key = SEARCH_KEY_FOR(clock_off != 0, position);
    return 0;
}
#endif
#endif

/* Test and profiling hook for the search-only capture-existence fast path.
 * It exposes only whether mandatory capture exists; legal move generation
 * remains internal and authoritative. */
MAKHOS_API int makhos_capture_exists(uint32_t red, uint32_t black, uint32_t kings, int turn,
                                     int reversible_plies, int *exists) {
    uint32_t all = red | black;
    if (exists == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) || reversible_plies < 0 || reversible_plies > 255) {
        return 1;
    }
    Position position;
    position.red = red;
    position.black = black;
    position.kings = kings;
    position.turn = (uint8_t)turn;
    position.reversible_plies = (uint8_t)reversible_plies;
    v3b_ensure_king_tables();
    *exists = native_has_capture(position) ? 1 : 0;
    return 0;
}

/* Test-only export for the scoped qsearch capture-existence geometry.  The
 * normal-search terminality helper remains makhos_capture_exists above. */
MAKHOS_API int makhos_qsearch_fast_capture_exists(uint32_t red, uint32_t black, uint32_t kings,
                                                  int turn, int reversible_plies, int *exists) {
    uint32_t all = red | black;
    if (exists == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) || reversible_plies < 0 || reversible_plies > 255) {
        return 1;
    }
    Position position;
    position.red = red;
    position.black = black;
    position.kings = kings;
    position.turn = (uint8_t)turn;
    position.reversible_plies = (uint8_t)reversible_plies;
    *exists = qsearch_has_capture_fast_man_geometry(position) ? 1 : 0;
    return 0;
}

/* Test-only export for differential checking of the separate qsearch capture
 * generator.  The caller owns the output buffer; production search never
 * calls this entry point. */
MAKHOS_API int makhos_qsearch_capture_moves(uint32_t red, uint32_t black, uint32_t kings, int turn,
                                            int reversible_plies, Move *moves, uint32_t capacity,
                                            uint32_t *count) {
    uint32_t all = red | black;
    if (count == NULL || (moves == NULL && capacity != 0) || (red & black) != 0 ||
        (kings & ~all) != 0 || (turn != RED && turn != BLACK) || reversible_plies < 0 ||
        reversible_plies > 255) {
        return 1;
    }
    Position position;
    position.red = red;
    position.black = black;
    position.kings = kings;
    position.turn = (uint8_t)turn;
    position.reversible_plies = (uint8_t)reversible_plies;

    MoveList generated;
    v3b_ensure_king_tables();
    if (!v3b_generate_captures_buf(&position, generated.moves, &generated.count, MAX_MOVES)) {
        return 3;
    }
    *count = generated.count;
    if (capacity < generated.count) {
        return 2;
    }
    if (generated.count != 0) {
        memcpy(moves, generated.moves, (size_t)generated.count * sizeof(*moves));
    }
    return 0;
}

MAKHOS_API int makhos_search(uint32_t red, uint32_t black, uint32_t kings, int turn,
                             int reversible_plies, int max_depth, int time_ms,
                             int no_progress_plies, int repetition_limit, int hash_power,
                             const MakhosHistoryEntry *history, uint32_t history_count,
                             MakhosSearchResult *result) {
    Position root;
    if (hash_power < 12 || hash_power > 24) return 1;
    int status = validate_native_search_inputs(red, black, kings, turn, reversible_plies, max_depth,
                                               time_ms, no_progress_plies, repetition_limit,
                                               history, history_count, result, &root);
    if (status != 0) return status;

    NativeSearchContext *context = makhos_aligned_calloc64(1, sizeof(*context));
    if (context == NULL) return 2;
    if (!initialize_native_search(context, hash_power, no_progress_plies, repetition_limit, time_ms,
                                  history, history_count)) {
        makhos_aligned_free64(context);
        return 2;
    }
    status = execute_native_search(context, root, 1, max_depth, 0, result);
    destroy_native_search(context);
    makhos_aligned_free64(context);
    return status;
}

MAKHOS_API void *makhos_search_create(int hash_power) {
    if (hash_power < 12 || hash_power > 24) return NULL;
    NativeSearchContext *context = makhos_aligned_calloc64(1, sizeof(*context));
    if (context == NULL) return NULL;
    if (!allocate_native_search(context, hash_power)) {
        makhos_aligned_free64(context);
        return NULL;
    }
    return context;
}

MAKHOS_API int makhos_search_shared_tt_available(void) {
    return MAKHOS_SHARED_TT ? 1 : 0;
}

MAKHOS_API void *makhos_search_create_shared(void *owner_handle) {
#if MAKHOS_SHARED_TT
    if (owner_handle == NULL) return NULL;
    NativeSearchContext *context = makhos_aligned_calloc64(1, sizeof(*context));
    if (context == NULL) return NULL;
    if (!allocate_native_search_shared(context, owner_handle)) {
        makhos_aligned_free64(context);
        return NULL;
    }
    return context;
#else
    (void)owner_handle;
    return NULL;
#endif
}

MAKHOS_API void makhos_search_destroy(void *handle) {
    if (handle == NULL) return;
    NativeSearchContext *context = handle;
    destroy_native_search(context);
    makhos_aligned_free64(context);
}

static int clear_native_search(void *handle, bool clear_tt) {
    if (handle == NULL) return 1;
    NativeSearchContext *context = handle;
    if (clear_tt) {
        memset(context->tt, 0, context->tt_count * sizeof(*context->tt));
    }
#if MAKHOS_NNUE_SEARCH_CANDIDATE && MAKHOS_NNUE_U3 && (MAKHOS_V4_S1_MEMO_BITS > 0)
    memset(context->nnue_memo, 0, sizeof(context->nnue_memo));
#endif
    memset(context->killers, 0, sizeof(context->killers));
    memset(context->killer_count, 0, sizeof(context->killer_count));
    memset(context->history, 0, sizeof(context->history));
    context->has_cached_root_best = false;
    context->last_root_score = 0;
    context->last_root_turn = 0;
    context->has_last_root_score = false;
    context->history_lookup_ready = false;
    context->move_arena_top = 0U;
    context->filtered_history_ready = false;
    context->filtered_history_count = 0U;
    context->has_sub_root_history = false;
    context->allocation_failed = false;
    context->stopped = false;
#if MAKHOS_ITERATIVE_SESSION
    context->session_active = false;
    context->session_history_count = 0;
#endif
    context->generation = 1;
#if MAKHOS_NMP_TAINT_VERIFY
    if (clear_tt && context->shared_tt != NULL) {
        for (size_t i = 0; i < MAKHOS_ROOT_VERIFY_SLOTS; ++i) {
            atomic_store_explicit(&context->shared_tt->root_verify[i].key, UINT64_C(0),
                                  memory_order_relaxed);
            atomic_store_explicit(&context->shared_tt->root_verify[i].val, UINT64_C(0),
                                  memory_order_relaxed);
            atomic_store_explicit(&context->shared_tt->root_verify[i].claim, UINT64_C(0),
                                  memory_order_relaxed);
        }
    }
#endif
#if MAKHOS_SEARCH_TELEMETRY
    memset(&context->telemetry, 0, sizeof(context->telemetry));
#endif
#if MAKHOS_IIR_CENSUS
    memset(&context->iir_census_telemetry, 0, sizeof(context->iir_census_telemetry));
#endif
#if MAKHOS_REPETITION_CENSUS
    memset(&context->repetition_census_telemetry, 0, sizeof(context->repetition_census_telemetry));
#endif
#if MAKHOS_RFP_CENSUS
    memset(&context->rfp_census_telemetry, 0, sizeof(context->rfp_census_telemetry));
#endif
    return 0;
}

MAKHOS_API int makhos_search_clear(void *handle) {
    return clear_native_search(handle, true);
}

MAKHOS_API int makhos_search_clear_local(void *handle) {
    return clear_native_search(handle, false);
}

#if MAKHOS_SEARCH_TB_CLOCKLESS
#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "../makhos_tbc_probe.c"
#endif

#if MAKHOS_SEARCH_TB_DRAW
/* Attach a borrowed tablebase set and its probe; NULL set or probe detaches.
 * Probing applies only while a search uses the same no-progress horizon.
 * The horizon MAKHOS_NO_PROGRESS_OFF marks the clockless tables of
 * MAKHOS_SEARCH_TB_CLOCKLESS, probed only by clock-off searches. */
MAKHOS_API int makhos_search_attach_tablebase(void *handle, const MakhosTBSet *set,
                                              NativeSearchTBProbe probe, uint32_t no_progress_plies,
                                              uint32_t max_pieces) {
    if (handle == NULL) return 1;
    NativeSearchContext *context = handle;
    if (set == NULL || probe == NULL) {
        context->tb_set = NULL;
        context->tb_probe = NULL;
        context->tb_no_progress_plies = 0;
        context->tb_max_pieces = 0;
        return 0;
    }
    if (no_progress_plies == 0 || no_progress_plies > 255 || max_pieces == 0 || max_pieces > 32) {
        return 1;
    }
    context->tb_set = set;
    context->tb_probe = probe;
    context->tb_no_progress_plies = no_progress_plies;
    context->tb_max_pieces = max_pieces;
    return 0;
}

/* Cumulative per context: probes, exact-draw cutoffs, probe errors. */
MAKHOS_API int makhos_search_tablebase_counters(void *handle, uint64_t *output) {
    if (handle == NULL || output == NULL) return 1;
    const NativeSearchContext *context = handle;
    output[0] = context->tb_probes;
    output[1] = context->tb_draw_cutoffs;
    output[2] = context->tb_errors;
    return 0;
}

/* 1 when this build returns exact tablebase WIN/LOSS bands, else 0. */
MAKHOS_API int makhos_search_tablebase_wdl(void) {
    return MAKHOS_SEARCH_TB_WDL;
}

/* Cumulative exact WIN/LOSS cutoffs of one context. */
MAKHOS_API uint64_t makhos_search_tablebase_decisive_cutoffs(void *handle) {
    if (handle == NULL) return 0;
    return ((const NativeSearchContext *)handle)->tb_decisive_cutoffs;
}
#endif

#if MAKHOS_NATIVE_LAZY_SMP
MAKHOS_API int makhos_lazy_smp_available(void) {
    return 1;
}

static void free_native_lazy_smp(NativeLazySmpHandle *lazy, uint32_t allocated) {
#if MAKHOS_PERSISTENT_SMP_POOL
    if (lazy->pool_created_helpers > 0U && lazy->thread_handles != NULL) {
        makhos_os_mutex_lock(&lazy->pool_lock);
        lazy->pool_shutdown = true;
        makhos_os_cond_broadcast(&lazy->pool_wake_cv);
        makhos_os_mutex_unlock(&lazy->pool_lock);
        for (uint32_t index = 1U; index <= lazy->pool_created_helpers; ++index) {
            if (makhos_os_thread_is_valid(lazy->thread_handles[index])) {
                (void)makhos_os_thread_join(&lazy->thread_handles[index]);
            }
        }
        lazy->pool_created_helpers = 0U;
    }
    if (lazy->pool_sync_initialized) {
        makhos_os_cond_destroy(&lazy->pool_done_cv);
        makhos_os_cond_destroy(&lazy->pool_wake_cv);
        makhos_os_mutex_destroy(&lazy->pool_lock);
        lazy->pool_sync_initialized = false;
    }
#endif
    for (uint32_t index = allocated; index > 0; --index) {
        destroy_native_search(&lazy->workers[index - 1]);
    }
    makhos_aligned_free64(lazy->workers);
    free(lazy->jobs);
    free(lazy->thread_handles);
    free(lazy->worker_nodes);
    free(lazy->worker_depth);
    makhos_aligned_free64(lazy);
}

MAKHOS_API void *makhos_lazy_smp_create(int threads, uint64_t tt_entries) {
    if (threads < 1 || threads > MAKHOS_NATIVE_LAZY_SMP_MAX_THREADS ||
        tt_entries < MAKHOS_NATIVE_LAZY_SMP_MIN_TT_ENTRIES ||
        tt_entries > MAKHOS_NATIVE_LAZY_SMP_MAX_TT_ENTRIES ||
        tt_entries > SIZE_MAX / sizeof(NativeTTEntry)) {
        return NULL;
    }
    NativeLazySmpHandle *handle = makhos_aligned_calloc64(1, sizeof(*handle));
    if (handle == NULL) return NULL;
    size_t count = (size_t)threads;
    handle->workers = makhos_aligned_calloc64(count, sizeof(*handle->workers));
    handle->jobs = calloc(count, sizeof(*handle->jobs));
    handle->thread_handles = calloc(count, sizeof(*handle->thread_handles));
    handle->worker_nodes = calloc(count, sizeof(*handle->worker_nodes));
    handle->worker_depth = calloc(count, sizeof(*handle->worker_depth));
    if (handle->workers == NULL || handle->jobs == NULL || handle->thread_handles == NULL ||
        handle->worker_nodes == NULL || handle->worker_depth == NULL ||
        !allocate_native_search_entries(&handle->workers[0], (size_t)tt_entries)) {
        free_native_lazy_smp(handle, 0);
        return NULL;
    }
    uint32_t allocated = 1;
    for (uint32_t index = 1; index < (uint32_t)threads; ++index) {
        if (!allocate_native_search_shared(&handle->workers[index], &handle->workers[0])) {
            free_native_lazy_smp(handle, allocated);
            return NULL;
        }
        ++allocated;
    }
    atomic_init(&handle->control.stop, false);
    handle->threads = (uint32_t)threads;
#if MAKHOS_PERSISTENT_SMP_POOL
    makhos_os_mutex_init(&handle->pool_lock);
    makhos_os_cond_init(&handle->pool_wake_cv);
    makhos_os_cond_init(&handle->pool_done_cv);
    handle->pool_sync_initialized = true;
    handle->jobs[0].owner = handle;
    handle->jobs[0].context = &handle->workers[0];
    handle->jobs[0].worker_index = 0U;
    for (uint32_t index = 1U; index < (uint32_t)threads; ++index) {
        handle->jobs[index].owner = handle;
        handle->jobs[index].context = &handle->workers[index];
        handle->jobs[index].worker_index = index;
        if (!makhos_os_thread_create(&handle->thread_handles[index], run_persistent_lazy_smp_helper,
                                     &handle->jobs[index])) {
            free_native_lazy_smp(handle, allocated);
            return NULL;
        }
        ++handle->pool_created_helpers;
    }
#endif
    return handle;
}

static uint64_t makhos_lazy_smp_aggregate_nodes(const void *handle) {
    if (handle == NULL) return 0U;
    const NativeLazySmpHandle *lazy = handle;
    return lazy->stats.aggregate_nodes;
}

MAKHOS_API void makhos_lazy_smp_destroy(void *handle) {
    if (handle == NULL) return;
    NativeLazySmpHandle *lazy = handle;
    free_native_lazy_smp(lazy, lazy->threads);
}

typedef struct {
    unsigned char *start;
    size_t bytes;
} NativeTTClearJob;

static MAKHOS_OS_THREAD_RET run_native_tt_clear(void *argument) {
    NativeTTClearJob *job = argument;
    memset(job->start, 0, job->bytes);
    MAKHOS_OS_THREAD_RETURN_ZERO;
}

/* Zero the shared TT in up to Threads slices (at most 64), so a 16 GiB Hash
 * does not clear on one core. */
static void clear_native_lazy_smp_tt(NativeLazySmpHandle *lazy) {
    NativeSearchContext *owner = &lazy->workers[0];
    unsigned char *base = (unsigned char *)owner->tt;
    size_t bytes = owner->tt_count * sizeof(*owner->tt);
    uint32_t parts = lazy->threads < MAKHOS_NATIVE_LAZY_SMP_MAX_CLEAR_THREADS
                         ? lazy->threads
                         : MAKHOS_NATIVE_LAZY_SMP_MAX_CLEAR_THREADS;
    if (parts < 2 || bytes < MAKHOS_NATIVE_LAZY_SMP_PARALLEL_CLEAR_BYTES) {
        memset(base, 0, bytes);
        return;
    }
    NativeTTClearJob jobs[MAKHOS_NATIVE_LAZY_SMP_MAX_CLEAR_THREADS];
    MakhosOsThread handles[MAKHOS_NATIVE_LAZY_SMP_MAX_CLEAR_THREADS];
    memset(handles, 0, sizeof(handles));
    size_t slice = bytes / parts;
    for (uint32_t index = 0; index < parts; ++index) {
        jobs[index].start = base + (size_t)index * slice;
        jobs[index].bytes = index + 1 == parts ? bytes - (size_t)index * slice : slice;
        if (!makhos_os_thread_create(&handles[index], run_native_tt_clear, &jobs[index])) {
            /* A slice without a thread is cleared here. */
            (void)run_native_tt_clear(&jobs[index]);
        }
    }
    for (uint32_t index = 0; index < parts; ++index) {
        if (!makhos_os_thread_is_valid(handles[index])) continue;
        (void)makhos_os_thread_join(&handles[index]);
    }
}

MAKHOS_API int makhos_lazy_smp_clear(void *handle) {
    if (handle == NULL) return 1;
    NativeLazySmpHandle *lazy = handle;
    if (lazy->running) return 1;
    clear_native_lazy_smp_tt(lazy);
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        if (clear_native_search(&lazy->workers[index], false) != 0) return 1;
    }
    atomic_store_explicit(&lazy->control.stop, false, memory_order_release);
    memset(&lazy->stats, 0, sizeof(lazy->stats));
    memset(lazy->worker_nodes, 0, lazy->threads * sizeof(*lazy->worker_nodes));
    memset(lazy->worker_depth, 0, lazy->threads * sizeof(*lazy->worker_depth));
    return 0;
}

MAKHOS_API int makhos_lazy_smp_run(void *handle, uint32_t red, uint32_t black, uint32_t kings,
                                   int turn, int reversible_plies, int max_depth, int time_ms,
                                   int no_progress_plies, int repetition_limit,
                                   const MakhosHistoryEntry *history, uint32_t history_count,
                                   MakhosSearchResult *result) {
    if (handle == NULL) return 1;
    NativeLazySmpHandle *lazy = handle;
    if (lazy->running) return 1;
    Position root;
    int status = validate_native_search_inputs(red, black, kings, turn, reversible_plies, max_depth,
                                               time_ms, no_progress_plies, repetition_limit,
                                               history, history_count, result, &root);
    if (status != 0) return status;

    lazy->running = true;
    memset(&lazy->stats, 0, sizeof(lazy->stats));
    lazy->stats.requested_threads = lazy->threads;
    atomic_store_explicit(&lazy->control.stop, false, memory_order_release);
    lazy->control.has_deadline = time_ms > 0;
    makhos_ensure_qpc_freq();
    int64_t common_start_ticks = search_now_ticks();
    double common_start = makhos_os_monotonic_freq() > 0
                              ? (double)common_start_ticks * makhos_os_monotonic_inv_freq()
                              : search_now_seconds();
    lazy->control.deadline =
        lazy->control.has_deadline ? common_start + (double)time_ms / 1000.0 : 0.0;
    lazy->control.deadline_ticks = lazy->control.has_deadline
                                       ? search_deadline_ticks_from_now(common_start_ticks, time_ms)
                                       : 0;
    int smp_soft_ms = lazy->workers[0].pending_soft_time_ms;
    lazy->workers[0].pending_soft_time_ms = 0;

#if MAKHOS_PERSISTENT_SMP_POOL
    NativeLazySmpJob *jobs = lazy->jobs;
    memset(lazy->worker_nodes, 0, lazy->threads * sizeof(*lazy->worker_nodes));
    memset(lazy->worker_depth, 0, lazy->threads * sizeof(*lazy->worker_depth));
    {
        NativeSearchContext *w0 = &lazy->workers[0];
        prepare_native_search(w0, no_progress_plies, repetition_limit, 0, history, history_count);
        w0->start = common_start;
        w0->has_deadline = lazy->control.has_deadline;
        w0->deadline = lazy->control.deadline;
        w0->deadline_ticks = lazy->control.deadline_ticks;
        w0->lazy_smp_control = &lazy->control;
        w0->lazy_worker_index = 0U;
        if (smp_soft_ms > 0 && time_ms > 0) {
            int capped = smp_soft_ms < time_ms ? smp_soft_ms : time_ms;
            w0->soft_time_sec = (double)capped / 1000.0;
        } else {
            w0->soft_time_sec = 0.0;
        }
    }
    memset(&jobs[0].result, 0, sizeof(jobs[0].result));
    jobs[0].status = 0;
#if MAKHOS_LAZY_SMP_V3
    /* Brief clean 1T warmup (d<=14, <=20ms) on Worker-0 before waking helpers
     * on multi-thread searches with >=200ms budget: anchors TT, killers, history,
     * and root move ordering without early helper TT races (0% 1T diff). */
    int smp_helper_start_depth = 1;
    bool smp_has_warmup = false;
    for (uint32_t wi = 0U; wi < lazy->threads; ++wi) {
        lazy->workers[wi].smp_has_warmup_score = false;
        lazy->workers[wi].smp_warmup_score = 0;
    }
    MakhosSearchResult smp_warmup_res;
    memset(&smp_warmup_res, 0, sizeof(smp_warmup_res));
    if (lazy->threads > 1U && max_depth > 14 && (time_ms == 0 || time_ms >= 200)) {
        NativeSearchContext *w0 = &lazy->workers[0];
        double saved_dl = w0->deadline;
        int64_t saved_dl_ticks = w0->deadline_ticks;
        bool saved_has_dl = w0->has_deadline;
        double saved_soft = w0->soft_time_sec;
        int warm_ms = (time_ms > 0 && time_ms / 40 < 20) ? (time_ms / 40) : 20;
        if (warm_ms < 5) warm_ms = 5;
        w0->has_deadline = true;
        w0->deadline = common_start + (double)warm_ms / 1000.0;
        w0->deadline_ticks = search_deadline_ticks_from_now(common_start_ticks, warm_ms);
        w0->soft_time_sec = 0.0;
        w0->lazy_smp_control = NULL;
        w0->smp_warmup_active = true;
        int wst = execute_native_search(w0, root, 1, 14, 0U, &smp_warmup_res);
        bool ext_stopped = atomic_load_explicit(&w0->external_stop, memory_order_relaxed);
        w0->smp_warmup_active = false;
        w0->stopped = ext_stopped;
        w0->has_deadline = saved_has_dl;
        w0->deadline = saved_dl;
        w0->deadline_ticks = saved_dl_ticks;
        w0->soft_time_sec = saved_soft;
        w0->lazy_smp_control = &lazy->control;
        atomic_store_explicit(&lazy->control.stop, ext_stopped, memory_order_release);
        if (wst == 0 && ((smp_warmup_res.depth >= 6U && w0->has_cached_root_best) ||
                         (ext_stopped && smp_warmup_res.depth >= 1U))) {
            smp_has_warmup = true;
            smp_helper_start_depth = (int)smp_warmup_res.depth + 1;
            if (smp_helper_start_depth > max_depth) smp_helper_start_depth = max_depth;
            if (!ext_stopped) {
                w0->smp_warmup_score = smp_warmup_res.score;
                w0->smp_has_warmup_score = true;
                for (uint32_t hi = 1U; hi < lazy->threads; ++hi) {
                    lazy->workers[hi].cached_root_key = w0->cached_root_key;
                    lazy->workers[hi].cached_root_best = w0->cached_root_best;
                    lazy->workers[hi].has_cached_root_best = true;
                    lazy->workers[hi].smp_pre_zero_move = w0->smp_pre_zero_move;
                    lazy->workers[hi].smp_pre_zero_valid = w0->smp_pre_zero_valid;
                    lazy->workers[hi].smp_warmup_score = smp_warmup_res.score;
                    lazy->workers[hi].smp_has_warmup_score = true;
                    memcpy(lazy->workers[hi].history, w0->history, sizeof(w0->history));
                    memcpy(lazy->workers[hi].killers, w0->killers, sizeof(w0->killers));
                    memcpy(lazy->workers[hi].killer_count, w0->killer_count,
                           sizeof(w0->killer_count));
                }
            }
        }
    }
#endif
    if (lazy->pool_created_helpers > 0U) {
        makhos_os_mutex_lock(&lazy->pool_lock);
        lazy->pool_root = root;
#if MAKHOS_LAZY_SMP_V3
        lazy->pool_start_depth = smp_has_warmup ? smp_helper_start_depth : 1;
#endif
        lazy->pool_max_depth = max_depth;
        lazy->pool_no_progress_plies = no_progress_plies;
        lazy->pool_repetition_limit = repetition_limit;
        lazy->pool_history = history;
        lazy->pool_history_count = history_count;
        lazy->pool_common_start = common_start;
        lazy->pool_generation = lazy->workers[0].generation;
        lazy->pool_active_helpers = lazy->pool_created_helpers;
        ++lazy->pool_epoch;
        makhos_os_cond_broadcast(&lazy->pool_wake_cv);
        makhos_os_mutex_unlock(&lazy->pool_lock);
    }
#if MAKHOS_LAZY_SMP_V3
    jobs[0].status =
        execute_native_search(&lazy->workers[0], root, smp_has_warmup ? smp_helper_start_depth : 1,
                              max_depth, 0U, &jobs[0].result);
    if (smp_has_warmup && jobs[0].status == 0 && jobs[0].result.depth == 0U) {
        jobs[0].result = smp_warmup_res;
        jobs[0].result.nodes = lazy->workers[0].nodes;
        jobs[0].result.elapsed_ms = search_elapsed_ms(&lazy->workers[0]);
    }
#else
    jobs[0].status =
        execute_native_search(&lazy->workers[0], root, 1, max_depth, 0U, &jobs[0].result);
#endif
    atomic_store_explicit(&lazy->control.stop, true, memory_order_release);
    if (lazy->pool_created_helpers > 0U) {
        makhos_os_mutex_lock(&lazy->pool_lock);
        while (lazy->pool_active_helpers > 0U) {
            makhos_os_cond_wait(&lazy->pool_done_cv, &lazy->pool_lock);
        }
        makhos_os_mutex_unlock(&lazy->pool_lock);
    }
    uint32_t created = lazy->threads;
#else
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        NativeSearchContext *context = &lazy->workers[index];
        prepare_native_search(context, no_progress_plies, repetition_limit, 0, history,
                              history_count);
        context->start = common_start;
        context->has_deadline = lazy->control.has_deadline;
        context->deadline = lazy->control.deadline;
        context->deadline_ticks = lazy->control.deadline_ticks;
        context->lazy_smp_control = &lazy->control;
        if (index == 0 && smp_soft_ms > 0 && time_ms > 0) {
            int capped = smp_soft_ms < time_ms ? smp_soft_ms : time_ms;
            context->soft_time_sec = (double)capped / 1000.0;
        } else {
            context->soft_time_sec = 0.0;
        }
#if MAKHOS_LOCKLESS_TT
        /* One search is one TT generation for every worker. */
        context->generation = lazy->workers[0].generation;
#endif
    }

    NativeLazySmpJob *jobs = lazy->jobs;
    MakhosOsThread *threads = lazy->thread_handles;
    memset(jobs, 0, lazy->threads * sizeof(*jobs));
    memset(threads, 0, lazy->threads * sizeof(*threads));
    memset(lazy->worker_nodes, 0, lazy->threads * sizeof(*lazy->worker_nodes));
    memset(lazy->worker_depth, 0, lazy->threads * sizeof(*lazy->worker_depth));
    MakhosOsEvent start_event;
    memset(&start_event, 0, sizeof(start_event));
    if (!makhos_os_event_init(&start_event, true)) {
        status = 2;
        goto lazy_smp_cleanup;
    }

    uint32_t created = 0;
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        jobs[index].context = &lazy->workers[index];
        jobs[index].root = root;
        jobs[index].max_depth = max_depth;
        jobs[index].worker_index = index;
        jobs[index].start_event = &start_event;
        if (!makhos_os_thread_create(&threads[index], run_native_lazy_smp_worker, &jobs[index])) {
            status = 2;
            atomic_store_explicit(&lazy->control.stop, true, memory_order_release);
            break;
        }
        ++created;
    }

    if (!makhos_os_event_set(&start_event)) {
        status = 2;
        atomic_store_explicit(&lazy->control.stop, true, memory_order_release);
    }
    /* One join per worker so arbitrary thread counts (>64) work portably.
     * Jobs and the shared control stay alive until every worker exits. */
    for (uint32_t index = 0; index < created; ++index) {
        if (!makhos_os_thread_join(&threads[index])) {
            status = 2;
            atomic_store_explicit(&lazy->control.stop, true, memory_order_release);
        }
    }
    makhos_os_event_destroy(&start_event);
#endif

    if (created != lazy->threads) {
        status = 2;
    }
    for (uint32_t index = 0; index < created; ++index) {
        lazy->worker_nodes[index] = lazy->workers[index].nodes;
        lazy->worker_depth[index] = jobs[index].result.depth;
        lazy->stats.aggregate_nodes += lazy->workers[index].nodes;
        if (jobs[index].status == 0) ++lazy->stats.completed_threads;
        if (jobs[index].status == 2) status = 2;
    }
    lazy->stats.leader_nodes = lazy->workers[0].nodes;
    lazy->stats.leader_depth = jobs[0].result.depth;
    if (status == 0) {
        status = jobs[0].status;
        if (status == 0) {
#if MAKHOS_SMP_FRONTIER_VOTE
            uint32_t chosen = 0;
            bool proven_win = (jobs[0].result.score >= 300000);
            uint32_t max_d = 0;
            for (uint32_t i = 0; i < created; ++i) {
                if (jobs[i].status != 0 || jobs[i].result.depth == 0) continue;
                if (jobs[i].result.score >= 300000) {
                    if (!proven_win || jobs[i].result.score > jobs[chosen].result.score) {
                        chosen = i;
                        proven_win = true;
                    }
                }
                if (jobs[i].result.score > -300000 && jobs[i].result.depth > max_d) {
                    max_d = jobs[i].result.depth;
                }
            }
            if (!proven_win) {
                if (max_d == 0) {
                    for (uint32_t i = 1; i < created; ++i) {
                        if (jobs[i].status != 0 || jobs[i].result.depth == 0) continue;
                        if (jobs[i].result.score > jobs[chosen].result.score ||
                            (jobs[i].result.score == jobs[chosen].result.score &&
                             jobs[i].result.depth > jobs[chosen].result.depth)) {
                            chosen = i;
                        }
                    }
                } else {
#if MAKHOS_LAZY_SMP_V3
                    uint32_t frontier = max_d > 2 ? max_d - 2 : 1;
                    int min_sc = 0;
                    int max_sc = 0;
                    bool init_min = false;
                    for (uint32_t i = 0; i < created; ++i) {
                        if (jobs[i].status != 0 || jobs[i].result.depth < frontier) continue;
                        if (jobs[i].result.score <= -300000) continue;
                        int sc = jobs[i].result.score;
                        if (!init_min) {
                            min_sc = sc;
                            max_sc = sc;
                            init_min = true;
                        } else {
                            if (sc < min_sc) min_sc = sc;
                            if (sc > max_sc) max_sc = sc;
                        }
                    }
                    bool zero_plateau = (init_min && min_sc == 0 && max_sc == 0);
                    int64_t best_vote = -1;
                    uint32_t best_idx = 0;
                    for (uint32_t i = 0; i < created; ++i) {
                        if (jobs[i].status != 0 || jobs[i].result.depth < frontier) continue;
                        if (jobs[i].result.score <= -300000) continue;
                        int64_t v = 0;
                        uint32_t rep = i;
                        for (uint32_t j = 0; j < created; ++j) {
                            if (jobs[j].status != 0 || jobs[j].result.depth < frontier) continue;
                            if (jobs[j].result.score <= -300000) continue;
                            if (jobs[j].result.best_move.path_len ==
                                    jobs[i].result.best_move.path_len &&
                                memcmp(jobs[j].result.best_move.path, jobs[i].result.best_move.path,
                                       jobs[i].result.best_move.path_len) == 0) {
                                int sc_diff = jobs[j].result.score - min_sc;
                                if (sc_diff > 200) sc_diff = 200;
                                int64_t sc_term = (int64_t)sc_diff + 14;
                                if (sc_term < 1) sc_term = 1;
                                uint32_t gap = max_d - jobs[j].result.depth;
                                int64_t dw = (gap == 0) ? 4 : (gap == 1 ? 3 : 2);
                                v += sc_term * (int64_t)jobs[j].result.depth * dw;
                                if (jobs[j].result.depth > jobs[rep].result.depth ||
                                    (jobs[j].result.depth == jobs[rep].result.depth &&
                                     jobs[j].result.score > jobs[rep].result.score)) {
                                    rep = j;
                                }
                            }
                        }
                        if (v > best_vote) {
                            best_vote = v;
                            best_idx = rep;
                        }
                    }
                    chosen = best_idx;
                    /* On a 0-cp draw plateau (multiple distinct 0-cp moves on frontier),
                     * break ties using Worker-0's pre-plateau non-zero root preference
                     * captured during iterative deepening (before TB/horizon draw lock-in)
                     * and root_verify cached results. Zero extra search cost, zero 1T drift. */
                    if (zero_plateau && lazy->workers[0].workspace[0] != NULL) {
                        MoveList *tie_moves = lazy->workers[0].workspace[0];
                        uint32_t tie_chosen = chosen;
                        int64_t tie_best = -1;
#if MAKHOS_NMP_TAINT_VERIFY
                        uint64_t tie_root_key =
                            SEARCH_KEY_FOR(search_clock_off(&lazy->workers[0]), root);
#endif
                        for (uint32_t i = 0; i < created; ++i) {
                            if (jobs[i].status != 0 || jobs[i].result.depth < frontier) continue;
                            if (jobs[i].result.score <= -300000) continue;
                            int64_t tv = 0;
                            uint32_t rep = i;
                            for (uint32_t j = 0; j < created; ++j) {
                                if (jobs[j].status != 0 || jobs[j].result.depth < frontier) {
                                    continue;
                                }
                                if (jobs[j].result.score <= -300000) continue;
                                if (jobs[j].result.best_move.path_len ==
                                        jobs[i].result.best_move.path_len &&
                                    memcmp(jobs[j].result.best_move.path,
                                           jobs[i].result.best_move.path,
                                           jobs[i].result.best_move.path_len) == 0) {
                                    uint32_t gap = max_d - jobs[j].result.depth;
                                    int64_t dw = (gap == 0) ? 4 : (gap == 1 ? 3 : 2);
                                    tv += 14 * (int64_t)jobs[j].result.depth * dw;
                                    if (jobs[j].result.depth > jobs[rep].result.depth) {
                                        rep = j;
                                    }
                                }
                            }
                            for (uint32_t j = 0; j < created; ++j) {
                                if (lazy->workers[j].smp_pre_zero_valid &&
                                    jobs[i].result.best_move.path_len ==
                                        lazy->workers[j].smp_pre_zero_move.path_len &&
                                    memcmp(jobs[i].result.best_move.path,
                                           lazy->workers[j].smp_pre_zero_move.path,
                                           jobs[i].result.best_move.path_len) == 0) {
                                    tv += (j == 0U) ? 8000 : 3000;
                                }
                            }
#if MAKHOS_NMP_TAINT_VERIFY
                            NativeSharedTT *shared = lazy->workers[0].shared_tt;
                            if (shared != NULL && tie_moves->count <= 256U) {
                                for (uint32_t m = 0U; m < tie_moves->count; ++m) {
                                    if (same_packed_killer(&tie_moves->moves[m],
                                                           &jobs[i].result.best_move)) {
                                        uint64_t mtag =
                                            tie_root_key ^
                                            ((uint64_t)encode_tt16_move(&tie_moves->moves[m]) *
                                             UINT64_C(0x9E3779B97F4A7C15));
                                        size_t sl = (size_t)((mtag ^ (mtag >> 16) ^ (mtag >> 32)) &
                                                             (MAKHOS_ROOT_VERIFY_SLOTS - 1U));
                                        uint64_t rv = atomic_load_explicit(
                                            &shared->root_verify[sl].val, memory_order_acquire);
                                        uint64_t rk = atomic_load_explicit(
                                            &shared->root_verify[sl].key, memory_order_relaxed);
                                        if ((rk ^ rv) == mtag) {
                                            int csc = (int)((uint32_t)(rv >> 16)) - 1000000;
                                            if (csc <= -MAKHOS_TAINT_DRAW_BAND) {
                                                tv /= 8;
                                            } else if (csc >= 0) {
                                                tv += 4000;
                                            }
                                        }
                                        break;
                                    }
                                }
                            }
#else
                            (void)tie_moves;
#endif
                            if (tv > tie_best) {
                                tie_best = tv;
                                tie_chosen = rep;
                            }
                        }
                        chosen = tie_chosen;
                    }
#else
                    uint32_t frontier = max_d > 1 ? max_d - 1 : 1;
                    int min_sc = 0;
                    bool init_min = false;
                    for (uint32_t i = 0; i < created; ++i) {
                        if (jobs[i].status != 0 || jobs[i].result.depth < frontier) continue;
                        if (jobs[i].result.score <= -300000) continue;
                        int sc = jobs[i].result.score;
                        if (!init_min || sc < min_sc) {
                            min_sc = sc;
                            init_min = true;
                        }
                    }
                    int64_t best_vote = -1;
                    uint32_t best_idx = 0;
                    for (uint32_t i = 0; i < created; ++i) {
                        if (jobs[i].status != 0 || jobs[i].result.depth < frontier) continue;
                        if (jobs[i].result.score <= -300000) continue;
                        int64_t v = 0;
                        uint32_t rep = i;
                        for (uint32_t j = 0; j < created; ++j) {
                            if (jobs[j].status != 0 || jobs[j].result.depth < frontier) continue;
                            if (jobs[j].result.score <= -300000) continue;
                            if (jobs[j].result.best_move.path_len ==
                                    jobs[i].result.best_move.path_len &&
                                memcmp(jobs[j].result.best_move.path, jobs[i].result.best_move.path,
                                       jobs[i].result.best_move.path_len) == 0) {
                                int64_t sc_term = (int64_t)(jobs[j].result.score - min_sc) + 14;
                                if (sc_term < 1) sc_term = 1;
                                uint32_t gap = max_d - jobs[j].result.depth;
                                int64_t dw = (gap == 0) ? 4 : (gap == 1 ? 3 : 2);
                                v += sc_term * (int64_t)jobs[j].result.depth * dw;
                                if (jobs[j].result.depth > jobs[rep].result.depth ||
                                    (jobs[j].result.depth == jobs[rep].result.depth &&
                                     jobs[j].result.score > jobs[rep].result.score)) {
                                    rep = j;
                                }
                            }
                        }
                        if (v > best_vote) {
                            best_vote = v;
                            best_idx = rep;
                        }
                    }
                    chosen = best_idx;
#endif
                }
            }
            *result = jobs[chosen].result;
            lazy->stats.leader_depth = jobs[chosen].result.depth;
#else
            *result = jobs[0].result;
#endif
        }
    }

#if !MAKHOS_PERSISTENT_SMP_POOL
lazy_smp_cleanup:
#endif
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        lazy->workers[index].lazy_smp_control = NULL;
    }
    lazy->running = false;
    return status;
}
#endif

#if MAKHOS_SEARCH_TELEMETRY
MAKHOS_API int makhos_search_telemetry(void *handle, MakhosSearchTelemetry *telemetry) {
    if (handle == NULL || telemetry == NULL) return 1;
    const NativeSearchContext *context = handle;
    *telemetry = context->telemetry;
    return 0;
}
#endif

#if MAKHOS_IIR_CENSUS
MAKHOS_API int makhos_search_iir_census(void *handle, MakhosIirCensusTelemetry *telemetry) {
    if (handle == NULL || telemetry == NULL) return 1;
    const NativeSearchContext *context = handle;
    *telemetry = context->iir_census_telemetry;
    return 0;
}
#endif

#if MAKHOS_REPETITION_CENSUS
MAKHOS_API int makhos_search_repetition_census(void *handle,
                                               MakhosRepetitionCensusTelemetry *telemetry) {
    if (handle == NULL || telemetry == NULL) return 1;
    const NativeSearchContext *context = handle;
    *telemetry = context->repetition_census_telemetry;
    return 0;
}
#endif

#if MAKHOS_RFP_CENSUS
MAKHOS_API int makhos_search_rfp_census(void *handle, MakhosRfpCensusTelemetry *telemetry) {
    if (handle == NULL || telemetry == NULL) return 1;
    const NativeSearchContext *context = handle;
    *telemetry = context->rfp_census_telemetry;
    return 0;
}
#endif

MAKHOS_API uint64_t makhos_search_memory_bytes(void *handle) {
    if (handle == NULL) return 0;
    const NativeSearchContext *context = handle;
    uint64_t bytes =
        (uint64_t)sizeof(*context) +
        (uint64_t)context->history_lookup_capacity * (uint64_t)sizeof(*context->history_lookup) +
        (uint64_t)context->workspace_count * (uint64_t)sizeof(MoveList);
#if MAKHOS_ITERATIVE_SESSION
    bytes +=
        (uint64_t)context->session_history_capacity * (uint64_t)sizeof(*context->session_history);
#endif
#if MAKHOS_SHARED_TT
    if (context->owns_shared_tt) {
        bytes += (uint64_t)sizeof(*context->shared_tt) +
                 (uint64_t)context->tt_count * (uint64_t)sizeof(*context->tt);
    }
#else
    bytes += (uint64_t)context->tt_count * (uint64_t)sizeof(*context->tt);
#endif
    return bytes;
}

MAKHOS_API uint64_t makhos_search_workspace_lists(void *handle) {
    if (handle == NULL) return 0;
    const NativeSearchContext *context = handle;
    return (uint64_t)context->workspace_count;
}

#if MAKHOS_NATIVE_LAZY_SMP
MAKHOS_API uint64_t makhos_lazy_smp_memory_bytes(void *handle) {
    if (handle == NULL) return 0;
    const NativeLazySmpHandle *lazy = handle;
    uint64_t bytes = (uint64_t)sizeof(*lazy) +
                     (uint64_t)lazy->threads *
                         (uint64_t)(sizeof(*lazy->jobs) + sizeof(*lazy->thread_handles) +
                                    sizeof(*lazy->worker_nodes) + sizeof(*lazy->worker_depth));
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        bytes += makhos_search_memory_bytes((void *)&lazy->workers[index]);
    }
    return bytes;
}

MAKHOS_API int makhos_lazy_smp_stats(void *handle, MakhosLazySmpStats *output) {
    if (handle == NULL || output == NULL) return 1;
    const NativeLazySmpHandle *lazy = handle;
    *output = lazy->stats;
    return 0;
}

/* Copies the first min(capacity, Threads) workers' nodes and completed
 * depths of the last search; returns 1 on a missing handle or buffer. */
MAKHOS_API int makhos_lazy_smp_worker_stats(void *handle, uint64_t *nodes, uint32_t *depths,
                                            uint32_t capacity) {
    if (handle == NULL || nodes == NULL || depths == NULL) return 1;
    const NativeLazySmpHandle *lazy = handle;
    uint32_t count = capacity < lazy->threads ? capacity : lazy->threads;
    memcpy(nodes, lazy->worker_nodes, count * sizeof(*nodes));
    memcpy(depths, lazy->worker_depth, count * sizeof(*depths));
    return 0;
}

#if MAKHOS_SEARCH_TB_DRAW
/* The Lazy-SMP handle is not a NativeSearchContext, so the single-context
 * exports above must not be called on it.  Attach (or, with NULL set or probe,
 * detach) one borrowed tablebase on every worker context.  Refused while a
 * search runs; arguments are validated by the first worker, so a failure
 * leaves no worker changed. */
MAKHOS_API int makhos_lazy_smp_attach_tablebase(void *handle, const MakhosTBSet *set,
                                                NativeSearchTBProbe probe,
                                                uint32_t no_progress_plies, uint32_t max_pieces) {
    if (handle == NULL) return 1;
    NativeLazySmpHandle *lazy = handle;
    if (lazy->running) return 1;
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        int status = makhos_search_attach_tablebase(&lazy->workers[index], set, probe,
                                                    no_progress_plies, max_pieces);
        if (status != 0) return status;
    }
    return 0;
}

/* Cumulative sums over every worker: probes, exact-draw cutoffs, errors. */
MAKHOS_API int makhos_lazy_smp_tablebase_counters(void *handle, uint64_t *output) {
    if (handle == NULL || output == NULL) return 1;
    const NativeLazySmpHandle *lazy = handle;
    output[0] = output[1] = output[2] = 0;
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        const NativeSearchContext *context = &lazy->workers[index];
        output[0] += context->tb_probes;
        output[1] += context->tb_draw_cutoffs;
        output[2] += context->tb_errors;
    }
    return 0;
}

/* Cumulative exact WIN/LOSS cutoffs summed over every worker. */
MAKHOS_API uint64_t makhos_lazy_smp_tablebase_decisive_cutoffs(void *handle) {
    if (handle == NULL) return 0;
    const NativeLazySmpHandle *lazy = handle;
    uint64_t total = 0;
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        total += lazy->workers[index].tb_decisive_cutoffs;
    }
    return total;
}
#endif

#endif

MAKHOS_API uint64_t makhos_search_tt_entry_bytes(void) {
    return (uint64_t)sizeof(NativeTTEntry);
}

MAKHOS_API int makhos_search_tt_large_pages(void *handle) {
    if (handle == NULL) return 0;
    const NativeSearchContext *context = handle;
#if MAKHOS_SHARED_TT
    return (context->shared_tt != NULL && context->shared_tt->large_pages) ? 1 : 0;
#else
    return context->tt_is_large_pages ? 1 : 0;
#endif
}

#if MAKHOS_NATIVE_LAZY_SMP
MAKHOS_API int makhos_lazy_smp_tt_large_pages(void *handle) {
    if (handle == NULL) return 0;
    const NativeLazySmpHandle *lazy = handle;
    if (lazy->threads == 0 || lazy->workers == NULL) return 0;
    return makhos_search_tt_large_pages(&lazy->workers[0]);
}
#endif

MAKHOS_API int makhos_search_compact_move_selftest(void) {
    Move original;
    memset(&original, 0, sizeof(original));
    original.path_len = MAKHOS_MAX_PATH;
    original.capture_count = MAKHOS_MAX_PATH - 1;
    original.promotes = 1;
    for (uint8_t index = 0; index < original.path_len; ++index) {
        original.path[index] = (uint8_t)((index * 7 + 3) & 31);
    }
    for (uint8_t index = 0; index < original.capture_count; ++index) {
        original.captured[index] = (uint8_t)((index * 11 + 5) & 31);
    }
    NativeCompactMove compact;
    compact_tt_move(&compact, &original);
    if (!same_compact_tt_move(&original, &compact)) return 1;
    Move expanded;
    expand_compact_tt_move(&expanded, &compact);
    if (!same_move(&original, &expanded)) return 7;

    Move changed = original;
    changed.path[MAKHOS_MAX_PATH - 1] ^= 1;
    if (same_compact_tt_move(&changed, &compact)) return 2;
    changed = original;
    changed.captured[MAKHOS_MAX_PATH - 2] ^= 1;
    if (same_compact_tt_move(&changed, &compact)) return 3;
    changed = original;
    changed.path_len -= 1;
    if (same_compact_tt_move(&changed, &compact)) return 4;
    changed = original;
    changed.capture_count -= 1;
    if (same_compact_tt_move(&changed, &compact)) return 5;
    changed = original;
    changed.promotes = 0;
    if (same_compact_tt_move(&changed, &compact)) return 6;
    return 0;
}

MAKHOS_API int makhos_search_run(void *handle, uint32_t red, uint32_t black, uint32_t kings,
                                 int turn, int reversible_plies, int max_depth, int time_ms,
                                 int no_progress_plies, int repetition_limit,
                                 const MakhosHistoryEntry *history, uint32_t history_count,
                                 MakhosSearchResult *result) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(red, black, kings, turn, reversible_plies, max_depth,
                                               time_ms, no_progress_plies, repetition_limit,
                                               history, history_count, result, &root);
    if (status != 0) return status;
    NativeSearchContext *context = handle;
#if MAKHOS_ITERATIVE_SESSION
    end_native_search_session(context);
#endif
    prepare_native_search(context, no_progress_plies, repetition_limit, time_ms, history,
                          history_count);
    status = execute_native_search(context, root, 1, max_depth, 0, result);
    return status;
}

MAKHOS_API int makhos_search_set_soft_time_ms(void *handle, int soft_time_ms) {
    if (handle == NULL || soft_time_ms < 0 || soft_time_ms > MAKHOS_MAX_SEARCH_TIME_MS) return 1;
    NativeSearchContext *context = handle;
    context->pending_soft_time_ms = soft_time_ms;
    return 0;
}

MAKHOS_API int makhos_search_set_max_nodes(void *handle, uint64_t max_nodes) {
    if (handle == NULL) return 1;
    NativeSearchContext *context = handle;
    context->pending_max_nodes = max_nodes;
    return 0;
}

MAKHOS_API int makhos_smart_time_v2_available(void) {
    return 1;
}

MAKHOS_API int makhos_smart_time_v3_available(void) {
    return 1;
}

MAKHOS_API int makhos_search_request_stop(void *handle) {
    if (handle == NULL) return 1;
    NativeSearchContext *context = handle;
    atomic_store_explicit(&context->external_stop, true, memory_order_release);
    return 0;
}

MAKHOS_API int makhos_search_set_info_callback(void *handle, MakhosSearchInfoCallback callback,
                                               void *user_data) {
    if (handle == NULL) return 1;
    NativeSearchContext *context = handle;
    context->info_callback = callback;
    context->info_user_data = user_data;
    return 0;
}

#if MAKHOS_NATIVE_LAZY_SMP
MAKHOS_API int makhos_lazy_smp_set_soft_time_ms(void *handle, int soft_time_ms) {
    if (handle == NULL || soft_time_ms < 0 || soft_time_ms > MAKHOS_MAX_SEARCH_TIME_MS) return 1;
    NativeLazySmpHandle *lazy = handle;
    if (lazy->running) return 1;
    lazy->workers[0].pending_soft_time_ms = soft_time_ms;
    return 0;
}

MAKHOS_API int makhos_lazy_smp_set_max_nodes(void *handle, uint64_t max_nodes) {
    if (handle == NULL) return 1;
    NativeLazySmpHandle *lazy = handle;
    if (lazy->running) return 1;
    lazy->workers[0].pending_max_nodes = max_nodes;
    return 0;
}

MAKHOS_API int makhos_lazy_smp_request_stop(void *handle) {
    if (handle == NULL) return 1;
    NativeLazySmpHandle *lazy = handle;
    atomic_store_explicit(&lazy->control.stop, true, memory_order_release);
    if (lazy->workers != NULL && lazy->threads > 0) {
        atomic_store_explicit(&lazy->workers[0].external_stop, true, memory_order_release);
    }
    return 0;
}

MAKHOS_API int makhos_lazy_smp_set_info_callback(void *handle, MakhosSearchInfoCallback callback,
                                                 void *user_data) {
    if (handle == NULL) return 1;
    NativeLazySmpHandle *lazy = handle;
    if (lazy->running) return 1;
    if (lazy->workers == NULL || lazy->threads == 0) return 1;
    lazy->workers[0].info_callback = callback;
    lazy->workers[0].info_user_data = user_data;
    return 0;
}
#endif

#if MAKHOS_ITERATIVE_SESSION
MAKHOS_API int makhos_search_session_available(void) {
    return 1;
}

MAKHOS_API int makhos_search_session_begin(void *handle, uint32_t red, uint32_t black,
                                           uint32_t kings, int turn, int reversible_plies,
                                           int max_depth, int time_ms, int no_progress_plies,
                                           int repetition_limit, const MakhosHistoryEntry *history,
                                           uint32_t history_count, MakhosSearchResult *result) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(red, black, kings, turn, reversible_plies, max_depth,
                                               time_ms, no_progress_plies, repetition_limit,
                                               history, history_count, result, &root);
    if (status != 0) return status;
    return begin_native_search_session(handle, root, max_depth, time_ms, no_progress_plies,
                                       repetition_limit, history, history_count, result);
}

MAKHOS_API int makhos_search_session_attach(void *handle, uint32_t red, uint32_t black,
                                            uint32_t kings, int turn, int reversible_plies,
                                            int completed_depth, int max_depth, int time_ms,
                                            int no_progress_plies, int repetition_limit,
                                            const MakhosHistoryEntry *history,
                                            uint32_t history_count, MakhosSearchResult *result) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(red, black, kings, turn, reversible_plies, max_depth,
                                               time_ms, no_progress_plies, repetition_limit,
                                               history, history_count, result, &root);
    if (status != 0) return status;
    return attach_native_search_session(handle, root, completed_depth, max_depth, time_ms,
                                        no_progress_plies, repetition_limit, history, history_count,
                                        result);
}

MAKHOS_API int makhos_search_session_advance(void *handle, int max_depth,
                                             MakhosSearchResult *result) {
    if (handle == NULL) return 1;
    return advance_native_search_session(handle, max_depth, result);
}

MAKHOS_API int makhos_search_session_end(void *handle) {
    if (handle == NULL) return 1;
    end_native_search_session(handle);
    return 0;
}
#endif

MAKHOS_API int makhos_search_fixed(void *handle, uint32_t red, uint32_t black, uint32_t kings,
                                   int turn, int reversible_plies, int depth, int time_ms,
                                   int no_progress_plies, int repetition_limit,
                                   const MakhosHistoryEntry *history, uint32_t history_count,
                                   MakhosSearchResult *result) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(red, black, kings, turn, reversible_plies, depth,
                                               time_ms, no_progress_plies, repetition_limit,
                                               history, history_count, result, &root);
    if (status != 0) return status;
    NativeSearchContext *context = handle;
    prepare_native_search(context, no_progress_plies, repetition_limit, time_ms, history,
                          history_count);
    status = execute_native_search(context, root, depth, depth, 0, result);
    if (status != 0) return status;
    return result->depth == (uint32_t)depth ? 0 : 5;
}

MAKHOS_API int makhos_search_window(void *handle, uint32_t red, uint32_t black, uint32_t kings,
                                    int turn, int reversible_plies, int depth, int alpha, int beta,
                                    int time_ms, int no_progress_plies, int repetition_limit,
                                    const MakhosHistoryEntry *history, uint32_t history_count,
                                    MakhosSearchResult *result) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(red, black, kings, turn, reversible_plies, depth,
                                               time_ms, no_progress_plies, repetition_limit,
                                               history, history_count, result, &root);
    if (status != 0) return status;
    if (alpha < -MAKHOS_SEARCH_INFINITY || beta > MAKHOS_SEARCH_INFINITY || alpha >= beta) {
        return 1;
    }
    NativeSearchContext *context = handle;
    prepare_native_search(context, no_progress_plies, repetition_limit, time_ms, history,
                          history_count);
    return execute_native_window_search(context, root, depth, alpha, beta, result);
}

MAKHOS_API int makhos_fnv1a_file_ranges(const char *path, const uint64_t *offsets,
                                        const uint64_t *lengths, uint32_t range_count,
                                        uint64_t *output) {
    if (path == NULL || offsets == NULL || lengths == NULL || range_count == 0 || output == NULL) {
        return 1;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) return 2;
    const size_t buffer_size = (size_t)1 << 20;
    uint8_t *buffer = malloc(buffer_size);
    if (buffer == NULL) {
        fclose(file);
        return 3;
    }
    uint64_t checksum = UINT64_C(1469598103934665603);
    bool ok = true;
    for (uint32_t range = 0; ok && range < range_count; ++range) {
#if defined(_WIN32)
        if (_fseeki64(file, (__int64)offsets[range], SEEK_SET) != 0) {
            ok = false;
            break;
        }
#else
        if (fseeko(file, (off_t)offsets[range], SEEK_SET) != 0) {
            ok = false;
            break;
        }
#endif
        uint64_t remaining = lengths[range];
        while (remaining > 0) {
            size_t wanted = remaining < buffer_size ? (size_t)remaining : buffer_size;
            if (fread(buffer, 1, wanted, file) != wanted) {
                ok = false;
                break;
            }
            for (size_t index = 0; index < wanted; ++index) {
                checksum ^= buffer[index];
                checksum *= UINT64_C(1099511628211);
            }
            remaining -= wanted;
        }
    }
    free(buffer);
    if (fclose(file) != 0) ok = false;
    if (!ok) return 4;
    *output = checksum;
    return 0;
}

static MakhosOsMutex global_tb3_lock = MAKHOS_OS_MUTEX_INIT;
static ExactContext global_three_piece_tablebase;
static ExactCounts global_three_piece_counts;

static void makhos_tb3_shutdown_locked(void) {
    if (global_three_piece_tablebase.entries != NULL) {
        exact_context_destroy(&global_three_piece_tablebase);
    }
    memset(&global_three_piece_counts, 0, sizeof(global_three_piece_counts));
}

MAKHOS_API void makhos_tb3_shutdown(void) {
    makhos_os_mutex_lock(&global_tb3_lock);
    makhos_tb3_shutdown_locked();
    makhos_os_mutex_unlock(&global_tb3_lock);
}

MAKHOS_API int makhos_tb3_init(int no_progress_plies, int hash_power) {
    size_t requested_capacity;
    if (no_progress_plies < 1 || no_progress_plies > 200 || hash_power < 16 || hash_power > 28) {
        return 1;
    }
    requested_capacity = (size_t)1 << hash_power;
    makhos_os_mutex_lock(&global_tb3_lock);
    if (global_three_piece_tablebase.entries != NULL &&
        global_three_piece_tablebase.no_progress_plies == no_progress_plies &&
        global_three_piece_tablebase.capacity == requested_capacity) {
        makhos_os_mutex_unlock(&global_tb3_lock);
        return 0;
    }
    makhos_tb3_shutdown_locked();
    if (!exact_context_init(&global_three_piece_tablebase, no_progress_plies, hash_power, 3)) {
        makhos_os_mutex_unlock(&global_tb3_lock);
        return 2;
    }
    if (!solve_three_piece_roots(&global_three_piece_tablebase, &global_three_piece_counts)) {
        makhos_tb3_shutdown_locked();
        makhos_os_mutex_unlock(&global_tb3_lock);
        return 3;
    }
#if defined(_WIN32) && defined(MAKHOS_NO_MAIN)
    /*
     * The complete three-piece hash is about 640 MiB at the required power
     * of 25.  Long-running tablebase/DFPN commands can ask Windows to evict
     * those freshly built private pages from the working set before their
     * own large hashes are allocated.  The pages remain valid and are paged
     * back on demand by makhos_tb3_probe.
     */
    const char *trim_working_set = getenv("MAKHOS_TB3_TRIM_WORKING_SET");
    if (trim_working_set != NULL && trim_working_set[0] != '\0' &&
        strcmp(trim_working_set, "0") != 0) {
        (void)SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    }
#endif
    makhos_os_mutex_unlock(&global_tb3_lock);
    return 0;
}

MAKHOS_API int makhos_tb3_probe(uint32_t red, uint32_t black, uint32_t kings, int turn,
                                int reversible_plies, int *outcome, int *distance) {
    makhos_os_mutex_lock(&global_tb3_lock);
    if (global_three_piece_tablebase.entries == NULL) {
        makhos_os_mutex_unlock(&global_tb3_lock);
        return 4;
    }
    uint32_t all = red | black;
    if ((red & black) != 0 || (kings & ~all) != 0 || (turn != RED && turn != BLACK) ||
        reversible_plies < 0 || reversible_plies > global_three_piece_tablebase.no_progress_plies ||
        count_bits(all) < 1 || count_bits(all) > 3 || outcome == NULL || distance == NULL) {
        makhos_os_mutex_unlock(&global_tb3_lock);
        return 1;
    }
    Position position;
    memset(&position, 0, sizeof(position));
    position.red = red;
    position.black = black;
    position.kings = kings;
    position.turn = (uint8_t)turn;
    position.reversible_plies = (uint8_t)reversible_plies;
    ExactValue value;
    if (!exact_solve(&global_three_piece_tablebase, position, 0, &value)) {
        makhos_os_mutex_unlock(&global_tb3_lock);
        return 3;
    }
    *outcome = value.outcome;
    *distance = value.outcome == OUTCOME_DRAW ? -1 : value.distance;
    makhos_os_mutex_unlock(&global_tb3_lock);
    return 0;
}

MAKHOS_API uint64_t makhos_tb3_state_count(void) {
    makhos_os_mutex_lock(&global_tb3_lock);
    uint64_t count = global_three_piece_tablebase.count;
    makhos_os_mutex_unlock(&global_tb3_lock);
    return count;
}

MAKHOS_API uint64_t makhos_tb3_root_count(void) {
    makhos_os_mutex_lock(&global_tb3_lock);
    uint64_t roots = global_three_piece_counts.roots;
    makhos_os_mutex_unlock(&global_tb3_lock);
    return roots;
}

#ifndef MAKHOS_NO_MAIN
#define MAKHOS_BENCH_DEFAULT_DEPTH 16
#define MAKHOS_BENCH_HASH_POWER 18

typedef struct {
    const char *label;
    const char *position;
} MakhosBenchCase;

/*
 * Locked multi-phase benchmark suite (version 1) for regression gates and PGO
 * training. Every position is reachable or rule-legal under RULESET.json and
 * covers startpos, opening, middlegame, tactical king play, promotion races,
 * pre-TB (7 pieces), and flying-king endgame (6 pieces).
 */
static const MakhosBenchCase MAKHOS_BENCH_CASES[] = {
    {"startpos", "B:BM25,26,27,28,29,30,31,32:RM1,2,3,4,5,6,7,8"},
    {"opening", "B:BM23,24,25,28,29,30,31,32:RM1,2,3,4,6,8,9,10"},
    {"middlegame_a", "R:BM13,14,26,27,28,29,32:RM1,4,6,7,8,15,19"},
    {"middlegame_b", "B:BM21,22,24,25,30,31,32:RM1,2,4,6,10,14,16"},
    {"tactical_king", "R:BM12,17,20,22,25,26,30:RM1,3,4,7,9:RK24"},
    {"promotion_race", "B:BM18,21,26,30,32:RM1,2,9,10,13"},
    {"pre_tb_7", "B:BM22,27:BK16:RM10,13,14:RK8"},
    {"king_endgame_6", "R:BK2,19:BM27:RK8,29:RM13"},
};

static int command_bench(int depth) {
    const size_t case_count = sizeof(MAKHOS_BENCH_CASES) / sizeof(MAKHOS_BENCH_CASES[0]);
    uint64_t total_nodes = 0U;
    makhos_ensure_qpc_freq();
    double suite_start = search_now_seconds();

    for (size_t index = 0U; index < case_count; ++index) {
        const MakhosBenchCase *entry = &MAKHOS_BENCH_CASES[index];
        Position position;
        if (!parse_position(entry->position, &position)) {
            fprintf(stderr, "bench: invalid position %s: %s\n", entry->label, entry->position);
            return 1;
        }
        MakhosSearchResult result;
        double pos_start = search_now_seconds();
        int status = makhos_search(position.red, position.black, position.kings, (int)position.turn,
                                   (int)position.reversible_plies, depth, 0, 80, 3,
                                   MAKHOS_BENCH_HASH_POWER, NULL, 0U, &result);
        double pos_sec = search_now_seconds() - pos_start;
        if (status != 0) {
            fprintf(stderr, "bench: search failed on %s with status %d\n", entry->label, status);
            return status;
        }
        if (pos_sec < 0.0) pos_sec = 0.0;
        uint64_t pos_ms = (uint64_t)(pos_sec * 1000.0 + 0.5);
        uint64_t pos_nps = pos_sec > 0.0 ? (uint64_t)((double)result.nodes / pos_sec) : 0U;
        total_nodes += result.nodes;
        printf("Position %zu/%zu (%s): depth %u score %d nodes %" PRIu64 " time %" PRIu64
               "ms nps %" PRIu64 "\n",
               index + 1U, case_count, entry->label, result.depth, result.score, result.nodes,
               pos_ms, pos_nps);
    }

    double total_sec = search_now_seconds() - suite_start;
    if (total_sec < 0.0) total_sec = 0.0;
    uint64_t total_ms = (uint64_t)(total_sec * 1000.0 + 0.5);
    uint64_t total_nps = total_sec > 0.0 ? (uint64_t)((double)total_nodes / total_sec) : 0U;
    printf("===========================\n");
    printf("Total time (ms) : %" PRIu64 "\n", total_ms);
    printf("Nodes searched  : %" PRIu64 "\n", total_nodes);
    printf("Nodes/second    : %" PRIu64 "\n", total_nps);
    return 0;
}

int main(int argc, char **argv) {
    if ((argc == 2 || argc == 3) && strcmp(argv[1], "bench") == 0) {
        int depth = MAKHOS_BENCH_DEFAULT_DEPTH;
        if (argc == 3 && !parse_bounded_int(argv[2], 1, 24, &depth)) {
            fprintf(stderr, "bench requires DEPTH in 1..24\n");
            return 1;
        }
        return command_bench(depth);
    }
    if (argc == 3 && strcmp(argv[1], "moves") == 0) {
        return command_moves(argv[2]);
    }
    if (argc == 4 && strcmp(argv[1], "moves-state") == 0) {
        int reversible_plies;
        if (!parse_bounded_int(argv[3], 0, 200, &reversible_plies)) {
            fprintf(stderr, "moves-state requires CLOCK in 0..200\n");
            return 1;
        }
        return command_move_states(argv[2], reversible_plies);
    }
    int depth;
    if (argc == 3 && strcmp(argv[1], "perft") == 0) {
        if (!parse_depth(argv[2], &depth)) {
            fprintf(stderr, "DEPTH must be an integer in 1..15\n");
            return 1;
        }
        return command_perft(depth);
    }
    if (argc == 4 && strcmp(argv[1], "perft-position") == 0) {
        if (!parse_depth(argv[3], &depth)) {
            fprintf(stderr, "DEPTH must be an integer in 1..15\n");
            return 1;
        }
        return command_position_perft(argv[2], depth);
    }
    if (argc == 4 && strcmp(argv[1], "verify-1v1") == 0) {
        int no_progress_plies;
        int hash_power;
        if (!parse_bounded_int(argv[2], 1, 200, &no_progress_plies) ||
            !parse_bounded_int(argv[3], 16, 28, &hash_power)) {
            fprintf(stderr, "verify-1v1 requires NO_PROGRESS 1..200 and HASH_POWER 16..28\n");
            return 1;
        }
        return command_verify_one_vs_one(no_progress_plies, hash_power);
    }
    if (argc == 4 && strcmp(argv[1], "verify-3piece") == 0) {
        int no_progress_plies;
        int hash_power;
        if (!parse_bounded_int(argv[2], 1, 200, &no_progress_plies) ||
            !parse_bounded_int(argv[3], 16, 28, &hash_power)) {
            fprintf(stderr, "verify-3piece requires NO_PROGRESS 1..200 and HASH_POWER 16..28\n");
            return 1;
        }
        return command_verify_three_piece(no_progress_plies, hash_power);
    }
    if (argc == 5 && strcmp(argv[1], "solve") == 0) {
        int no_progress_plies;
        int hash_power;
        if (!parse_bounded_int(argv[3], 1, 200, &no_progress_plies) ||
            !parse_bounded_int(argv[4], 16, 28, &hash_power)) {
            fprintf(stderr, "solve requires NO_PROGRESS 1..200 and HASH_POWER 16..28\n");
            return 1;
        }
        return command_exact_position(argv[2], no_progress_plies, hash_power);
    }
    fprintf(stderr, "usage:\n"
                    "  makhos_native bench [DEPTH]\n"
                    "  makhos_native perft DEPTH\n"
                    "  makhos_native moves POSITION\n"
                    "  makhos_native moves-state POSITION CLOCK\n"
                    "  makhos_native perft-position POSITION DEPTH\n"
                    "  makhos_native verify-1v1 NO_PROGRESS HASH_POWER\n"
                    "  makhos_native verify-3piece NO_PROGRESS HASH_POWER\n"
                    "  makhos_native solve POSITION NO_PROGRESS HASH_POWER\n");
    return 1;
}
#endif
