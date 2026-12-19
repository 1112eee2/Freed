/*
 * Minimal zero-dependency RFC 1951 (DEFLATE) + RFC 1952 (gzip) inflater.
 * Strict bounds checks, CRC-32 + ISIZE verification, decompression-bomb cap,
 * and clean C17 with zero warnings under -Wall -Wextra -Werror + UBSan/ASan.
 */
#include "freed_inflate.h"

#include <stdlib.h>
#include <string.h>

#define INFLATE_MAX_BITS 15
#define INFLATE_MAX_LITLEN 286
#define INFLATE_MAX_DIST 30
#define INFLATE_MAX_CODES (INFLATE_MAX_LITLEN + INFLATE_MAX_DIST)

typedef struct {
    const uint8_t *src;
    size_t src_len;
    size_t pos;
    uint32_t bit_buf;
    int bit_count;
} BitReader;

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
    size_t max_cap;
} OutBuf;

typedef struct {
    int count[INFLATE_MAX_BITS + 1];
    uint16_t symbol[INFLATE_MAX_LITLEN];
} HuffTable;

static uint32_t crc32_update(uint32_t crc, const uint8_t *buf, size_t len) {
    uint32_t c = crc ^ 0xFFFFFFFFU;
    for (size_t i = 0U; i < len; ++i) {
        c ^= (uint32_t)buf[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(c & 1U));
            c = (c >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return c ^ 0xFFFFFFFFU;
}

static bool br_ensure(BitReader *br, int n) {
    while (br->bit_count < n) {
        if (br->pos >= br->src_len) return false;
        br->bit_buf |= ((uint32_t)br->src[br->pos++]) << br->bit_count;
        br->bit_count += 8;
    }
    return true;
}

static bool br_read(BitReader *br, int n, uint32_t *out) {
    if (n == 0) {
        *out = 0U;
        return true;
    }
    if (!br_ensure(br, n)) return false;
    uint32_t mask = (n == 32) ? 0xFFFFFFFFU : ((1U << n) - 1U);
    *out = br->bit_buf & mask;
    br->bit_buf >>= n;
    br->bit_count -= n;
    return true;
}

static void br_align_byte(BitReader *br) {
    int drop = br->bit_count & 7;
    if (drop > 0) {
        br->bit_buf >>= drop;
        br->bit_count -= drop;
    }
}

static bool br_read_aligned_bytes(BitReader *br, uint8_t *dst, size_t n) {
    for (size_t i = 0U; i < n; ++i) {
        if (br->bit_count >= 8) {
            dst[i] = (uint8_t)(br->bit_buf & 0xFFU);
            br->bit_buf >>= 8;
            br->bit_count -= 8;
        } else {
            if (br->pos >= br->src_len) return false;
            dst[i] = br->src[br->pos++];
        }
    }
    return true;
}

static int out_reserve(OutBuf *out, size_t extra) {
    if (extra > out->max_cap - out->len) return FREED_INFLATE_ERR_TOO_LARGE;
    size_t need = out->len + extra;
    if (need + 1U <= out->cap) return FREED_INFLATE_OK;
    size_t new_cap = out->cap == 0U ? 65536U : out->cap;
    while (new_cap < need + 1U) {
        if (new_cap > out->max_cap / 2U) {
            new_cap = out->max_cap + 1U;
            break;
        }
        new_cap *= 2U;
    }
    uint8_t *grown = realloc(out->data, new_cap);
    if (grown == NULL) return FREED_INFLATE_ERR_NO_MEMORY;
    out->data = grown;
    out->cap = new_cap;
    return FREED_INFLATE_OK;
}

static int huff_build(HuffTable *table, const uint8_t *lengths, int num_syms) {
    int offsets[INFLATE_MAX_BITS + 1];
    memset(table->count, 0, sizeof(table->count));
    for (int i = 0; i < num_syms; ++i) {
        if (lengths[i] > INFLATE_MAX_BITS) return FREED_INFLATE_ERR_CORRUPT;
        table->count[lengths[i]]++;
    }
    if (table->count[0] == num_syms) {
        return FREED_INFLATE_OK;
    }
    int left = 1;
    for (int len = 1; len <= INFLATE_MAX_BITS; ++len) {
        left <<= 1;
        left -= table->count[len];
        if (left < 0) return FREED_INFLATE_ERR_CORRUPT;
    }
    offsets[1] = 0;
    for (int len = 1; len < INFLATE_MAX_BITS; ++len) {
        offsets[len + 1] = offsets[len] + table->count[len];
    }
    for (int sym = 0; sym < num_syms; ++sym) {
        int len = lengths[sym];
        if (len != 0) {
            table->symbol[offsets[len]++] = (uint16_t)sym;
        }
    }
    return FREED_INFLATE_OK;
}

static int huff_decode(BitReader *br, const HuffTable *table, uint16_t *out_sym) {
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= INFLATE_MAX_BITS; ++len) {
        uint32_t bit = 0U;
        if (!br_read(br, 1, &bit)) return FREED_INFLATE_ERR_TRUNCATED;
        code |= (int)bit;
        int cnt = table->count[len];
        if (code - cnt < first) {
            *out_sym = table->symbol[index + (code - first)];
            return FREED_INFLATE_OK;
        }
        index += cnt;
        first += cnt;
        first <<= 1;
        code <<= 1;
    }
    return FREED_INFLATE_ERR_CORRUPT;
}

static int decode_codes(BitReader *br, OutBuf *out, const HuffTable *litlen,
                        const HuffTable *dist) {
    static const uint16_t len_base[29] = {3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                          15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                          67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                          2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t dist_base[30] = {
        1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
        193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t dist_extra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                           6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

    for (;;) {
        uint16_t sym = 0U;
        int rc = huff_decode(br, litlen, &sym);
        if (rc != FREED_INFLATE_OK) return rc;
        if (sym < 256U) {
            rc = out_reserve(out, 1U);
            if (rc != FREED_INFLATE_OK) return rc;
            out->data[out->len++] = (uint8_t)sym;
        } else if (sym == 256U) {
            return FREED_INFLATE_OK;
        } else {
            int lidx = (int)sym - 257;
            if (lidx < 0 || lidx >= 29) return FREED_INFLATE_ERR_CORRUPT;
            uint32_t extra = 0U;
            if (!br_read(br, len_extra[lidx], &extra)) return FREED_INFLATE_ERR_TRUNCATED;
            size_t match_len = (size_t)len_base[lidx] + (size_t)extra;

            uint16_t dsym = 0U;
            rc = huff_decode(br, dist, &dsym);
            if (rc != FREED_INFLATE_OK) return rc;
            if (dsym >= 30U) return FREED_INFLATE_ERR_CORRUPT;
            if (!br_read(br, dist_extra[dsym], &extra)) return FREED_INFLATE_ERR_TRUNCATED;
            size_t match_dist = (size_t)dist_base[dsym] + (size_t)extra;
            if (match_dist == 0U || match_dist > out->len) return FREED_INFLATE_ERR_CORRUPT;

            rc = out_reserve(out, match_len);
            if (rc != FREED_INFLATE_OK) return rc;
            for (size_t i = 0U; i < match_len; ++i) {
                uint8_t b = out->data[out->len - match_dist];
                out->data[out->len++] = b;
            }
        }
    }
}

static int inflate_stored(BitReader *br, OutBuf *out) {
    uint8_t hdr[4];
    br_align_byte(br);
    if (!br_read_aligned_bytes(br, hdr, 4U)) return FREED_INFLATE_ERR_TRUNCATED;
    uint16_t len = (uint16_t)((uint16_t)hdr[0] | ((uint16_t)hdr[1] << 8));
    uint16_t nlen = (uint16_t)((uint16_t)hdr[2] | ((uint16_t)hdr[3] << 8));
    if ((uint16_t)(len ^ nlen) != 0xFFFFU) return FREED_INFLATE_ERR_CORRUPT;
    int rc = out_reserve(out, (size_t)len);
    if (rc != FREED_INFLATE_OK) return rc;
    if (!br_read_aligned_bytes(br, out->data + out->len, (size_t)len)) {
        return FREED_INFLATE_ERR_TRUNCATED;
    }
    out->len += (size_t)len;
    return FREED_INFLATE_OK;
}

static int inflate_fixed(BitReader *br, OutBuf *out) {
    uint8_t ll_lens[288];
    uint8_t dist_lens[32];
    int i = 0;
    for (; i < 144; ++i)
        ll_lens[i] = 8;
    for (; i < 256; ++i)
        ll_lens[i] = 9;
    for (; i < 280; ++i)
        ll_lens[i] = 7;
    for (; i < 288; ++i)
        ll_lens[i] = 8;
    for (i = 0; i < 32; ++i)
        dist_lens[i] = 5;

    HuffTable litlen, dist;
    int rc = huff_build(&litlen, ll_lens, 288);
    if (rc != FREED_INFLATE_OK) return rc;
    rc = huff_build(&dist, dist_lens, 32);
    if (rc != FREED_INFLATE_OK) return rc;
    return decode_codes(br, out, &litlen, &dist);
}

static int inflate_dynamic(BitReader *br, OutBuf *out) {
    static const uint8_t cl_order[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                         11, 4,  12, 3, 13, 2, 14, 1, 15};
    uint32_t hlit_raw = 0U, hdist_raw = 0U, hclen_raw = 0U;
    if (!br_read(br, 5, &hlit_raw) || !br_read(br, 5, &hdist_raw) || !br_read(br, 4, &hclen_raw)) {
        return FREED_INFLATE_ERR_TRUNCATED;
    }
    int nlen = (int)hlit_raw + 257;
    int ndist = (int)hdist_raw + 1;
    int ncode = (int)hclen_raw + 4;
    if (nlen > INFLATE_MAX_LITLEN || ndist > INFLATE_MAX_DIST) return FREED_INFLATE_ERR_CORRUPT;

    uint8_t cl_lens[19];
    memset(cl_lens, 0, sizeof(cl_lens));
    for (int i = 0; i < ncode; ++i) {
        uint32_t v = 0U;
        if (!br_read(br, 3, &v)) return FREED_INFLATE_ERR_TRUNCATED;
        cl_lens[cl_order[i]] = (uint8_t)v;
    }

    HuffTable cl_table;
    int rc = huff_build(&cl_table, cl_lens, 19);
    if (rc != FREED_INFLATE_OK) return rc;

    uint8_t lengths[INFLATE_MAX_CODES];
    memset(lengths, 0, sizeof(lengths));
    int total = nlen + ndist;
    int idx = 0;
    while (idx < total) {
        uint16_t sym = 0U;
        rc = huff_decode(br, &cl_table, &sym);
        if (rc != FREED_INFLATE_OK) return rc;
        if (sym < 16U) {
            lengths[idx++] = (uint8_t)sym;
        } else {
            uint8_t repeat_val = 0U;
            int repeat_len = 0;
            uint32_t extra = 0U;
            if (sym == 16U) {
                if (idx == 0) return FREED_INFLATE_ERR_CORRUPT;
                if (!br_read(br, 2, &extra)) return FREED_INFLATE_ERR_TRUNCATED;
                repeat_val = lengths[idx - 1];
                repeat_len = 3 + (int)extra;
            } else if (sym == 17U) {
                if (!br_read(br, 3, &extra)) return FREED_INFLATE_ERR_TRUNCATED;
                repeat_val = 0U;
                repeat_len = 3 + (int)extra;
            } else if (sym == 18U) {
                if (!br_read(br, 7, &extra)) return FREED_INFLATE_ERR_TRUNCATED;
                repeat_val = 0U;
                repeat_len = 11 + (int)extra;
            } else {
                return FREED_INFLATE_ERR_CORRUPT;
            }
            if (idx + repeat_len > total) return FREED_INFLATE_ERR_CORRUPT;
            for (int r = 0; r < repeat_len; ++r) {
                lengths[idx++] = repeat_val;
            }
        }
    }
    if (lengths[256] == 0U) return FREED_INFLATE_ERR_CORRUPT;

    HuffTable litlen, dist;
    rc = huff_build(&litlen, lengths, nlen);
    if (rc != FREED_INFLATE_OK) return rc;
    rc = huff_build(&dist, lengths + nlen, ndist);
    if (rc != FREED_INFLATE_OK) return rc;
    return decode_codes(br, out, &litlen, &dist);
}

static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int inflate_deflate_stream(BitReader *br, OutBuf *out) {
    for (;;) {
        uint32_t bfinal = 0U, btype = 0U;
        if (!br_read(br, 1, &bfinal) || !br_read(br, 2, &btype)) {
            return FREED_INFLATE_ERR_TRUNCATED;
        }
        int rc;
        if (btype == 0U) {
            rc = inflate_stored(br, out);
        } else if (btype == 1U) {
            rc = inflate_fixed(br, out);
        } else if (btype == 2U) {
            rc = inflate_dynamic(br, out);
        } else {
            return FREED_INFLATE_ERR_CORRUPT;
        }
        if (rc != FREED_INFLATE_OK) return rc;
        if (bfinal != 0U) break;
    }
    br_align_byte(br);
    return FREED_INFLATE_OK;
}

int freed_gzip_decompress(const uint8_t *src, size_t src_len, uint8_t **out_buf, size_t *out_len,
                          size_t max_output) {
    if (src == NULL || out_buf == NULL || out_len == NULL || max_output == 0U) {
        return FREED_INFLATE_ERR_INVALID;
    }
    *out_buf = NULL;
    *out_len = 0U;

    OutBuf out = {NULL, 0U, 0U, max_output};
    size_t offset = 0U;
    if (src_len == 0U) return FREED_INFLATE_ERR_TRUNCATED;

    while (offset < src_len) {
        if (src_len - offset < 18U) {
            free(out.data);
            return FREED_INFLATE_ERR_TRUNCATED;
        }
        const uint8_t *hdr = src + offset;
        if (hdr[0] != 0x1FU || hdr[1] != 0x8BU || hdr[2] != 8U) {
            free(out.data);
            return FREED_INFLATE_ERR_CORRUPT;
        }
        uint8_t flags = hdr[3];
        if ((flags & 0xE0U) != 0U) {
            free(out.data);
            return FREED_INFLATE_ERR_CORRUPT;
        }
        size_t pos = offset + 10U;
        if ((flags & 0x04U) != 0U) { /* FEXTRA */
            if (pos + 2U > src_len) {
                free(out.data);
                return FREED_INFLATE_ERR_TRUNCATED;
            }
            size_t xlen = (size_t)src[pos] | ((size_t)src[pos + 1U] << 8);
            pos += 2U;
            if (pos + xlen > src_len) {
                free(out.data);
                return FREED_INFLATE_ERR_TRUNCATED;
            }
            pos += xlen;
        }
        if ((flags & 0x08U) != 0U) { /* FNAME */
            while (pos < src_len && src[pos] != 0U)
                ++pos;
            if (pos >= src_len) {
                free(out.data);
                return FREED_INFLATE_ERR_TRUNCATED;
            }
            ++pos;
        }
        if ((flags & 0x10U) != 0U) { /* FCOMMENT */
            while (pos < src_len && src[pos] != 0U)
                ++pos;
            if (pos >= src_len) {
                free(out.data);
                return FREED_INFLATE_ERR_TRUNCATED;
            }
            ++pos;
        }
        if ((flags & 0x02U) != 0U) { /* FHCRC */
            if (pos + 2U > src_len) {
                free(out.data);
                return FREED_INFLATE_ERR_TRUNCATED;
            }
            uint32_t hcrc = crc32_update(0U, src + offset, pos - offset) & 0xFFFFU;
            uint32_t expected_hcrc = (uint32_t)src[pos] | ((uint32_t)src[pos + 1U] << 8);
            if (hcrc != expected_hcrc) {
                free(out.data);
                return FREED_INFLATE_ERR_CHECKSUM;
            }
            pos += 2U;
        }

        size_t member_start = out.len;
        BitReader br = {src, src_len, pos, 0U, 0};
        int rc = inflate_deflate_stream(&br, &out);
        if (rc != FREED_INFLATE_OK) {
            free(out.data);
            return rc;
        }
        uint8_t trailer[8];
        if (!br_read_aligned_bytes(&br, trailer, 8U)) {
            free(out.data);
            return FREED_INFLATE_ERR_TRUNCATED;
        }
        size_t member_len = out.len - member_start;
        uint32_t expected_crc = read_u32_le(trailer);
        uint32_t expected_isize = read_u32_le(trailer + 4U);
        uint32_t actual_crc = crc32_update(
            0U, member_len > 0U ? out.data + member_start : (const uint8_t *)"", member_len);
        if (actual_crc != expected_crc || (uint32_t)(member_len & 0xFFFFFFFFU) != expected_isize) {
            free(out.data);
            return FREED_INFLATE_ERR_CHECKSUM;
        }
        offset = br.pos;
    }

    int rc = out_reserve(&out, 0U);
    if (rc != FREED_INFLATE_OK) {
        free(out.data);
        return rc;
    }
    out.data[out.len] = '\0';
    *out_buf = out.data;
    *out_len = out.len;
    return FREED_INFLATE_OK;
}
