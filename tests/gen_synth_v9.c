/*
 * Deterministic synthetic MKNNUE9 (B=8 FT=384) test-model generator for CI/sanitizers.
 *
 * Writes a valid 520,316-byte MKNNUE9 binary and matching compile-time SHA-256
 * pin header so CI and `make sanitize` / `make tsan` can execute full-engine
 * NNUE search, PARITY_GUARD, and fail-closed tests without external downloads.
 */
#define _CRT_SECURE_NO_WARNINGS
#define MAKHOS_API static
#define MAKHOS_NNUE_V9 1
#define MAKHOS_NNUE_BUCKETS 8
#define MAKHOS_NNUE_FEATURE_WIDTH 384
#define MAKHOS_NNUE_HIDDEN_WIDTH 32
#define MAKHOS_NNUE_ALLOW_NON_AVX2 1

#include "makhos_nnue_scalar.c"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t s_rng = UINT64_C(0xA0761D6478BD642F);

static uint32_t next_u32(void) {
    uint64_t x = s_rng;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    s_rng = x;
    return (uint32_t)((x * UINT64_C(0x2545F4914F6CDD1D)) >> 32);
}

static int32_t next_range(int32_t lo, int32_t hi) {
    uint32_t span = (uint32_t)(hi - lo + 1);
    return lo + (int32_t)(next_u32() % span);
}

static void put_le16(uint8_t *p, int16_t v) {
    uint16_t u = (uint16_t)v;
    p[0] = (uint8_t)(u & 0xFFU);
    p[1] = (uint8_t)((u >> 8U) & 0xFFU);
}

static void put_le32(uint8_t *p, uint32_t u) {
    p[0] = (uint8_t)(u & 0xFFU);
    p[1] = (uint8_t)((u >> 8U) & 0xFFU);
    p[2] = (uint8_t)((u >> 16U) & 0xFFU);
    p[3] = (uint8_t)((u >> 24U) & 0xFFU);
}

static void put_le64(uint8_t *p, uint64_t u) {
    for (size_t i = 0U; i < 8U; ++i) {
        p[i] = (uint8_t)((u >> (i * 8U)) & 0xFFU);
    }
}

static void write_hex_bytes(FILE *fp, const uint8_t d[32]) {
    fprintf(fp, "{");
    for (size_t i = 0U; i < 32U; ++i) {
        fprintf(fp, "%s0x%02x", i == 0U ? "" : ", ", (unsigned)d[i]);
    }
    fprintf(fp, "}");
}

static void write_hex_text(FILE *fp, const uint8_t d[32]) {
    fprintf(fp, "\"");
    for (size_t i = 0U; i < 32U; ++i) {
        fprintf(fp, "%02X", (unsigned)d[i]);
    }
    fprintf(fp, "\"");
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <out_model.mknnue> <out_pin.h>\n", argv[0]);
        return 2;
    }
    const size_t total = (size_t)(HEADER_BYTES + PAYLOAD_BYTES);
    uint8_t *buf = (uint8_t *)calloc(1U, total);
    if (buf == NULL) return 1;

    uint8_t src_sha[32];
    for (size_t i = 0U; i < 32U; ++i) {
        src_sha[i] = (uint8_t)(0xA0U + i);
    }

    uint8_t *payload = buf + HEADER_BYTES;
    size_t off = 0U;

    /* base_weights[PSQT_DIMS][FEATURE_WIDTH] (int16) */
    for (size_t r = 0U; r < PSQT_DIMS; ++r) {
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            put_le16(payload + off, (int16_t)next_range(-160, 160));
            off += 2U;
        }
    }
    /* pair_weights[INPUT_DIMENSIONS - PSQT_DIMS][FEATURE_WIDTH] (int8) */
    for (size_t r = 0U; r < INPUT_DIMENSIONS - PSQT_DIMS; ++r) {
        for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
            payload[off++] = (uint8_t)(int8_t)next_range(-28, 28);
        }
    }
    /* feature_bias[FEATURE_WIDTH] (int16) */
    for (size_t c = 0U; c < FEATURE_WIDTH; ++c) {
        put_le16(payload + off, (int16_t)next_range(-220, 120));
        off += 2U;
    }
    /* Per-bucket hidden / L2 / output weights and biases */
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
            for (size_t c = 0U; c < HIDDEN_INPUT_WIDTH; ++c) {
                payload[off++] = (uint8_t)(int8_t)next_range(-24, 24);
            }
        }
        for (size_t r = 0U; r < HIDDEN_WIDTH; ++r) {
            put_le32(payload + off, (uint32_t)next_range(-1000, 1000));
            off += 4U;
        }
        for (size_t r = 0U; r < HIDDEN2_WIDTH; ++r) {
            for (size_t c = 0U; c < HIDDEN1_DUAL_WIDTH; ++c) {
                payload[off++] = (uint8_t)(int8_t)next_range(-24, 24);
            }
        }
        for (size_t r = 0U; r < HIDDEN2_WIDTH; ++r) {
            put_le32(payload + off, (uint32_t)next_range(-1000, 1000));
            off += 4U;
        }
        for (size_t c = 0U; c < OUTPUT_INPUT_WIDTH; ++c) {
            payload[off++] = (uint8_t)(int8_t)next_range(-24, 24);
        }
        put_le32(payload + off, (uint32_t)next_range(-500, 500));
        off += 4U;
    }
    /* psqt_weights[PSQT_DIMS][OUTPUT_BUCKETS] (int32) */
    for (size_t r = 0U; r < PSQT_DIMS; ++r) {
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            put_le32(payload + off, (uint32_t)next_range(-600, 600));
            off += 4U;
        }
    }

    if (off != PAYLOAD_BYTES) {
        fprintf(stderr, "Layout mismatch: off=%zu PAYLOAD_BYTES=%zu\n", off, (size_t)PAYLOAD_BYTES);
        free(buf);
        return 1;
    }

    memcpy(buf, expected_magic, sizeof(expected_magic));
    put_le32(buf + 8U, EXPECTED_FORMAT_VERSION);
    put_le32(buf + 12U, HEADER_BYTES);
    put_le32(buf + 16U, INPUT_DIMENSIONS);
    put_le32(buf + 20U, FEATURE_WIDTH);
    put_le32(buf + 24U, HIDDEN_WIDTH);
    put_le32(buf + 28U, OUTPUT_WIDTH);
    put_le32(buf + 32U, FEATURE_SCALE);
    put_le32(buf + 36U, ACTIVATION_SCALE);
    put_le32(buf + 40U, HIDDEN_WEIGHT_SCALE);
    put_le32(buf + 44U, OUTPUT_WEIGHT_SCALE);
    put_le32(buf + 48U, NONTERMINAL_CP_BOUND);
    memcpy(buf + 52U, expected_feature_sha, 32U);
    memcpy(buf + 84U, expected_ruleset_sha, 32U);
    memcpy(buf + 116U, src_sha, 32U);
    put_le64(buf + 148U, PAYLOAD_BYTES);
    sha256_bytes(payload, PAYLOAD_BYTES, buf + 156U);

    uint8_t file_sha[32];
    sha256_bytes(buf, total, file_sha);

    FILE *mf = fopen(argv[1], "wb");
    if (mf == NULL || fwrite(buf, 1U, total, mf) != total) {
        if (mf != NULL) fclose(mf);
        free(buf);
        fprintf(stderr, "Failed writing %s\n", argv[1]);
        return 1;
    }
    fclose(mf);
    free(buf);

    FILE *hf = fopen(argv[2], "wb");
    if (hf == NULL) {
        fprintf(stderr, "Failed writing %s\n", argv[2]);
        return 1;
    }
    fprintf(hf, "#define MAKHOS_NNUE_MODEL_PINNED 1\n");
    fprintf(hf, "#define MAKHOS_NNUE_PIN_MODEL_SHA256 ");
    write_hex_bytes(hf, file_sha);
    fprintf(hf, "\n#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256 ");
    write_hex_bytes(hf, src_sha);
    fprintf(hf, "\n#define MAKHOS_NNUE_PIN_MODEL_SHA256_TEXT ");
    write_hex_text(hf, file_sha);
    fprintf(hf, "\n#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256_TEXT ");
    write_hex_text(hf, src_sha);
    fprintf(hf, "\n");
    fclose(hf);
    return 0;
}
