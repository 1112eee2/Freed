/*
 * Freed V3 Standalone Binary Entrypoint (`freed` / `freed.exe`).
 *
 * Strictly compiled at baseline x86-64 (or ARMv8-A) so CPUID + XGETBV +
 * Zen 1/2 slow-PEXT dispatch runs safely before calling any SIMD tier entry.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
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
#include "freed_embedded_net.h"
#include "freed_uci.h"
#include "makhos_cpuid_inline.h"

typedef const FreedTierOps *(*FreedTierEntryFn)(void);

typedef struct {
    const char *name;
    int isa_tier_id;
    FreedTierEntryFn entry;
} FreedTierDesc;

/* Checked in descending preference order; CPU support is verified BEFORE invoking entry(). */
static const FreedTierDesc COMPILED_TIERS[] = {
#ifdef FREED_HAS_TIER_AVX512VNNI
    {"avx512vnni", 5, freed_tier_ops_avx512vnni},
#endif
#ifdef FREED_HAS_TIER_AVXVNNI
    {"avxvnni", 4, freed_tier_ops_avxvnni},
#endif
#ifdef FREED_HAS_TIER_BMI2
    {"bmi2", 3, freed_tier_ops_bmi2},
#endif
#ifdef FREED_HAS_TIER_AVX2
    {"avx2", 2, freed_tier_ops_avx2},
#endif
#ifdef FREED_HAS_TIER_SSE41_POPCNT
    {"sse41-popcnt", 1, freed_tier_ops_sse41_popcnt},
#endif
#ifdef FREED_HAS_TIER_X86_64
    {"x86-64", 0, freed_tier_ops_x86_64},
#endif
#ifdef FREED_HAS_TIER_ARM64_DOTPROD
    {"arm64-dotprod", 11, freed_tier_ops_arm64_dotprod},
#endif
#ifdef FREED_HAS_TIER_ARM64_NEON
    {"arm64-neon", 10, freed_tier_ops_arm64_neon},
#endif
#ifdef FREED_HAS_TIER_NATIVE
    {"native", -1, freed_tier_ops_native},
#endif
};

static bool parse_bounded(const char *text, int min_v, int max_v, int *out) {
    char *end = NULL;
    long v = strtol(text, &end, 10);
    if (end == text || *end != '\0' || v < min_v || v > max_v) return false;
    *out = (int)v;
    return true;
}

static const FreedTierDesc *find_tier_desc(const char *name) {
    for (size_t i = 0U; i < sizeof(COMPILED_TIERS) / sizeof(COMPILED_TIERS[0]); ++i) {
        if (strcmp(COMPILED_TIERS[i].name, name) == 0) {
            return &COMPILED_TIERS[i];
        }
    }
    return NULL;
}

static bool tier_desc_supported(uint32_t features, const FreedTierDesc *desc) {
    if (desc->isa_tier_id < 0) return true;
    return makhos_cpuid_tier_id_supported(features, desc->isa_tier_id) != 0;
}

static const FreedTierOps *select_tier(const char *requested, char *err, size_t err_size) {
    uint32_t features = makhos_cpuid_detect_features();
    if (requested == NULL || strcmp(requested, "auto") == 0) {
        const char *detected = makhos_cpuid_tier_from_features(features);
        const FreedTierDesc *desc = find_tier_desc(detected);
        if (desc != NULL && tier_desc_supported(features, desc)) {
            return desc->entry();
        }
        for (size_t i = 0U; i < sizeof(COMPILED_TIERS) / sizeof(COMPILED_TIERS[0]); ++i) {
            if (tier_desc_supported(features, &COMPILED_TIERS[i])) {
                return COMPILED_TIERS[i].entry();
            }
        }
        snprintf(err, err_size, "no compatible ISA tier compiled in this binary");
        return NULL;
    }

    const FreedTierDesc *desc = find_tier_desc(requested);
    if (desc == NULL) {
        snprintf(err, err_size, "ISA tier '%s' is not compiled in this binary", requested);
        return NULL;
    }
    if (!tier_desc_supported(features, desc)) {
        snprintf(err, err_size, "host CPU does not support requested ISA tier '%s'", requested);
        return NULL;
    }
    return desc->entry();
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
            "  --version, --info        Print version, ISA tier, and effective config fingerprint\n"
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
#if defined(_WIN32)
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (wlen > 0 && wlen <= 4096) {
        wchar_t wpath[4096];
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, wlen) > 0) {
            FILE *wfp = NULL;
            if (_wfopen_s(&wfp, wpath, L"rb") == 0 && wfp != NULL) {
                fclose(wfp);
                return true;
            }
        }
    }
    FILE *fp = NULL;
    if (fopen_s(&fp, path, "rb") != 0 || fp == NULL) return false;
    fclose(fp);
    return true;
#else
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) return false;
    fclose(fp);
    return true;
#endif
}

static bool get_exe_dir_utf8(const char *argv0, char *dir_out, size_t dir_size, char *sep_out) {
    char exe_path[4096];
    exe_path[0] = '\0';
#if defined(_WIN32)
    wchar_t wexe[4096];
    DWORD wlen = GetModuleFileNameW(NULL, wexe, (DWORD)(sizeof(wexe) / sizeof(wexe[0]) - 1U));
    if (wlen > 0U && wlen < (DWORD)(sizeof(wexe) / sizeof(wexe[0]) - 1U)) {
        wexe[wlen] = L'\0';
        int ulen =
            WideCharToMultiByte(CP_UTF8, 0, wexe, -1, exe_path, (int)sizeof(exe_path), NULL, NULL);
        if (ulen <= 0) exe_path[0] = '\0';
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
    if (sep == NULL) {
        dir_out[0] = '\0';
        return false;
    }
    size_t dlen = (size_t)(sep - exe_path);
    if (dlen + 1U > dir_size) {
        dir_out[0] = '\0';
        return false;
    }
    memcpy(dir_out, exe_path, dlen);
    dir_out[dlen] = '\0';
    *sep_out = *sep;
    return true;
}

static bool is_relative_path(const char *path) {
    if (path == NULL || path[0] == '\0') return false;
    if (path[0] == '/' || path[0] == '\\') return false;
#if defined(_WIN32)
    if (path[1] == ':') return false;
#endif
    return true;
}

static bool resolve_nnue_model_path(const char *argv0, const char *requested, char *out,
                                    size_t out_size) {
    char exe_dir[4096];
    char sep = '/';
    bool have_dir = get_exe_dir_utf8(argv0, exe_dir, sizeof(exe_dir), &sep);

    if (requested != NULL && requested[0] != '\0') {
        if (file_exists_readable(requested)) {
            snprintf(out, out_size, "%s", requested);
            return true;
        }
        if (have_dir && is_relative_path(requested)) {
            int n = snprintf(out, out_size, "%s%c%s", exe_dir, sep, requested);
            if (n > 0 && (size_t)n < out_size && file_exists_readable(out)) {
                return true;
            }
        }
        snprintf(out, out_size, "%s", requested);
        return false;
    }

    if (have_dir) {
        int n = snprintf(out, out_size, "%s%cmodel.mknnue", exe_dir, sep);
        if (n > 0 && (size_t)n < out_size && file_exists_readable(out)) {
            return true;
        }
    }
    if (file_exists_readable("model.mknnue")) {
        snprintf(out, out_size, "model.mknnue");
        return true;
    }
    out[0] = '\0';
    return false;
}

#if defined(_WIN32)
static char *win_wide_to_utf8_dup(const wchar_t *ws) {
    if (ws == NULL) return NULL;
    int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *buf = (char *)malloc((size_t)n);
    if (buf == NULL) return NULL;
    if (WideCharToMultiByte(CP_UTF8, 0, ws, -1, buf, n, NULL, NULL) <= 0) {
        free(buf);
        return NULL;
    }
    return buf;
}

/* Parse GetCommandLineW() using standard Windows quoting rules (KERNEL32.dll only, no SHELL32). */
static bool win_get_utf8_argv(int *argc_out, char ***argv_out) {
    const wchar_t *cmd = GetCommandLineW();
    if (cmd == NULL) return false;
    size_t cmd_len = wcslen(cmd);
    wchar_t *tmp = (wchar_t *)malloc((cmd_len + 1U) * sizeof(wchar_t));
    if (tmp == NULL) return false;
    int cap = 16;
    int count = 0;
    char **vec = (char **)malloc((size_t)cap * sizeof(char *));
    if (vec == NULL) {
        free(tmp);
        return false;
    }
    const wchar_t *p = cmd;
    while (*p != L'\0') {
        while (*p == L' ' || *p == L'\t')
            ++p;
        if (*p == L'\0') break;
        size_t tlen = 0U;
        bool in_quotes = false;
        while (*p != L'\0') {
            if (!in_quotes && (*p == L' ' || *p == L'\t')) break;
            if (*p == L'\\') {
                size_t bs = 0U;
                while (*p == L'\\') {
                    ++bs;
                    ++p;
                }
                if (*p == L'"') {
                    for (size_t k = 0U; k < bs / 2U; ++k)
                        tmp[tlen++] = L'\\';
                    if ((bs & 1U) != 0U) {
                        tmp[tlen++] = L'"';
                    } else {
                        in_quotes = !in_quotes;
                    }
                    ++p;
                } else {
                    for (size_t k = 0U; k < bs; ++k)
                        tmp[tlen++] = L'\\';
                }
            } else if (*p == L'"') {
                if (in_quotes && p[1] == L'"') {
                    tmp[tlen++] = L'"';
                    p += 2;
                } else {
                    in_quotes = !in_quotes;
                    ++p;
                }
            } else {
                tmp[tlen++] = *p++;
            }
        }
        tmp[tlen] = L'\0';
        char *u8 = win_wide_to_utf8_dup(tmp);
        if (u8 == NULL) {
            for (int k = 0; k < count; ++k)
                free(vec[k]);
            free(vec);
            free(tmp);
            return false;
        }
        if (count >= cap) {
            cap *= 2;
            char **nv = (char **)realloc(vec, (size_t)cap * sizeof(char *));
            if (nv == NULL) {
                free(u8);
                for (int k = 0; k < count; ++k)
                    free(vec[k]);
                free(vec);
                free(tmp);
                return false;
            }
            vec = nv;
        }
        vec[count++] = u8;
    }
    free(tmp);
    *argc_out = count;
    *argv_out = vec;
    return count > 0;
}
#endif

static int freed_main_utf8(int argc, char **argv) {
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

    char *env_tb_owned = NULL;
    if (cfg.clockless_tb_dir == NULL) {
#if defined(_WIN32)
        const wchar_t *wenv = _wgetenv(L"MAKHOS_CLOCKLESS_TB_DIR");
        if (wenv != NULL && wenv[0] != L'\0') {
            env_tb_owned = win_wide_to_utf8_dup(wenv);
            cfg.clockless_tb_dir = env_tb_owned;
        }
#else
        const char *env_tb = getenv("MAKHOS_CLOCKLESS_TB_DIR");
        if (env_tb != NULL && env_tb[0] != '\0') cfg.clockless_tb_dir = env_tb;
#endif
    }

    char err[256] = "";
    const FreedTierOps *ops = select_tier(isa_req, err, sizeof(err));
    if (ops == NULL) {
        fprintf(stderr, "freed: %s\n", err);
        free(env_tb_owned);
        return 2;
    }

    if (show_version) {
        printf("Freed %s | isa=%s | nnue=%s | smp=%s | tb_clockless=%s | cfg=%s",
               FREED_VERSION_TEXT, ops->tier_name, ops->nnue_compiled ? "yes" : "no",
               ops->lazy_smp_compiled ? "yes" : "no", ops->tb_clockless_compiled ? "yes" : "no",
               ops->config_fingerprint != NULL ? ops->config_fingerprint : "unknown");
        if (ops->nnue_compiled && ops->nnue_model_sha256 != NULL) {
            printf(" | model_pin=%.16s", ops->nnue_model_sha256());
        }
#if defined(__clang__) || defined(__GNUC__)
        printf(" | compiler=%s", __VERSION__);
#endif
        printf(" | net=%s\n", freed_embedded_net_size() ? "embedded" : "external");
        free(env_tb_owned);
        return 0;
    }

    char resolved_nnue_path[4096];
    resolved_nnue_path[0] = '\0';
    if (cfg.nnue_model_path != NULL &&
        (!cfg.nnue_model_path[0] || strlen(cfg.nnue_model_path) >= sizeof(resolved_nnue_path))) {
        fprintf(stderr, "Invalid --nnue-model path; omit the option to restore the default\n");
        free(env_tb_owned);
        return 1;
    }
    if (ops->nnue_compiled && (cfg.nnue_model_path != NULL || !freed_embedded_net_size())) {
        if (resolve_nnue_model_path(argc > 0 ? argv[0] : NULL, cfg.nnue_model_path,
                                    resolved_nnue_path, sizeof(resolved_nnue_path)) ||
            cfg.nnue_model_path != NULL) {
            cfg.nnue_model_path = resolved_nnue_path;
        }
    }

    int rc = 1;
    if (pos_idx >= argc || strcmp(argv[pos_idx], "uci") == 0) {
        rc = freed_uci_run(ops, &cfg);
        free(env_tb_owned);
        return rc;
    }

    const char *cmd = argv[pos_idx];
    int rem = argc - pos_idx;
    if (strcmp(cmd, "bench") == 0 && (rem == 1 || rem == 2)) {
        int depth = FREED_BENCH_DEFAULT_DEPTH;
        if (rem == 2 && !parse_bounded(argv[pos_idx + 1], 1, 24, &depth)) {
            fprintf(stderr, "bench requires DEPTH in 1..24\n");
            free(env_tb_owned);
            return 1;
        }
        rc = freed_cli_bench(ops, &cfg, depth);
        free(env_tb_owned);
        return rc;
    }
    if (strcmp(cmd, "perft") == 0 && rem == 2) {
        int depth = 0;
        if (!parse_bounded(argv[pos_idx + 1], 1, 15, &depth)) {
            fprintf(stderr, "DEPTH must be an integer in 1..15\n");
            free(env_tb_owned);
            return 1;
        }
        rc = ops->cmd_perft(depth);
        free(env_tb_owned);
        return rc;
    }
    if (strcmp(cmd, "perft-position") == 0 && rem == 3) {
        int depth = 0;
        if (!parse_bounded(argv[pos_idx + 2], 1, 15, &depth)) {
            fprintf(stderr, "DEPTH must be an integer in 1..15\n");
            free(env_tb_owned);
            return 1;
        }
        rc = ops->cmd_position_perft(argv[pos_idx + 1], depth);
        free(env_tb_owned);
        return rc;
    }
    if (strcmp(cmd, "moves") == 0 && rem == 2) {
        rc = ops->cmd_moves(argv[pos_idx + 1]);
        free(env_tb_owned);
        return rc;
    }
    if (strcmp(cmd, "moves-state") == 0 && rem == 3) {
        int clk = 0;
        if (!parse_bounded(argv[pos_idx + 2], 0, 200, &clk)) {
            fprintf(stderr, "moves-state requires CLOCK in 0..200\n");
            free(env_tb_owned);
            return 1;
        }
        rc = ops->cmd_move_states(argv[pos_idx + 1], clk);
        free(env_tb_owned);
        return rc;
    }

    print_usage(stderr);
    free(env_tb_owned);
    return 1;
}

int main(int argc, char **argv) {
#if defined(_WIN32)
    int u8_argc = 0;
    char **u8_argv = NULL;
    if (win_get_utf8_argv(&u8_argc, &u8_argv)) {
        int rc = freed_main_utf8(u8_argc, u8_argv);
        for (int i = 0; i < u8_argc; ++i)
            free(u8_argv[i]);
        free(u8_argv);
        return rc;
    }
#endif
    return freed_main_utf8(argc, argv);
}
