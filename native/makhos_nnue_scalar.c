#include <stdint.h>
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
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

#ifndef MAKHOS_NNUE_ARCH_X86
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#define MAKHOS_NNUE_ARCH_X86 1
#else
#define MAKHOS_NNUE_ARCH_X86 0
#endif
#endif

#ifndef MAKHOS_NNUE_ARCH_ARM64
#if defined(__aarch64__) || defined(_M_ARM64)
#define MAKHOS_NNUE_ARCH_ARM64 1
#else
#define MAKHOS_NNUE_ARCH_ARM64 0
#endif
#endif

#ifndef MAKHOS_API
#if defined(_WIN32)
#define MAKHOS_API __declspec(dllexport)
#else
#define MAKHOS_API __attribute__((visibility("default")))
#endif
#endif

#ifndef MAKHOS_NNUE_V9
#define MAKHOS_NNUE_V9 0
#endif

#if MAKHOS_NNUE_V9
#undef MAKHOS_NNUE_V5
#define MAKHOS_NNUE_V5 1
#ifndef MAKHOS_NNUE_FEATURE_WIDTH
#define MAKHOS_NNUE_FEATURE_WIDTH 384
#endif
#endif

#ifndef MAKHOS_NNUE_V5
#define MAKHOS_NNUE_V5 0
#endif

#if MAKHOS_NNUE_V5
#undef MAKHOS_NNUE_V4
#define MAKHOS_NNUE_V4 1
#ifndef MAKHOS_NNUE_FEATURE_WIDTH
#define MAKHOS_NNUE_FEATURE_WIDTH 256
#endif
#ifndef MAKHOS_NNUE_HIDDEN2_WIDTH
#define MAKHOS_NNUE_HIDDEN2_WIDTH 16
#endif
#endif

#ifndef MAKHOS_NNUE_V4
#define MAKHOS_NNUE_V4 0
#endif

#if MAKHOS_NNUE_V4
#undef MAKHOS_NNUE_U2
#define MAKHOS_NNUE_U2 1
#undef MAKHOS_NNUE_U3
#define MAKHOS_NNUE_U3 1
#ifndef MAKHOS_NNUE_BUCKETS
#define MAKHOS_NNUE_BUCKETS 8
#elif MAKHOS_NNUE_BUCKETS == 1
#undef MAKHOS_NNUE_BUCKETS
#define MAKHOS_NNUE_BUCKETS 8
#endif
#endif

#ifndef MAKHOS_NNUE_U2
#define MAKHOS_NNUE_U2 0
#endif

#ifndef MAKHOS_NNUE_BUCKETS
#define MAKHOS_NNUE_BUCKETS 1
#endif

#ifndef MAKHOS_NNUE_U3
#define MAKHOS_NNUE_U3 0
#endif

#ifndef MAKHOS_SPEEDPACK_V3B
#define MAKHOS_SPEEDPACK_V3B 1
#endif

#ifndef MAKHOS_SPEEDPACK_V3
#define MAKHOS_SPEEDPACK_V3 1
#endif

#if MAKHOS_SPEEDPACK_V3B && !MAKHOS_SPEEDPACK_V3
#undef MAKHOS_SPEEDPACK_V3
#define MAKHOS_SPEEDPACK_V3 1
#endif

#ifndef MAKHOS_NNUE_ALLOW_NON_AVX2
#define MAKHOS_NNUE_ALLOW_NON_AVX2 0
#endif

#ifndef MAKHOS_NNUE_FORCE_NO_AVX2
#define MAKHOS_NNUE_FORCE_NO_AVX2 0
#endif

#ifndef MAKHOS_NNUE_FORCE_SCALAR
#define MAKHOS_NNUE_FORCE_SCALAR 0
#endif

#if !MAKHOS_NNUE_ARCH_X86 || MAKHOS_SPEEDPACK_V3 || defined(MAKHOS_ISA_TIER) ||                    \
    MAKHOS_NNUE_ALLOW_NON_AVX2 || defined(__AVX2__)
#define MAKHOS_NNUE_EXTENDED_ISA 1
#else
#define MAKHOS_NNUE_EXTENDED_ISA 0
#endif

#if MAKHOS_SPEEDPACK_V3
#define MAKHOS_NNUE_RESTRICT restrict
#else
#define MAKHOS_NNUE_RESTRICT
#endif

#if MAKHOS_NNUE_EXTENDED_ISA
#if MAKHOS_NNUE_ARCH_ARM64 && (defined(__ARM_NEON) || defined(__ARM_NEON__)) &&                    \
    !(defined(MAKHOS_ISA_TIER) && (MAKHOS_ISA_TIER == 0)) && !MAKHOS_NNUE_FORCE_NO_AVX2 &&         \
    !MAKHOS_NNUE_FORCE_SCALAR
#define MAKHOS_NNUE_BACKEND_SCALAR 0
#define MAKHOS_NNUE_BACKEND_SSE41 0
#define MAKHOS_NNUE_BACKEND_AVX2 0
#define MAKHOS_NNUE_BACKEND_AVXVNNI 0
#define MAKHOS_NNUE_BACKEND_AVX512VNNI 0
#define MAKHOS_NNUE_BACKEND_NEON 1
#elif !MAKHOS_NNUE_ARCH_X86 || (defined(MAKHOS_ISA_TIER) && (MAKHOS_ISA_TIER == 0)) ||             \
    MAKHOS_NNUE_FORCE_NO_AVX2 || MAKHOS_NNUE_FORCE_SCALAR
#define MAKHOS_NNUE_BACKEND_SCALAR 1
#define MAKHOS_NNUE_BACKEND_SSE41 0
#define MAKHOS_NNUE_BACKEND_AVX2 0
#define MAKHOS_NNUE_BACKEND_AVXVNNI 0
#define MAKHOS_NNUE_BACKEND_AVX512VNNI 0
#define MAKHOS_NNUE_BACKEND_NEON 0
#elif defined(MAKHOS_ISA_TIER) && (MAKHOS_ISA_TIER == 1)
#define MAKHOS_NNUE_BACKEND_SCALAR 0
#define MAKHOS_NNUE_BACKEND_SSE41 1
#define MAKHOS_NNUE_BACKEND_AVX2 0
#define MAKHOS_NNUE_BACKEND_AVXVNNI 0
#define MAKHOS_NNUE_BACKEND_AVX512VNNI 0
#define MAKHOS_NNUE_BACKEND_NEON 0
#elif defined(__AVX512VNNI__) && defined(__AVX512BW__) && defined(__AVX512VL__) &&                 \
    defined(__AVX512F__) && defined(__AVX512DQ__)
#define MAKHOS_NNUE_BACKEND_SCALAR 0
#define MAKHOS_NNUE_BACKEND_SSE41 0
#define MAKHOS_NNUE_BACKEND_AVX2 0
#define MAKHOS_NNUE_BACKEND_AVXVNNI 0
#define MAKHOS_NNUE_BACKEND_AVX512VNNI 1
#define MAKHOS_NNUE_BACKEND_NEON 0
#elif defined(__AVXVNNI__) && defined(__AVX2__)
#define MAKHOS_NNUE_BACKEND_SCALAR 0
#define MAKHOS_NNUE_BACKEND_SSE41 0
#define MAKHOS_NNUE_BACKEND_AVX2 0
#define MAKHOS_NNUE_BACKEND_AVXVNNI 1
#define MAKHOS_NNUE_BACKEND_AVX512VNNI 0
#define MAKHOS_NNUE_BACKEND_NEON 0
#else
#define MAKHOS_NNUE_BACKEND_SCALAR 0
#define MAKHOS_NNUE_BACKEND_SSE41 0
#define MAKHOS_NNUE_BACKEND_AVX2 1
#define MAKHOS_NNUE_BACKEND_AVXVNNI 0
#define MAKHOS_NNUE_BACKEND_AVX512VNNI 0
#define MAKHOS_NNUE_BACKEND_NEON 0
#endif
#endif

/* Accumulator width per perspective; a V3 build may set
 * -DMAKHOS_NNUE_FEATURE_WIDTH=384 or 512 (multiple of 64 for U2/U3).
 * Hidden layer width may be set via -DMAKHOS_NNUE_HIDDEN_WIDTH=32 or 64.
 * The model header must match both dimensions. */
#ifndef MAKHOS_NNUE_FEATURE_WIDTH
#if MAKHOS_NNUE_U2
#define MAKHOS_NNUE_FEATURE_WIDTH 256
#else
#define MAKHOS_NNUE_FEATURE_WIDTH 128
#endif
#endif

#ifndef MAKHOS_NNUE_HIDDEN_WIDTH
#define MAKHOS_NNUE_HIDDEN_WIDTH 32
#endif

#if MAKHOS_NNUE_U2
enum {
#if MAKHOS_NNUE_U3
    INPUT_DIMENSIONS = 921,
#else
    INPUT_DIMENSIONS = 137,
#endif
    FEATURE_WIDTH = MAKHOS_NNUE_FEATURE_WIDTH,
    PAIR_WIDTH = FEATURE_WIDTH / 2,
    PAIR_CHUNKS = PAIR_WIDTH / 4,
    HIDDEN_INPUT_WIDTH = PAIR_WIDTH * 2,
    HIDDEN_WIDTH = MAKHOS_NNUE_HIDDEN_WIDTH,
#if MAKHOS_NNUE_V5
    HIDDEN1_DUAL_WIDTH = HIDDEN_WIDTH * 2,
    HIDDEN2_WIDTH = MAKHOS_NNUE_HIDDEN2_WIDTH,
    OUTPUT_INPUT_WIDTH = HIDDEN2_WIDTH + HIDDEN1_DUAL_WIDTH,
    PSQT_DIMS = 137,
#elif MAKHOS_NNUE_V4
    OUTPUT_INPUT_WIDTH = HIDDEN_WIDTH * 2,
    PSQT_DIMS = 137,
#else
    OUTPUT_INPUT_WIDTH = HIDDEN_WIDTH,
    PSQT_DIMS = INPUT_DIMENSIONS,
#endif
    OUTPUT_BUCKETS = MAKHOS_NNUE_BUCKETS,
    OUTPUT_WIDTH = OUTPUT_BUCKETS,
    FEATURE_SCALE = 512,
    ACTIVATION_SCALE = 128,
    HIDDEN_WEIGHT_SCALE = 128,
    OUTPUT_WEIGHT_SCALE = 128,
    NONTERMINAL_CP_BOUND = 30000,
#if MAKHOS_NNUE_U3
    MAX_ACTIVE_FEATURES = 48,
#else
    MAX_ACTIVE_FEATURES = 17,
#endif
    HEADER_BYTES = 188,
#if MAKHOS_NNUE_V9
    PAYLOAD_BYTES = PSQT_DIMS * FEATURE_WIDTH * 2 + (INPUT_DIMENSIONS - PSQT_DIMS) * FEATURE_WIDTH +
                    FEATURE_WIDTH * 2 +
                    OUTPUT_BUCKETS * (HIDDEN_WIDTH * HIDDEN_INPUT_WIDTH + HIDDEN_WIDTH * 4 +
                                      HIDDEN2_WIDTH * HIDDEN1_DUAL_WIDTH + HIDDEN2_WIDTH * 4 +
                                      OUTPUT_INPUT_WIDTH + 4) +
                    PSQT_DIMS * OUTPUT_BUCKETS * 4
#elif MAKHOS_NNUE_V5
    PAYLOAD_BYTES = INPUT_DIMENSIONS * FEATURE_WIDTH * 2 + FEATURE_WIDTH * 2 +
                    OUTPUT_BUCKETS * (HIDDEN_WIDTH * HIDDEN_INPUT_WIDTH + HIDDEN_WIDTH * 4 +
                                      HIDDEN2_WIDTH * HIDDEN1_DUAL_WIDTH + HIDDEN2_WIDTH * 4 +
                                      OUTPUT_INPUT_WIDTH + 4) +
                    PSQT_DIMS * OUTPUT_BUCKETS * 4
#else
    PAYLOAD_BYTES = INPUT_DIMENSIONS * FEATURE_WIDTH * 2 + FEATURE_WIDTH * 2 +
                    OUTPUT_BUCKETS * (HIDDEN_WIDTH * HIDDEN_INPUT_WIDTH + HIDDEN_WIDTH * 4 +
                                      OUTPUT_INPUT_WIDTH + 4) +
                    PSQT_DIMS * OUTPUT_BUCKETS * 4
#endif
};
_Static_assert(FEATURE_WIDTH % 64 == 0, "MAKHOS_NNUE_U2 requires FEATURE_WIDTH % 64 == 0");
_Static_assert(HIDDEN_WIDTH == 32 || HIDDEN_WIDTH == 64,
               "MAKHOS_NNUE_U2 requires HIDDEN_WIDTH == 32 or 64");
_Static_assert(OUTPUT_BUCKETS == 1 || OUTPUT_BUCKETS == 2 || OUTPUT_BUCKETS == 5 ||
                   OUTPUT_BUCKETS == 8 || OUTPUT_BUCKETS == 12,
               "MAKHOS_NNUE_BUCKETS must be 1, 2, 5, 8, or 12");
#if MAKHOS_NNUE_V9
_Static_assert(HIDDEN_WIDTH == 32 && HIDDEN2_WIDTH == 16,
               "MAKHOS_NNUE_V9 requires HIDDEN_WIDTH == 32 and HIDDEN2_WIDTH == 16");
_Static_assert(FEATURE_WIDTH != 384 || HIDDEN_WIDTH != 32 || HIDDEN2_WIDTH != 16 ||
                   OUTPUT_BUCKETS != 8 || PAYLOAD_BYTES == 520128,
               "mknnue9 921f hybrid 384x32x16 b8 payload size");
_Static_assert(FEATURE_WIDTH != 384 || HIDDEN_WIDTH != 32 || HIDDEN2_WIDTH != 16 ||
                   OUTPUT_BUCKETS != 12 || PAYLOAD_BYTES == 576672,
               "mknnue9 921f hybrid 384x32x16 b12 payload size");
#elif MAKHOS_NNUE_V5
_Static_assert(HIDDEN_WIDTH == 32 && HIDDEN2_WIDTH == 16,
               "MAKHOS_NNUE_V5 requires HIDDEN_WIDTH == 32 and HIDDEN2_WIDTH == 16");
_Static_assert(FEATURE_WIDTH != 256 || HIDDEN_WIDTH != 32 || HIDDEN2_WIDTH != 16 ||
                   OUTPUT_BUCKETS != 8 || PAYLOAD_BYTES == 552384,
               "mknnue5 921f 256x32x16 b8 payload size");
#elif MAKHOS_NNUE_V4
_Static_assert(FEATURE_WIDTH != 256 || HIDDEN_WIDTH != 32 || OUTPUT_BUCKETS != 8 ||
                   PAYLOAD_BYTES == 543552,
               "mknnue4 921f 256x32 b8 payload size");
#elif MAKHOS_NNUE_U3
_Static_assert(FEATURE_WIDTH != 256 || HIDDEN_WIDTH != 32 || OUTPUT_BUCKETS != 2 ||
                   PAYLOAD_BYTES == 496144,
               "u3b2 256x32 payload size");
_Static_assert(FEATURE_WIDTH != 384 || HIDDEN_WIDTH != 32 || OUTPUT_BUCKETS != 2 ||
                   PAYLOAD_BYTES == 740368,
               "u3b2 384x32 payload size");
_Static_assert(FEATURE_WIDTH != 384 || HIDDEN_WIDTH != 64 || OUTPUT_BUCKETS != 2 ||
                   PAYLOAD_BYTES == 765264,
               "u3b2 384x64 payload size");
_Static_assert(FEATURE_WIDTH != 512 || HIDDEN_WIDTH != 32 || OUTPUT_BUCKETS != 2 ||
                   PAYLOAD_BYTES == 984592,
               "u3b2 512x32 payload size");
_Static_assert(FEATURE_WIDTH != 512 || HIDDEN_WIDTH != 64 || OUTPUT_BUCKETS != 2 ||
                   PAYLOAD_BYTES == 1017680,
               "u3b2 512x64 payload size");
#else
_Static_assert(FEATURE_WIDTH != 256 || HIDDEN_WIDTH != 32 || OUTPUT_BUCKETS != 1 ||
                   PAYLOAD_BYTES == 79560,
               "u2 payload size");
_Static_assert(FEATURE_WIDTH != 256 || HIDDEN_WIDTH != 32 || OUTPUT_BUCKETS != 2 ||
                   PAYLOAD_BYTES == 88464,
               "u2b2 payload size");
_Static_assert(FEATURE_WIDTH != 256 || HIDDEN_WIDTH != 32 || OUTPUT_BUCKETS != 5 ||
                   PAYLOAD_BYTES == 115176,
               "u2b5 payload size");
#endif

typedef struct {
#if MAKHOS_NNUE_V9
    int16_t base_weights[PSQT_DIMS][FEATURE_WIDTH];
    int8_t pair_weights[INPUT_DIMENSIONS - PSQT_DIMS][FEATURE_WIDTH];
#else
    int16_t feature_weights[INPUT_DIMENSIONS][FEATURE_WIDTH];
#endif
    int16_t feature_bias[FEATURE_WIDTH];
    int8_t hidden_weights[OUTPUT_BUCKETS][HIDDEN_WIDTH][HIDDEN_INPUT_WIDTH];
    int32_t hidden_bias[OUTPUT_BUCKETS][HIDDEN_WIDTH];
#if MAKHOS_NNUE_V5
    int8_t l2_weights[OUTPUT_BUCKETS][HIDDEN2_WIDTH][HIDDEN1_DUAL_WIDTH];
    int32_t l2_bias[OUTPUT_BUCKETS][HIDDEN2_WIDTH];
#endif
    int8_t output_weights[OUTPUT_BUCKETS][OUTPUT_INPUT_WIDTH];
    int32_t output_bias[OUTPUT_BUCKETS];
    int32_t psqt_weights[PSQT_DIMS][OUTPUT_BUCKETS];
} MakhosNnueScalar;
#else
enum {
    INPUT_DIMENSIONS = 137,
    FEATURE_WIDTH = MAKHOS_NNUE_FEATURE_WIDTH,
    HIDDEN_INPUT_WIDTH = FEATURE_WIDTH * 2,
    HIDDEN_WIDTH = 32,
    OUTPUT_WIDTH = 1,
    FEATURE_SCALE = 2048,
    ACTIVATION_SCALE = 127,
    HIDDEN_WEIGHT_SCALE = 256,
    OUTPUT_WEIGHT_SCALE = 192,
    NONTERMINAL_CP_BOUND = 30000,
    MAX_ACTIVE_FEATURES = 17,
    HEADER_BYTES = 188,
    PAYLOAD_BYTES = INPUT_DIMENSIONS * FEATURE_WIDTH * 2 + FEATURE_WIDTH * 2 +
                    HIDDEN_WIDTH * FEATURE_WIDTH * 2 + HIDDEN_WIDTH * 4 + HIDDEN_WIDTH + 4
};
_Static_assert(FEATURE_WIDTH % 8 == 0, "FEATURE_WIDTH must be a multiple of 8");
_Static_assert(FEATURE_WIDTH != 128 || PAYLOAD_BYTES == 43684, "v1 payload size");

typedef struct {
    int16_t feature_weights[INPUT_DIMENSIONS][FEATURE_WIDTH];
    int16_t feature_bias[FEATURE_WIDTH];
    int8_t hidden_weights[HIDDEN_WIDTH][FEATURE_WIDTH * 2];
    int32_t hidden_bias[HIDDEN_WIDTH];
    int8_t output_weights[HIDDEN_WIDTH];
    int32_t output_bias;
} MakhosNnueScalar;
#endif

typedef struct {
    uint32_t state[8];
    uint64_t bit_count;
    uint8_t block[64];
    size_t block_length;
} Sha256Context;

#ifndef MAKHOS_THREAD_LOCAL
#if defined(_MSC_VER) && !defined(__clang__)
#define MAKHOS_THREAD_LOCAL __declspec(thread)
#elif defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L) && !defined(__STDC_NO_THREADS__)
#define MAKHOS_THREAD_LOCAL _Thread_local
#elif defined(__clang__) || defined(__GNUC__)
#define MAKHOS_THREAD_LOCAL __thread
#else
#define MAKHOS_THREAD_LOCAL
#endif
#endif

static MAKHOS_THREAD_LOCAL char last_error[256];

#if MAKHOS_NNUE_V9
static const uint8_t expected_magic[8] = {'M', 'K', 'N', 'N', 'U', 'E', '9', 0};
#define EXPECTED_FORMAT_VERSION 9U
#elif MAKHOS_NNUE_V5
static const uint8_t expected_magic[8] = {'M', 'K', 'N', 'N', 'U', 'E', '5', 0};
#define EXPECTED_FORMAT_VERSION 5U
#elif MAKHOS_NNUE_V4
static const uint8_t expected_magic[8] = {'M', 'K', 'N', 'N', 'U', 'E', '4', 0};
#define EXPECTED_FORMAT_VERSION 4U
#elif MAKHOS_NNUE_U2
#if MAKHOS_NNUE_BUCKETS > 1
static const uint8_t expected_magic[8] = {'M', 'K', 'N', 'N', 'U', 'E', '3', 0};
#define EXPECTED_FORMAT_VERSION 3U
#else
static const uint8_t expected_magic[8] = {'M', 'K', 'N', 'N', 'U', 'E', '2', 0};
#define EXPECTED_FORMAT_VERSION 2U
#endif
#else
static const uint8_t expected_magic[8] = {'M', 'K', 'N', 'N', 'U', 'E', '1', 0};
#define EXPECTED_FORMAT_VERSION 1U
#endif
#if defined(__clang__) || defined(__GNUC__)
#define MAKHOS_NNUE_UNUSED __attribute__((unused))
#else
#define MAKHOS_NNUE_UNUSED
#endif

static inline MAKHOS_NNUE_UNUSED uint32_t makhos_nnue_ctz32(uint32_t v) {
#if defined(_MSC_VER) && !defined(__clang__)
    unsigned long idx = 0UL;
    _BitScanForward(&idx, (unsigned long)v);
    return (uint32_t)idx;
#elif defined(__clang__) || defined(__GNUC__)
    return (uint32_t)__builtin_ctz(v);
#else
    uint32_t n = 0U;
    while ((v & 1U) == 0U) {
        v >>= 1U;
        ++n;
    }
    return n;
#endif
}

static inline MAKHOS_NNUE_UNUSED uint32_t makhos_nnue_ctz64(uint64_t v) {
#if defined(_MSC_VER) && !defined(__clang__)
#if defined(_M_X64) || defined(_M_ARM64)
    unsigned long idx = 0UL;
    _BitScanForward64(&idx, v);
    return (uint32_t)idx;
#else
    uint32_t lo = (uint32_t)v;
    return lo != 0U ? makhos_nnue_ctz32(lo) : 32U + makhos_nnue_ctz32((uint32_t)(v >> 32U));
#endif
#elif defined(__clang__) || defined(__GNUC__)
    return (uint32_t)__builtin_ctzll(v);
#else
    uint32_t n = 0U;
    while ((v & UINT64_C(1)) == 0U) {
        v >>= 1U;
        ++n;
    }
    return n;
#endif
}

static inline MAKHOS_NNUE_UNUSED uint32_t makhos_nnue_popcnt64(uint64_t v) {
#if defined(_MSC_VER) && !defined(__clang__) && (defined(_M_X64) || defined(_M_ARM64))
    return (uint32_t)__popcnt64(v);
#elif defined(__clang__) || defined(__GNUC__)
    return (uint32_t)__builtin_popcountll(v);
#else
    v = v - ((v >> 1U) & UINT64_C(0x5555555555555555));
    v = (v & UINT64_C(0x3333333333333333)) + ((v >> 2U) & UINT64_C(0x3333333333333333));
    return (uint32_t)((((v + (v >> 4U)) & UINT64_C(0x0F0F0F0F0F0F0F0F)) *
                       UINT64_C(0x0101010101010101)) >>
                      56U);
#endif
}

#include "makhos_nnue_known_hashes.h"

#if MAKHOS_NNUE_U3
static const uint8_t expected_feature_sha[32] = MAKHOS_NNUE_U3_FEATURE_SHA256_BYTES;
#else
static const uint8_t expected_feature_sha[32] = MAKHOS_NNUE_V1_FEATURE_SHA256_BYTES;
#endif
static const uint8_t expected_ruleset_sha[32] = MAKHOS_NNUE_RULESET_SHA256_BYTES;

static const uint32_t sha256_constants[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
    0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
    0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
    0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
    0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
    0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
    0xc67178f2U};

static void set_error(const char *message) {
    size_t length = strlen(message);
    if (length >= sizeof(last_error)) {
        length = sizeof(last_error) - 1U;
    }
    memcpy(last_error, message, length);
    last_error[length] = '\0';
}

static uint32_t rotate_right(uint32_t value, uint32_t count) {
    return (value >> count) | (value << (32U - count));
}

static uint32_t read_be32(const uint8_t *bytes) {
    return ((uint32_t)bytes[0] << 24U) | ((uint32_t)bytes[1] << 16U) | ((uint32_t)bytes[2] << 8U) |
           (uint32_t)bytes[3];
}

static void write_be32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)(value >> 24U);
    bytes[1] = (uint8_t)(value >> 16U);
    bytes[2] = (uint8_t)(value >> 8U);
    bytes[3] = (uint8_t)value;
}

static void sha256_transform(Sha256Context *context, const uint8_t block[64]) {
    uint32_t schedule[64];
    for (size_t index = 0; index < 16U; ++index) {
        schedule[index] = read_be32(block + index * 4U);
    }
    for (size_t index = 16U; index < 64U; ++index) {
        uint32_t first = schedule[index - 15U];
        uint32_t second = schedule[index - 2U];
        uint32_t sigma0 = rotate_right(first, 7U) ^ rotate_right(first, 18U) ^ (first >> 3U);
        uint32_t sigma1 = rotate_right(second, 17U) ^ rotate_right(second, 19U) ^ (second >> 10U);
        schedule[index] = schedule[index - 16U] + sigma0 + schedule[index - 7U] + sigma1;
    }
    uint32_t a = context->state[0];
    uint32_t b = context->state[1];
    uint32_t c = context->state[2];
    uint32_t d = context->state[3];
    uint32_t e = context->state[4];
    uint32_t f = context->state[5];
    uint32_t g = context->state[6];
    uint32_t h = context->state[7];
    for (size_t index = 0; index < 64U; ++index) {
        uint32_t sum1 = rotate_right(e, 6U) ^ rotate_right(e, 11U) ^ rotate_right(e, 25U);
        uint32_t choice = (e & f) ^ ((~e) & g);
        uint32_t temporary1 = h + sum1 + choice + sha256_constants[index] + schedule[index];
        uint32_t sum0 = rotate_right(a, 2U) ^ rotate_right(a, 13U) ^ rotate_right(a, 22U);
        uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temporary2 = sum0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + temporary1;
        d = c;
        c = b;
        b = a;
        a = temporary1 + temporary2;
    }
    context->state[0] += a;
    context->state[1] += b;
    context->state[2] += c;
    context->state[3] += d;
    context->state[4] += e;
    context->state[5] += f;
    context->state[6] += g;
    context->state[7] += h;
}

static void sha256_init(Sha256Context *context) {
    static const uint32_t initial[8] = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
                                        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    memcpy(context->state, initial, sizeof(initial));
    context->bit_count = 0U;
    context->block_length = 0U;
}

static void sha256_update(Sha256Context *context, const uint8_t *data, size_t length) {
    context->bit_count += (uint64_t)length * 8U;
    while (length > 0U) {
        size_t capacity = 64U - context->block_length;
        size_t take = length < capacity ? length : capacity;
        memcpy(context->block + context->block_length, data, take);
        context->block_length += take;
        data += take;
        length -= take;
        if (context->block_length == 64U) {
            sha256_transform(context, context->block);
            context->block_length = 0U;
        }
    }
}

static void sha256_final(Sha256Context *context, uint8_t digest[32]) {
    context->block[context->block_length++] = 0x80U;
    if (context->block_length > 56U) {
        memset(context->block + context->block_length, 0, 64U - context->block_length);
        sha256_transform(context, context->block);
        context->block_length = 0U;
    }
    memset(context->block + context->block_length, 0, 56U - context->block_length);
    for (size_t index = 0; index < 8U; ++index) {
        context->block[63U - index] = (uint8_t)(context->bit_count >> (index * 8U));
    }
    sha256_transform(context, context->block);
    for (size_t index = 0; index < 8U; ++index) {
        write_be32(digest + index * 4U, context->state[index]);
    }
}

static void sha256_bytes(const uint8_t *data, size_t length, uint8_t digest[32]) {
    Sha256Context context;
    sha256_init(&context);
    sha256_update(&context, data, length);
    sha256_final(&context, digest);
}

static uint16_t read_le16(const uint8_t *bytes) {
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U);
}

static int16_t read_le_i16(const uint8_t *bytes) {
    uint16_t value = read_le16(bytes);
    int32_t signed_value = value <= INT16_MAX ? (int32_t)value : (int32_t)value - 65536;
    return (int16_t)signed_value;
}

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static int32_t read_le_i32(const uint8_t *bytes) {
    uint32_t value = read_le32(bytes);
    int64_t signed_value =
        value <= INT32_MAX ? (int64_t)value : (int64_t)value - INT64_C(4294967296);
    return (int32_t)signed_value;
}

static uint64_t read_le64(const uint8_t *bytes) {
    uint64_t result = 0U;
    for (size_t index = 0; index < 8U; ++index) {
        result |= (uint64_t)bytes[index] << (index * 8U);
    }
    return result;
}

static FILE *open_binary_read(const char *path) {
#if defined(_WIN32)
    if (path == NULL) return NULL;
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (wlen > 0 && wlen <= 4096) {
        wchar_t wpath[4096];
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, wlen) > 0) {
            FILE *wstream = NULL;
            if (_wfopen_s(&wstream, wpath, L"rb") == 0 && wstream != NULL) {
                return wstream;
            }
        }
    }
    FILE *stream = NULL;
    if (fopen_s(&stream, path, "rb") != 0) {
        return NULL;
    }
    return stream;
#else
    return fopen(path, "rb");
#endif
}

static int read_file(const char *path, uint8_t **encoded, size_t *length) {
    FILE *stream = open_binary_read(path);
    if (stream == NULL) {
        set_error("unable to open quantized model");
        return 0;
    }
    if (fseek(stream, 0L, SEEK_END) != 0) {
        fclose(stream);
        set_error("unable to seek quantized model");
        return 0;
    }
    long measured = ftell(stream);
    if (measured < 0L || measured > 1048576L || fseek(stream, 0L, SEEK_SET) != 0) {
        fclose(stream);
        set_error("quantized model size is invalid");
        return 0;
    }
    size_t size = (size_t)measured;
    uint8_t *buffer = (uint8_t *)malloc(size > 0U ? size : 1U);
    if (buffer == NULL) {
        fclose(stream);
        set_error("quantized model allocation failed");
        return 0;
    }
    size_t bytes_read = fread(buffer, 1U, size, stream);
    int close_status = fclose(stream);
    if (bytes_read != size || close_status != 0) {
        free(buffer);
        set_error("quantized model read failed");
        return 0;
    }
    *encoded = buffer;
    *length = size;
    return 1;
}

static int validate_header(const uint8_t *encoded, size_t length,
                           const uint8_t expected_source_model_sha256[32]) {
    if (length != (size_t)(HEADER_BYTES + PAYLOAD_BYTES)) {
        set_error("quantized model is truncated or has extra bytes");
        return 0;
    }
    if (memcmp(encoded, expected_magic, sizeof(expected_magic)) != 0 ||
        read_le32(encoded + 8U) != EXPECTED_FORMAT_VERSION ||
        read_le32(encoded + 12U) != HEADER_BYTES || read_le32(encoded + 16U) != INPUT_DIMENSIONS ||
        read_le32(encoded + 20U) != FEATURE_WIDTH || read_le32(encoded + 24U) != HIDDEN_WIDTH ||
        read_le32(encoded + 28U) != OUTPUT_WIDTH || read_le32(encoded + 32U) != FEATURE_SCALE ||
        read_le32(encoded + 36U) != ACTIVATION_SCALE ||
        read_le32(encoded + 40U) != HIDDEN_WEIGHT_SCALE ||
        read_le32(encoded + 44U) != OUTPUT_WEIGHT_SCALE ||
        read_le32(encoded + 48U) != NONTERMINAL_CP_BOUND ||
        read_le64(encoded + 148U) != PAYLOAD_BYTES) {
        set_error("quantized model header is incompatible");
        return 0;
    }
    if (memcmp(encoded + 52U, expected_feature_sha, 32U) != 0 ||
        memcmp(encoded + 84U, expected_ruleset_sha, 32U) != 0) {
        set_error("feature or ruleset identity differs");
        return 0;
    }
    if (expected_source_model_sha256 == NULL ||
        memcmp(encoded + 116U, expected_source_model_sha256, 32U) != 0) {
        set_error("source model identity differs");
        return 0;
    }
    uint8_t digest[32];
    sha256_bytes(encoded + HEADER_BYTES, PAYLOAD_BYTES, digest);
    if (memcmp(digest, encoded + 156U, 32U) != 0) {
        set_error("quantized model payload checksum differs");
        return 0;
    }
    return 1;
}

static inline int16_t nnue_ft_weight_i16(const MakhosNnueScalar *model, size_t row, size_t column) {
#if MAKHOS_NNUE_V9
    return (row < PSQT_DIMS) ? model->base_weights[row][column]
                             : (int16_t)((int32_t)model->pair_weights[row - PSQT_DIMS][column] * 4);
#else
    return (int16_t)model->feature_weights[row][column];
#endif
}

static int decode_payload(MakhosNnueScalar *model, const uint8_t *payload) {
    size_t offset = 0U;
#if MAKHOS_NNUE_V9
    for (size_t row = 0; row < PSQT_DIMS; ++row) {
        for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
            model->base_weights[row][column] = read_le_i16(payload + offset);
            offset += 2U;
        }
    }
    for (size_t row = 0; row < INPUT_DIMENSIONS - PSQT_DIMS; ++row) {
        for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
            model->pair_weights[row][column] = (int8_t)payload[offset++];
        }
    }
#else
    for (size_t row = 0; row < INPUT_DIMENSIONS; ++row) {
        for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
            model->feature_weights[row][column] = read_le_i16(payload + offset);
            offset += 2U;
        }
    }
#endif
    for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
        model->feature_bias[column] = read_le_i16(payload + offset);
        offset += 2U;
    }
#if MAKHOS_NNUE_U2
    for (size_t b = 0; b < OUTPUT_BUCKETS; ++b) {
        for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
            for (size_t column = 0; column < HIDDEN_INPUT_WIDTH; ++column) {
                model->hidden_weights[b][row][column] = (int8_t)payload[offset++];
            }
        }
        for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
            model->hidden_bias[b][row] = read_le_i32(payload + offset);
            offset += 4U;
        }
#if MAKHOS_NNUE_V5
        for (size_t row = 0; row < HIDDEN2_WIDTH; ++row) {
            for (size_t column = 0; column < HIDDEN1_DUAL_WIDTH; ++column) {
                model->l2_weights[b][row][column] = (int8_t)payload[offset++];
            }
        }
        for (size_t row = 0; row < HIDDEN2_WIDTH; ++row) {
            model->l2_bias[b][row] = read_le_i32(payload + offset);
            offset += 4U;
        }
#endif
        for (size_t column = 0; column < OUTPUT_INPUT_WIDTH; ++column) {
            model->output_weights[b][column] = (int8_t)payload[offset++];
        }
        model->output_bias[b] = read_le_i32(payload + offset);
        offset += 4U;
    }
    for (size_t row = 0; row < PSQT_DIMS; ++row) {
        for (size_t b = 0; b < OUTPUT_BUCKETS; ++b) {
            model->psqt_weights[row][b] = read_le_i32(payload + offset);
            offset += 4U;
        }
    }
#else
    for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
        for (size_t column = 0; column < HIDDEN_INPUT_WIDTH; ++column) {
            model->hidden_weights[row][column] = (int8_t)payload[offset++];
        }
    }
    for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
        model->hidden_bias[row] = read_le_i32(payload + offset);
        offset += 4U;
    }
    for (size_t column = 0; column < HIDDEN_WIDTH; ++column) {
        model->output_weights[column] = (int8_t)payload[offset++];
    }
    model->output_bias = read_le_i32(payload + offset);
    offset += 4U;
#endif
    if (offset != PAYLOAD_BYTES) {
        set_error("quantized model payload layout differs");
        return 0;
    }
    return 1;
}

static int64_t absolute_i32(int32_t value) {
    return value < 0 ? -(int64_t)value : (int64_t)value;
}

static int validate_model_bounds(const MakhosNnueScalar *model) {
    for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
#if MAKHOS_NNUE_U3
        int64_t max_base = 0;
        for (size_t row = 0; row < 137U; ++row) {
            int64_t weight = absolute_i32(nnue_ft_weight_i16(model, row, column));
            if (weight > max_base) {
                max_base = weight;
            }
        }
        int64_t max_pair = 0;
        for (size_t row = 137U; row < INPUT_DIMENSIONS; ++row) {
            int64_t weight = absolute_i32(nnue_ft_weight_i16(model, row, column));
            if (weight > max_pair) {
                max_pair = weight;
            }
        }
        int64_t bound = absolute_i32(model->feature_bias[column]) + 17 * max_base + 24 * max_pair;
#else
        int64_t maximum_weight = 0;
        for (size_t row = 0; row < INPUT_DIMENSIONS; ++row) {
            int64_t weight = absolute_i32(model->feature_weights[row][column]);
            if (weight > maximum_weight) {
                maximum_weight = weight;
            }
        }
        int64_t bound =
            absolute_i32(model->feature_bias[column]) + MAX_ACTIVE_FEATURES * maximum_weight;
#endif
        if (bound > INT16_MAX) {
            set_error("quantized model feature accumulator bound is unsafe");
            return 0;
        }
    }
#if MAKHOS_NNUE_U2
    for (size_t b = 0; b < OUTPUT_BUCKETS; ++b) {
        for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
            int64_t weight_sum = 0;
            for (size_t column = 0; column < HIDDEN_INPUT_WIDTH; ++column) {
                weight_sum += absolute_i32(model->hidden_weights[b][row][column]);
            }
            int64_t bound =
                absolute_i32(model->hidden_bias[b][row]) + ACTIVATION_SCALE * weight_sum;
            if (bound > INT32_MAX) {
                set_error("quantized model hidden dense bound is unsafe");
                return 0;
            }
        }
#if MAKHOS_NNUE_V5
        for (size_t row = 0; row < HIDDEN2_WIDTH; ++row) {
            int64_t l2_weight_sum = 0;
            for (size_t column = 0; column < HIDDEN1_DUAL_WIDTH; ++column) {
                l2_weight_sum += absolute_i32(model->l2_weights[b][row][column]);
            }
            int64_t l2_bound =
                absolute_i32(model->l2_bias[b][row]) + ACTIVATION_SCALE * l2_weight_sum;
            if (l2_bound > INT32_MAX) {
                set_error("quantized model l2 dense bound is unsafe");
                return 0;
            }
        }
#endif
        int64_t output_weight_sum = 0;
        for (size_t column = 0; column < OUTPUT_INPUT_WIDTH; ++column) {
            output_weight_sum += absolute_i32(model->output_weights[b][column]);
        }
        int64_t output_bound =
            absolute_i32(model->output_bias[b]) + ACTIVATION_SCALE * output_weight_sum;
#if MAKHOS_NNUE_U3
        int64_t max_base_psqt = 0;
        for (size_t row = 0; row < 137U && row < PSQT_DIMS; ++row) {
            int64_t v = absolute_i32(model->psqt_weights[row][b]);
            if (v > max_base_psqt) max_base_psqt = v;
        }
        int64_t max_pair_psqt = 0;
        for (size_t row = 137U; row < PSQT_DIMS; ++row) {
            int64_t v = absolute_i32(model->psqt_weights[row][b]);
            if (v > max_pair_psqt) max_pair_psqt = v;
        }
        int64_t psqt_bound = 17 * max_base_psqt + 24 * max_pair_psqt;
#else
        int64_t max_psqt = 0;
        for (size_t row = 0; row < PSQT_DIMS; ++row) {
            int64_t v = absolute_i32(model->psqt_weights[row][b]);
            if (v > max_psqt) max_psqt = v;
        }
        int64_t psqt_bound = MAX_ACTIVE_FEATURES * max_psqt;
#endif
        if (psqt_bound > INT32_MAX / 4 || output_bound + psqt_bound > INT32_MAX) {
            set_error("quantized model psqt/output bound is unsafe");
            return 0;
        }
    }
#else
    for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
        int64_t weight_sum = 0;
        for (size_t column = 0; column < HIDDEN_INPUT_WIDTH; ++column) {
            weight_sum += absolute_i32(model->hidden_weights[row][column]);
        }
        int64_t bound = absolute_i32(model->hidden_bias[row]) + ACTIVATION_SCALE * weight_sum;
        if (bound > INT32_MAX) {
            set_error("quantized model hidden dense bound is unsafe");
            return 0;
        }
    }
    int64_t output_weight_sum = 0;
    for (size_t column = 0; column < HIDDEN_WIDTH; ++column) {
        output_weight_sum += absolute_i32(model->output_weights[column]);
    }
    int64_t output_bound = absolute_i32(model->output_bias) + ACTIVATION_SCALE * output_weight_sum;
    if (output_bound > INT32_MAX) {
        set_error("quantized model output dense bound is unsafe");
        return 0;
    }
#endif
    return 1;
}

static int validate_indices(const uint16_t *indices, uint32_t count) {
    if (indices == NULL || count < 1U || count > MAX_ACTIVE_FEATURES) {
        set_error("active feature count is invalid");
        return 0;
    }
    for (uint32_t index = 0U; index < count; ++index) {
        if (indices[index] >= INPUT_DIMENSIONS) {
            set_error("active feature index is out of range");
            return 0;
        }
        for (uint32_t previous = 0U; previous < index; ++previous) {
            if (indices[previous] == indices[index]) {
                set_error("active feature index is duplicated");
                return 0;
            }
        }
    }
    return 1;
}

#if !MAKHOS_NNUE_U2
static int8_t clipped_activation(int32_t value, int32_t input_scale) {
    if (value <= 0) {
        return 0;
    }
    if (value >= input_scale) {
        return ACTIVATION_SCALE;
    }
    return (int8_t)(((int64_t)value * ACTIVATION_SCALE + input_scale / 2) / input_scale);
}
#endif

#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_U3
static inline uint32_t u3_count_pieces(const uint16_t *indices, uint32_t count) {
    uint32_t pieces = 0U;
    for (uint32_t i = 0U; i < count; ++i) {
        if (indices[i] < 128U) ++pieces;
    }
    return pieces;
}
#endif

#if MAKHOS_NNUE_V4
static inline uint32_t v4_count_kings(const uint16_t *indices, uint32_t count) {
    uint32_t kings = 0U;
    for (uint32_t i = 0U; i < count; ++i) {
        if (indices[i] < 128U && ((indices[i] >> 5U) & 1U) != 0U) ++kings;
    }
    return kings;
}

static inline size_t v4_piece_king_bucket(uint32_t piece_count, int has_kings) {
#if MAKHOS_NNUE_BUCKETS == 12
    if (piece_count <= 6U) return 0U;
    if (piece_count == 7U) return 1U;
    if (piece_count <= 9U) return has_kings ? 3U : 2U;
    if (piece_count == 10U) return has_kings ? 5U : 4U;
    if (piece_count == 11U) return has_kings ? 7U : 6U;
    if (piece_count == 12U) return has_kings ? 7U : 8U;
    if (piece_count == 13U) return 9U;
    if (piece_count == 14U) return 10U;
    return 11U;
#else
    if (piece_count <= 6U) return 0U;
    if (piece_count == 7U) return 1U;
    if (piece_count <= 9U) return has_kings ? 3U : 2U;
    if (piece_count <= 12U) return has_kings ? 5U : 4U;
    if (piece_count <= 14U) return 6U;
    return 7U;
#endif
}

static inline int8_t u4_screlu_from_crelu(int8_t c) {
    const int32_t v = (int32_t)c;
    return (int8_t)((v * v + 64) >> 7);
}
#endif

static inline size_t u2_piece_bucket(uint32_t piece_count) {
#if MAKHOS_NNUE_BUCKETS == 1
    (void)piece_count;
    return 0U;
#elif MAKHOS_NNUE_BUCKETS == 2
    return piece_count <= 7U ? 0U : 1U;
#elif MAKHOS_NNUE_BUCKETS == 5
    if (piece_count <= 6U) return 0U;
    if (piece_count <= 8U) return 1U;
    if (piece_count <= 10U) return 2U;
    if (piece_count <= 12U) return 3U;
    return 4U;
#elif MAKHOS_NNUE_BUCKETS == 8
    if (piece_count <= 6U) return 0U;
    if (piece_count == 7U) return 1U;
    if (piece_count <= 9U) return 2U;
    if (piece_count <= 12U) return 4U;
    if (piece_count <= 14U) return 6U;
    return 7U;
#elif MAKHOS_NNUE_BUCKETS == 12
    if (piece_count <= 6U) return 0U;
    if (piece_count == 7U) return 1U;
    if (piece_count <= 9U) return 2U;
    if (piece_count == 10U) return 4U;
    if (piece_count == 11U) return 6U;
    if (piece_count == 12U) return 8U;
    if (piece_count == 13U) return 9U;
    if (piece_count == 14U) return 10U;
    return 11U;
#else
#error "Unsupported MAKHOS_NNUE_BUCKETS"
#endif
}

static int32_t u2_clamp_i32(int32_t v, int32_t lo, int32_t hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static int8_t u2_pairwise_act(int16_t a_raw, int16_t b_raw) {
    int32_t a = u2_clamp_i32(a_raw, 0, FEATURE_SCALE - 1);
    int32_t b = u2_clamp_i32(b_raw, 0, FEATURE_SCALE - 1);
    int32_t p = (a * b + 1024) >> 11;
    return (int8_t)(p > 127 ? 127 : p);
}

/* Linear Q128 clipped ReLU: (clamp(sum, 0, 16319) + 64) >> 7 (not squared ReLU). */
static int8_t u2_crelu_l1(int32_t sum) {
    int32_t c = u2_clamp_i32(sum, 0, ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE - 65);
    return (int8_t)((c + 64) >> 7);
}
#endif

static int refresh_accumulator(const MakhosNnueScalar *model, const uint16_t *indices,
                               uint32_t count, int8_t *output) {
#if MAKHOS_NNUE_U2
    int16_t raw[FEATURE_WIDTH];
    for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
        int32_t sum = model->feature_bias[column];
        for (uint32_t index = 0U; index < count; ++index) {
            sum += nnue_ft_weight_i16(model, indices[index], column);
        }
        if (sum < INT16_MIN || sum > INT16_MAX) {
            set_error("feature accumulator overflow");
            return 0;
        }
        raw[column] = (int16_t)sum;
    }
    for (size_t column = 0; column < PAIR_WIDTH; ++column) {
        output[column] = u2_pairwise_act(raw[column], raw[column + PAIR_WIDTH]);
    }
    return 1;
#else
    for (size_t column = 0; column < FEATURE_WIDTH; ++column) {
        int32_t sum = model->feature_bias[column];
        for (uint32_t index = 0U; index < count; ++index) {
            sum += model->feature_weights[indices[index]][column];
        }
        if (sum < INT16_MIN || sum > INT16_MAX) {
            set_error("feature accumulator overflow");
            return 0;
        }
        output[column] = clipped_activation(sum, FEATURE_SCALE);
    }
    return 1;
#endif
}

MAKHOS_API const char *makhos_nnue_scalar_last_error(void) {
    return last_error;
}

MAKHOS_API size_t makhos_nnue_scalar_model_bytes(void) {
    return sizeof(MakhosNnueScalar);
}

/* Caller retains the immutable input. No references survive decoding. */
MAKHOS_API void *makhos_nnue_scalar_load_memory(const uint8_t *encoded, size_t length,
                                                const uint8_t expected_source_model_sha256[32]) {
    last_error[0] = '\0';
    if (encoded == NULL) {
        set_error("quantized model buffer is null");
        return NULL;
    }
    if (!validate_header(encoded, length, expected_source_model_sha256)) {
        return NULL;
    }
    MakhosNnueScalar *model = (MakhosNnueScalar *)malloc(sizeof(*model));
    if (model == NULL) {
        set_error("native scalar model allocation failed");
        return NULL;
    }
    if (!decode_payload(model, encoded + HEADER_BYTES) || !validate_model_bounds(model)) {
        memset(model, 0, sizeof(*model));
        free(model);
        return NULL;
    }
    return model;
}

MAKHOS_API void *makhos_nnue_scalar_load(const char *path,
                                         const uint8_t expected_source_model_sha256[32]) {
    last_error[0] = '\0';
    if (path == NULL) {
        set_error("quantized model path is null");
        return NULL;
    }
    uint8_t *encoded = NULL;
    size_t length = 0U;
    if (!read_file(path, &encoded, &length)) {
        return NULL;
    }
    void *model = makhos_nnue_scalar_load_memory(encoded, length, expected_source_model_sha256);
    free(encoded);
    return model;
}

MAKHOS_API void makhos_nnue_scalar_free(void *opaque_model) {
    if (opaque_model != NULL) {
        memset(opaque_model, 0, sizeof(MakhosNnueScalar));
        free(opaque_model);
    }
}

MAKHOS_API int makhos_nnue_scalar_eval(const void *opaque_model,
                                       const uint16_t *side_to_move_indices,
                                       uint32_t side_to_move_count,
                                       const uint16_t *opponent_indices, uint32_t opponent_count,
                                       int32_t *output_sum) {
    last_error[0] = '\0';
    if (opaque_model == NULL || output_sum == NULL) {
        set_error("native scalar eval argument is null");
        return 0;
    }
    if (!validate_indices(side_to_move_indices, side_to_move_count) ||
        !validate_indices(opponent_indices, opponent_count)) {
        return 0;
    }
    const MakhosNnueScalar *model = (const MakhosNnueScalar *)opaque_model;
#if MAKHOS_NNUE_U2
#if MAKHOS_NNUE_V4
    const size_t bucket =
        v4_piece_king_bucket(u3_count_pieces(side_to_move_indices, side_to_move_count),
                             v4_count_kings(side_to_move_indices, side_to_move_count) != 0U);
#elif MAKHOS_NNUE_U3
    const size_t bucket =
        u2_piece_bucket(u3_count_pieces(side_to_move_indices, side_to_move_count));
#else
    const size_t bucket = u2_piece_bucket(side_to_move_count - 1U);
#endif
    int8_t features[HIDDEN_INPUT_WIDTH];
    if (!refresh_accumulator(model, side_to_move_indices, side_to_move_count, features) ||
        !refresh_accumulator(model, opponent_indices, opponent_count, features + PAIR_WIDTH)) {
        return 0;
    }
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
        int64_t sum = model->hidden_bias[bucket][row];
        for (size_t column = 0; column < HIDDEN_INPUT_WIDTH; ++column) {
            sum += (int32_t)model->hidden_weights[bucket][row][column] * features[column];
        }
        if (sum < INT32_MIN || sum > INT32_MAX) {
            set_error("hidden dense sum overflow");
            return 0;
        }
        hidden[row] = u2_crelu_l1((int32_t)sum);
    }
    int64_t sum = model->output_bias[bucket];
#if MAKHOS_NNUE_V5
    int8_t h1_dual[HIDDEN1_DUAL_WIDTH];
    for (size_t column = 0; column < HIDDEN_WIDTH; ++column) {
        h1_dual[column] = hidden[column];
        h1_dual[HIDDEN_WIDTH + column] = u4_screlu_from_crelu(hidden[column]);
    }
    int8_t h2[HIDDEN2_WIDTH];
    for (size_t row = 0; row < HIDDEN2_WIDTH; ++row) {
        int64_t l2_sum = model->l2_bias[bucket][row];
        for (size_t column = 0; column < HIDDEN1_DUAL_WIDTH; ++column) {
            l2_sum += (int32_t)model->l2_weights[bucket][row][column] * h1_dual[column];
        }
        if (l2_sum < INT32_MIN || l2_sum > INT32_MAX) {
            set_error("l2 dense sum overflow");
            return 0;
        }
        h2[row] = u2_crelu_l1((int32_t)l2_sum);
    }
    for (size_t column = 0; column < HIDDEN2_WIDTH; ++column) {
        sum += (int32_t)model->output_weights[bucket][column] * h2[column];
    }
    for (size_t column = 0; column < HIDDEN1_DUAL_WIDTH; ++column) {
        sum += (int32_t)model->output_weights[bucket][HIDDEN2_WIDTH + column] * h1_dual[column];
    }
#else
    for (size_t column = 0; column < HIDDEN_WIDTH; ++column) {
        sum += (int32_t)model->output_weights[bucket][column] * hidden[column];
#if MAKHOS_NNUE_V4
        sum += (int32_t)model->output_weights[bucket][HIDDEN_WIDTH + column] *
               u4_screlu_from_crelu(hidden[column]);
#endif
    }
#endif
    int64_t psqt_stm = 0;
    for (uint32_t index = 0U; index < side_to_move_count; ++index) {
        if (side_to_move_indices[index] < PSQT_DIMS) {
            psqt_stm += model->psqt_weights[side_to_move_indices[index]][bucket];
        }
    }
    int64_t psqt_opp = 0;
    for (uint32_t index = 0U; index < opponent_count; ++index) {
        if (opponent_indices[index] < PSQT_DIMS) {
            psqt_opp += model->psqt_weights[opponent_indices[index]][bucket];
        }
    }
    sum += (psqt_stm - psqt_opp) / 2;
    if (sum < INT32_MIN || sum > INT32_MAX) {
        set_error("output dense sum overflow");
        return 0;
    }
    *output_sum = (int32_t)sum;
    return 1;
#else
    int8_t features[FEATURE_WIDTH * 2U];
    if (!refresh_accumulator(model, side_to_move_indices, side_to_move_count, features) ||
        !refresh_accumulator(model, opponent_indices, opponent_count, features + FEATURE_WIDTH)) {
        return 0;
    }
    int8_t hidden[HIDDEN_WIDTH];
    for (size_t row = 0; row < HIDDEN_WIDTH; ++row) {
        int64_t sum = model->hidden_bias[row];
        for (size_t column = 0; column < FEATURE_WIDTH * 2U; ++column) {
            sum += (int32_t)model->hidden_weights[row][column] * features[column];
        }
        if (sum < INT32_MIN || sum > INT32_MAX) {
            set_error("hidden dense sum overflow");
            return 0;
        }
        hidden[row] = clipped_activation((int32_t)sum, ACTIVATION_SCALE * HIDDEN_WEIGHT_SCALE);
    }
    int64_t sum = model->output_bias;
    for (size_t column = 0; column < HIDDEN_WIDTH; ++column) {
        sum += (int32_t)model->output_weights[column] * hidden[column];
    }
    if (sum < INT32_MIN || sum > INT32_MAX) {
        set_error("output dense sum overflow");
        return 0;
    }
    *output_sum = (int32_t)sum;
    return 1;
#endif
}
