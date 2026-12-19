/*
 * Pure C17 Opening Book reader for Freed (`freed-doe-book-v1`).
 *
 * Dual format support:
 *   - uncompressed JSON `.mkbook` (direct read)
 *   - gzip-compressed `.mkbook.gz` (auto-detected by 0x1F 0x8B magic via freed_inflate)
 *
 * Supports exact Python parity across all three minimax-safe modes:
 *   - `safe`
 *   - `sharp`
 *   - `sharp-varied`
 */
#ifndef FREED_BOOK_H
#define FREED_BOOK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "makhos_types.h"

typedef struct FreedBook FreedBook;

typedef enum {
    FREED_BOOK_SAFE = 0,
    FREED_BOOK_SHARP = 1,
    FREED_BOOK_SHARP_VARIED = 2
} FreedBookMode;

typedef struct {
    Move move;
    char notation[96];
    int32_t minimax_cp;
    int32_t depth;
    double sharp_pressure;
    const char *mode_name;
    uint32_t candidates;
} FreedBookProbeResult;

/* Format Position into canonical Freed text (`B:BM...:BK...:RM...:RK...`). */
void freed_format_position(Position pos, char *buf, size_t buf_size);

/* Format Move notation (`25-22` or `11x18x25`). */
void freed_format_move(const Move *move, char *buf, size_t buf_size);
void freed_format_packed_move(const MakhosPackedMove *move, char *buf, size_t buf_size);

/* Load a `.mkbook` or `.mkbook.gz` file. Returns NULL and writes err on failure. */
FreedBook *freed_book_load(const char *path, char *err, size_t err_size);
void freed_book_free(FreedBook *book);
size_t freed_book_entry_count(const FreedBook *book);
const char *freed_book_path(const FreedBook *book);

/* Parse mode name ("safe", "sharp", "sharp-varied"). */
bool freed_book_parse_mode(const char *text, FreedBookMode *out);
const char *freed_book_mode_name(FreedBookMode mode);

/* Probe book with strict legality + repetition-safety verification. */
bool freed_book_probe(const FreedBook *book, Position pos, const MoveList *legal,
                      const MakhosHistoryEntry *history, uint32_t history_count,
                      int repetition_limit, FreedBookMode mode, uint64_t *rng_state,
                      FreedBookProbeResult *out);

#endif /* FREED_BOOK_H */
