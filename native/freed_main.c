/*
 * Freed V3 Standalone Binary Entrypoint (`freed` / `freed.exe`).
 *
 * Strictly compiled at baseline x86-64 so CPUID + XGETBV + Zen 1/2 slow-PEXT
 * dispatch runs safely before calling any SIMD translation unit.
 */
#define _CRT_SECURE_NO_WARNINGS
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
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

#include "freed_bench_suite.h"
#include "freed_dispatch.h"
#include "freed_uci.h"
#include "makhos_cpuid_inline.h"

static bool parse_bounded(const char *text, int min_v, int max_v, int *out) {
    char *end = NULL;
    long v = strtol(text, &end, 10);
    if (end == text || *end != '\0' || v < min_v || v > max_v) return false;
    *out = (int)v;
    return true;
}

static const FreedTierOps *lookup_tier(const char *name) {
#ifdef FREED_HAS_TIER_AVX512VNNI
    if (strcmp(name, "avx512vnni") == 0) return freed_tier_ops_avx512vnni();
#endif
#ifdef FREED_HAS_TIER_AVXVNNI
    if (strcmp(name, "avxvnni") == 0) return freed_tier_ops_avxvnni();
#endif
#ifdef FREED_HAS_TIER_BMI2
    if (strcmp(name, "bmi2") == 0) return freed_tier_ops_bmi2();
#endif
#ifdef FREED_HAS_TIER_AVX2
    if (strcmp(name, "avx2") == 0) return freed_tier_ops_avx2();
#endif
#ifdef FREED_HAS_TIER_SSE41_POPCNT
    if (strcmp(name, "sse41-popcnt") == 0) return freed_tier_ops_sse41_popcnt();
#endif
#ifdef FREED_HAS_TIER_X86_64
    if (strcmp(name, "x86-64") == 0) return freed_tier_ops_x86_64();
#endif
#ifdef FREED_HAS_TIER_ARM64_DOTPROD
    if (strcmp(name, "arm64-dotprod") == 0) return freed_tier_ops_arm64_dotprod();
#endif
#ifdef FREED_HAS_TIER_ARM64_NEON
    if (strcmp(name, "arm64-neon") == 0) return freed_tier_ops_arm64_neon();
#endif
#ifdef FREED_HAS_TIER_NATIVE
    if (strcmp(name, "native") == 0) return freed_tier_ops_native();
#endif
    return NULL;
}

static const FreedTierOps *select_tier(const char *requested, char *err, size_t err_size) {
    uint32_t features = makhos_cpuid_detect_features();
    if (requested == NULL || strcmp(requested, "auto") == 0) {
        const char *detected = makhos_cpuid_tier_from_features(features);
        const FreedTierOps *ops = lookup_tier(detected);
        if (ops != NULL) return ops;

        static const char *const fallback[] = {"avx512vnni",    "avxvnni",      "bmi2",
                                               "avx2",          "sse41-popcnt", "x86-64",
                                               "arm64-dotprod", "arm64-neon",   "native"};
        for (size_t i = 0U; i < sizeof(fallback) / sizeof(fallback[0]); ++i) {
            ops = lookup_tier(fallback[i]);
            if (ops == NULL) continue;
            if (strcmp(fallback[i], "native") == 0 ||
                makhos_cpuid_tier_id_supported(features, ops->isa_tier_id)) {
                return ops;
            }
        }
        snprintf(err, err_size, "no compatible ISA tier compiled in this binary");
        return NULL;
    }

    const FreedTierOps *ops = lookup_tier(requested);
    if (ops == NULL) {
        snprintf(err, err_size, "ISA tier '%s' is not compiled in this binary", requested);
        return NULL;
    }
    if (strcmp(requested, "native") != 0 &&
        !makhos_cpuid_tier_id_supported(features, ops->isa_tier_id)) {
        snprintf(err, err_size, "host CPU does not support requested ISA tier '%s'", requested);
        return NULL;
    }
    return ops;
}

static void print_usage(FILE *fp) {
    fprintf(fp,
            "Freed %s — Standalone Thai Makhos Engine (Pure C17 Multi-ISA)\n"
            "\n"
            "Usage: freed [OPTIONS] [COMMAND]\n"
            "\n"
            "Options:\n"
            "  --isa TIER               auto | x86-64 | sse41-popcnt | avx2 | bmi2 | avxvnni | "
            "avx512vnni | arm64-neon | arm64-dotprod\n"
            "  --nnue-model PATH        Path to SHA-256-verified .mknnue weights (alias: --model)\n"
            "  --book PATH              Opening book .mkbook or .mkbook.gz (alias: --own-book)\n"
            "  --book-mode MODE         safe | sharp | sharp-varied (default: sharp-varied)\n"
            "  --book-seed N            Deterministic PRNG seed for sharp-varied (default: 0)\n"
            "  --rules PROFILE          project | invincible2 (default: project)\n"
            "  --tb-dir DIR             Clockless TB2-6 directory for invincible2\n"
            "  --skip-tb-verify         Skip per-file FNV-1a verification when opening clockless "
            "TB2-6\n"
            "  --version, --info        Print version and dispatched ISA tier\n"
            "  -h, --help               Show this help\n"
            "\n"
            "Commands:\n"
            "  uci                      Run UCI protocol loop (default)\n"
            "  bench [DEPTH]            Run locked 8-position benchmark (default depth %d)\n"
            "  perft DEPTH              Run initial-position Perft(1..DEPTH)\n"
            "  perft-position POS DEPTH Run Perft(DEPTH) on POS\n"
            "  moves POS                List legal moves on POS\n"
            "  moves-state POS CLOCK    List legal moves with bitboard states\n",
            FREED_VERSION_TEXT, FREED_BENCH_DEFAULT_DEPTH);
}

static bool file_exists_readable(const char *path) {
    if (path == NULL || path[0] == '\0') return false;
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) return false;
    fclose(fp);
    return true;
}

static bool find_adjacent_nnue_model(const char *argv0, char *out, size_t out_size) {
    char exe_path[4096];
    exe_path[0] = '\0';
#if defined(_WIN32)
    DWORD len = GetModuleFileNameA(NULL, exe_path, (DWORD)(sizeof(exe_path) - 1U));
    if (len > 0U && len < sizeof(exe_path) - 1U) {
        exe_path[len] = '\0';
    } else {
        exe_path[0] = '\0';
    }
#elif defined(__linux__)
    ssize_t len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1U);
    if (len > 0 && (size_t)len < sizeof(exe_path) - 1U) {
        exe_path[len] = '\0';
    } else {
        exe_path[0] = '\0';
    }
#elif defined(__APPLE__)
    uint32_t sz = (uint32_t)(sizeof(exe_path) - 1U);
    if (_NSGetExecutablePath(exe_path, &sz) == 0) {
        exe_path[sizeof(exe_path) - 1U] = '\0';
    } else {
        exe_path[0] = '\0';
    }
#endif
    if (exe_path[0] == '\0' && argv0 != NULL && argv0[0] != '\0') {
        snprintf(exe_path, sizeof(exe_path), "%s", argv0);
    }
    const char *sep = strrchr(exe_path, '/');
    const char *bsep = strrchr(exe_path, '\\');
    if (bsep != NULL && (sep == NULL || bsep > sep)) sep = bsep;
    if (sep != NULL) {
        size_t dir_len = (size_t)(sep - exe_path);
        if (dir_len + 16U < out_size) {
            snprintf(out, out_size, "%.*s%cmodel.mknnue", (int)dir_len, exe_path, *sep);
            if (file_exists_readable(out)) return true;
        }
    }
    if (file_exists_readable("model.mknnue")) {
        snprintf(out, out_size, "model.mknnue");
        return true;
    }
    out[0] = '\0';
    return false;
}

int main(int argc, char **argv) {
    FreedUciConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.rules_profile = "project";
    cfg.book_mode = "sharp-varied";
    cfg.threads = 1;
    cfg.hash_mb = 64;

    const char *isa_req = "auto";
    bool show_version = false;
    int pos_idx = argc;

    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            print_usage(stdout);
            return 0;
        }
        if (strcmp(a, "--version") == 0 || strcmp(a, "--info") == 0) {
            show_version = true;
            continue;
        }
        if (strcmp(a, "--isa") == 0 && i + 1 < argc) {
            isa_req = argv[++i];
        } else if ((strcmp(a, "--nnue-model") == 0 || strcmp(a, "--model") == 0) && i + 1 < argc) {
            cfg.nnue_model_path = argv[++i];
        } else if ((strcmp(a, "--book") == 0 || strcmp(a, "--own-book") == 0) && i + 1 < argc) {
            cfg.book_path = argv[++i];
            cfg.own_book = true;
        } else if (strcmp(a, "--book-mode") == 0 && i + 1 < argc) {
            cfg.book_mode = argv[++i];
        } else if (strcmp(a, "--book-seed") == 0 && i + 1 < argc) {
            int seed = 0;
            if (!parse_bounded(argv[++i], 0, 2147483647, &seed)) {
                fprintf(stderr, "invalid --book-seed\n");
                return 1;
            }
            cfg.book_seed = (uint32_t)seed;
        } else if (strcmp(a, "--rules") == 0 && i + 1 < argc) {
            cfg.rules_profile = argv[++i];
            if (strcmp(cfg.rules_profile, "project") != 0 &&
                strcmp(cfg.rules_profile, "invincible2") != 0) {
                fprintf(stderr, "--rules must be project or invincible2\n");
                return 1;
            }
        } else if (strcmp(a, "--tb-dir") == 0 && i + 1 < argc) {
            cfg.clockless_tb_dir = argv[++i];
        } else if (strcmp(a, "--skip-tb-verify") == 0) {
            cfg.skip_tb_verify = true;
        } else if (a[0] == '-' && a[1] == '-') {
            fprintf(stderr, "unknown or incomplete option: %s\n", a);
            return 1;
        } else {
            pos_idx = i;
            break;
        }
    }

    if (cfg.clockless_tb_dir == NULL) {
        const char *env_tb = getenv("MAKHOS_CLOCKLESS_TB_DIR");
        if (env_tb != NULL && env_tb[0] != '\0') cfg.clockless_tb_dir = env_tb;
    }

    char err[256] = "";
    const FreedTierOps *ops = select_tier(isa_req, err, sizeof(err));
    if (ops == NULL) {
        fprintf(stderr, "freed: %s\n", err);
        return 2;
    }

    if (show_version) {
        printf("Freed %s | isa=%s | nnue=%s | smp=%s | tb_clockless=%s\n", FREED_VERSION_TEXT,
               ops->tier_name, ops->nnue_compiled ? "yes" : "no",
               ops->lazy_smp_compiled ? "yes" : "no", ops->tb_clockless_compiled ? "yes" : "no");
        return 0;
    }

    char auto_nnue_path[4096];
    auto_nnue_path[0] = '\0';
    if (ops->nnue_compiled && cfg.nnue_model_path == NULL) {
        if (find_adjacent_nnue_model(argc > 0 ? argv[0] : NULL, auto_nnue_path,
                                     sizeof(auto_nnue_path))) {
            cfg.nnue_model_path = auto_nnue_path;
        }
    }

    if (pos_idx >= argc || strcmp(argv[pos_idx], "uci") == 0) {
        return freed_uci_run(ops, &cfg);
    }

    const char *cmd = argv[pos_idx];
    int rem = argc - pos_idx;
    if (strcmp(cmd, "bench") == 0 && (rem == 1 || rem == 2)) {
        int depth = FREED_BENCH_DEFAULT_DEPTH;
        if (rem == 2 && !parse_bounded(argv[pos_idx + 1], 1, 24, &depth)) {
            fprintf(stderr, "bench requires DEPTH in 1..24\n");
            return 1;
        }
        return freed_cli_bench(ops, &cfg, depth);
    }
    if (strcmp(cmd, "perft") == 0 && rem == 2) {
        int depth = 0;
        if (!parse_bounded(argv[pos_idx + 1], 1, 15, &depth)) {
            fprintf(stderr, "DEPTH must be an integer in 1..15\n");
            return 1;
        }
        return ops->cmd_perft(depth);
    }
    if (strcmp(cmd, "perft-position") == 0 && rem == 3) {
        int depth = 0;
        if (!parse_bounded(argv[pos_idx + 2], 1, 15, &depth)) {
            fprintf(stderr, "DEPTH must be an integer in 1..15\n");
            return 1;
        }
        return ops->cmd_position_perft(argv[pos_idx + 1], depth);
    }
    if (strcmp(cmd, "moves") == 0 && rem == 2) {
        return ops->cmd_moves(argv[pos_idx + 1]);
    }
    if (strcmp(cmd, "moves-state") == 0 && rem == 3) {
        int clk = 0;
        if (!parse_bounded(argv[pos_idx + 2], 0, 200, &clk)) {
            fprintf(stderr, "moves-state requires CLOCK in 0..200\n");
            return 1;
        }
        return ops->cmd_move_states(argv[pos_idx + 1], clk);
    }

    print_usage(stderr);
    return 1;
}
