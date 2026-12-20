/*
 * Pure C17 Standalone UCI Protocol Runtime for Freed V3.
 */
#ifndef FREED_UCI_H
#define FREED_UCI_H

#include <stdbool.h>
#include <stdint.h>

#include "freed_dispatch.h"

#ifndef FREED_VERSION_TEXT
#define FREED_VERSION_TEXT "3.0.0-dev"
#endif

typedef struct {
    const char *nnue_model_path;
    const char *book_path;
    const char *book_mode;
    uint32_t book_seed;
    const char *rules_profile;
    const char *clockless_tb_dir;
    bool own_book;
    bool skip_tb_verify;
    int threads;
    int hash_mb;
} FreedUciConfig;

int freed_uci_run(const FreedTierOps *ops, const FreedUciConfig *config);
int freed_cli_bench(const FreedTierOps *ops, const FreedUciConfig *config, int depth);

#endif /* FREED_UCI_H */
