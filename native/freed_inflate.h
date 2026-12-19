/*
 * Minimal zero-dependency RFC 1951 (DEFLATE) + RFC 1952 (gzip) inflater
 * for reading Freed `.mkbook.gz` opening books in pure C17.
 */
#ifndef FREED_INFLATE_H
#define FREED_INFLATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    FREED_INFLATE_OK = 0,
    FREED_INFLATE_ERR_INVALID = -1,
    FREED_INFLATE_ERR_TRUNCATED = -2,
    FREED_INFLATE_ERR_CORRUPT = -3,
    FREED_INFLATE_ERR_CHECKSUM = -4,
    FREED_INFLATE_ERR_TOO_LARGE = -5,
    FREED_INFLATE_ERR_NO_MEMORY = -6
};

static inline bool freed_is_gzip(const uint8_t *data, size_t len) {
    return data != NULL && len >= 2U && data[0] == 0x1FU && data[1] == 0x8BU;
}

/* Decompress a single- or multi-member gzip stream (RFC 1952).
 * Allocates *out_buf via malloc() with an extra trailing '\0' byte so callers
 * may parse text directly. Caller owns *out_buf and frees it with free(). */
int freed_gzip_decompress(const uint8_t *src, size_t src_len, uint8_t **out_buf, size_t *out_len,
                          size_t max_output);

#endif /* FREED_INFLATE_H */
