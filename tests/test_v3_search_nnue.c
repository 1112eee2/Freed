/*
 * Pure-C17 V3.1.0 NNUE Search + PARITY_GUARD + Sanitizer + Fail-Closed Harness.
 *
 * Compiles with the exact freed_config.h champion configuration (MKNNUE9 B=8 FT=384,
 * SpeedPackV4-NNUE, C3, C6d, NULL_VERIFY_V2, LAZY_SMP_V3) plus optional
 * -DMAKHOS_NNUE_PARITY_GUARD=1. Exercises:
 *   1. Fail-closed rejection of missing, truncated, and 1-byte-flipped models.
 *   2. Valid pinned MKNNUE9 model load.
 *   3. 1T persistent search across FREED_BENCH_CASES on a dedicated worker thread
 *      (verifies 4 MiB pthread stack sizing on macOS + ASan/UBSan + PARITY_GUARD).
 *   4. 4T PersistentSmpPool Lazy SMP V3 search, stop, clear, and clean teardown.
 */
#define _CRT_SECURE_NO_WARNINGS
#define MAKHOS_NO_MAIN 1
#define MAKHOS_API static
#define MAKHOS_NNUE_SEARCH_CANDIDATE 1
#define MAKHOS_NNUE_RUNTIME_INCLUDED 1

#include "freed_bench_suite.h"
#include "freed_config.h"
#include "makhos_nnue_avx2_update.c"
#include "makhos_native.c"

#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int depth;
    int hash_power;
    uint64_t total_nodes;
    int ok;
} WorkerArgs;

static MAKHOS_OS_THREAD_RET worker_bench_entry(void *opaque) {
    WorkerArgs *wa = (WorkerArgs *)opaque;
    void *h = makhos_search_create(wa->hash_power);
    if (h == NULL) {
        wa->ok = 0;
        MAKHOS_OS_THREAD_RETURN_ZERO;
    }
    const size_t n = sizeof(FREED_BENCH_CASES) / sizeof(FREED_BENCH_CASES[0]);
    uint64_t total = 0U;
    for (size_t i = 0U; i < n; ++i) {
        Position pos;
        if (!parse_position(FREED_BENCH_CASES[i].position, &pos)) {
            makhos_search_destroy(h);
            wa->ok = 0;
            MAKHOS_OS_THREAD_RETURN_ZERO;
        }
        makhos_search_clear(h);
        MakhosSearchResult res;
        int rc = makhos_search_run(h, pos.red, pos.black, pos.kings, (int)pos.turn,
                                   (int)pos.reversible_plies, wa->depth, 0, 80, 3, NULL, 0U, &res);
        if (rc != 0 || res.nodes == 0U || res.best_move.path_len < 2U) {
            fprintf(stderr, "FAIL 1T search pos %zu rc=%d nodes=%" PRIu64 "\n", i, rc, res.nodes);
            makhos_search_destroy(h);
            wa->ok = 0;
            MAKHOS_OS_THREAD_RETURN_ZERO;
        }
        total += res.nodes;
    }
    makhos_search_destroy(h);
    wa->total_nodes = total;
    wa->ok = 1;
    MAKHOS_OS_THREAD_RETURN_ZERO;
}

static bool write_modified_copy(const char *src_path, const char *dst_path, bool truncate_half,
                                bool flip_byte) {
    FILE *in = fopen(src_path, "rb");
    if (in == NULL) return false;
    fseek(in, 0L, SEEK_END);
    long sz = ftell(in);
    fseek(in, 0L, SEEK_SET);
    if (sz <= 64L) {
        fclose(in);
        return false;
    }
    size_t n = truncate_half ? (size_t)(sz / 2L) : (size_t)sz;
    uint8_t *buf = (uint8_t *)malloc(n);
    if (buf == NULL) {
        fclose(in);
        return false;
    }
    size_t got = fread(buf, 1U, n, in);
    fclose(in);
    if (got != n) {
        free(buf);
        return false;
    }
    if (flip_byte) {
        buf[n / 2U] ^= 0x01U;
    }
    FILE *out = fopen(dst_path, "wb");
    if (out == NULL) {
        free(buf);
        return false;
    }
    bool ok = (fwrite(buf, 1U, n, out) == n);
    fclose(out);
    free(buf);
    return ok;
}

typedef struct {
    void *smp;
    int delay_ms;
} StopArgs;

static MAKHOS_OS_THREAD_RET delayed_stop_entry(void *opaque) {
    StopArgs *sa = (StopArgs *)opaque;
    int64_t start = makhos_os_monotonic_ticks();
    int64_t deadline = makhos_os_deadline_ticks(start, sa->delay_ms);
    while (makhos_os_monotonic_ticks() < deadline) {
#if defined(_WIN32)
        Sleep(5);
#else
        struct timespec ts = {0, 5000000L};
        nanosleep(&ts, NULL);
#endif
    }
    makhos_lazy_smp_request_stop(sa->smp);
    MAKHOS_OS_THREAD_RETURN_ZERO;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <model.mknnue> <tmp_dir> [depth=8]\n", argv[0]);
        return 2;
    }
    const char *model_path = argv[1];
    const char *tmp_dir = argv[2];
    int depth = 8;
    if (argc >= 4) {
        errno = 0;
        char *end = NULL;
        long parsed = strtol(argv[3], &end, 10);
        if (errno == 0 && end != argv[3] && *end == '\0' && parsed >= 2L && parsed <= 18L) {
            depth = (int)parsed;
        }
    }

    v3b_ensure_king_tables();

    /* 1. Fail-closed checks BEFORE valid load */
    char missing_path[4096], trunc_path[4096], flipped_path[4096];
    snprintf(missing_path, sizeof(missing_path), "%s/does_not_exist.mknnue", tmp_dir);
    snprintf(trunc_path, sizeof(trunc_path), "%s/truncated.mknnue", tmp_dir);
    snprintf(flipped_path, sizeof(flipped_path), "%s/flipped.mknnue", tmp_dir);

    if (makhos_search_nnue_load_model(missing_path) == 0) {
        fprintf(stderr, "FAIL accepted missing model\n");
        return 1;
    }
    if (!write_modified_copy(model_path, trunc_path, true, false) ||
        makhos_search_nnue_load_model(trunc_path) == 0) {
        fprintf(stderr, "FAIL accepted truncated model\n");
        return 1;
    }
    if (!write_modified_copy(model_path, flipped_path, false, true) ||
        makhos_search_nnue_load_model(flipped_path) == 0) {
        fprintf(stderr, "FAIL accepted 1-byte-flipped model\n");
        return 1;
    }
    (void)remove(trunc_path);
    (void)remove(flipped_path);
    printf("PASS Fail-closed model checks (missing/truncated/1-byte-flipped rejected)\n");

    /* 2. Load valid pinned model */
    int lrc = makhos_search_nnue_load_model(model_path);
    if (lrc != 0 || !makhos_search_nnue_ready()) {
        fprintf(stderr, "FAIL valid model rejected: rc=%d err=%s\n", lrc,
                makhos_search_nnue_last_error());
        return 1;
    }
    printf("PASS Loaded valid MKNNUE9 model (cfg=%s)\n", FREED_CONFIG_FINGERPRINT);

    /* 3. 1T NNUE search on worker thread (tests 4 MiB pthread stack + PARITY_GUARD + ASan/UBSan) */
    WorkerArgs wa = {depth, 16, 0U, 0};
    MakhosOsThread th;
    if (!makhos_os_thread_create(&th, worker_bench_entry, &wa) || !makhos_os_thread_join(&th) ||
        !wa.ok) {
        fprintf(stderr, "FAIL worker-thread 1T NNUE search\n");
        return 1;
    }
    printf("PASS 1T NNUE worker-thread bench (d=%d, %" PRIu64 " nodes)\n", depth, wa.total_nodes);

    /* 4a. 4T PersistentSmpPool Lazy SMP V3 warmup + helper handoff (max_depth > 14, time >= 200) */
    void *smp = makhos_lazy_smp_create(4, (uint64_t)1U << 18);
    if (smp == NULL) {
        fprintf(stderr, "FAIL makhos_lazy_smp_create(4)\n");
        return 1;
    }
    Position sp;
    parse_position(FREED_BENCH_CASES[0].position, &sp);
    MakhosSearchResult sres;
    int src = makhos_lazy_smp_run(smp, sp.red, sp.black, sp.kings, (int)sp.turn,
                                  (int)sp.reversible_plies, 20, 600, 80, 3, NULL, 0U, &sres);
    if (src != 0 || sres.nodes == 0U || sres.best_move.path_len < 2U) {
        fprintf(stderr, "FAIL 4T Lazy SMP V3 warmup search rc=%d nodes=%" PRIu64 "\n", src,
                sres.nodes);
        makhos_lazy_smp_destroy(smp);
        return 1;
    }
    printf("PASS 4T Lazy SMP V3 NNUE warmup search (d=%u, %" PRIu64 " nodes)\n", sres.depth,
           sres.nodes);

    /* 4b. Concurrent makhos_lazy_smp_request_stop during active 4T search */
    makhos_os_monotonic_init();
    StopArgs sa = {smp, 120};
    MakhosOsThread stop_th;
    if (!makhos_os_thread_create(&stop_th, delayed_stop_entry, &sa)) {
        fprintf(stderr, "FAIL create stop thread\n");
        makhos_lazy_smp_destroy(smp);
        return 1;
    }
    MakhosSearchResult stop_res;
    int stop_rc =
        makhos_lazy_smp_run(smp, sp.red, sp.black, sp.kings, (int)sp.turn, (int)sp.reversible_plies,
                            30, 5000, 80, 3, NULL, 0U, &stop_res);
    (void)makhos_os_thread_join(&stop_th);
    if (stop_rc != 0 || stop_res.nodes == 0U || stop_res.best_move.path_len < 2U) {
        fprintf(stderr, "FAIL 4T Lazy SMP V3 stop search rc=%d nodes=%" PRIu64 "\n", stop_rc,
                stop_res.nodes);
        makhos_lazy_smp_destroy(smp);
        return 1;
    }
    makhos_lazy_smp_clear(smp);
    makhos_lazy_smp_destroy(smp);
    printf("PASS 4T Lazy SMP V3 concurrent stop (d=%u, %" PRIu64 " nodes)\n", stop_res.depth,
           stop_res.nodes);
    return 0;
}
