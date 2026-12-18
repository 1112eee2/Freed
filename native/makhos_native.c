#define _CRT_SECURE_NO_WARNINGS
#if !defined(_WIN32)
#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#endif
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if !defined(_WIN32)
#include <sys/types.h>
#endif

/*
 * Tablebase/checkpoint programs include this file with MAKHOS_NO_MAIN.  Keep
 * their durable replacement helper here so every native writer has identical
 * same-volume replacement semantics without adding it to the small standalone
 * move-generator binary.
 */
#if defined(MAKHOS_SPEEDPACK_V3B) && MAKHOS_SPEEDPACK_V3B
#if !defined(MAKHOS_SPEEDPACK_V3) || !MAKHOS_SPEEDPACK_V3
#undef MAKHOS_SPEEDPACK_V3
#define MAKHOS_SPEEDPACK_V3 1
#endif
#endif
#if defined(_WIN32)
#if (defined(MAKHOS_TT_CLUSTER16) && MAKHOS_TT_CLUSTER16) || (defined(MAKHOS_SPEEDPACK_V3) && MAKHOS_SPEEDPACK_V3) || (defined(MAKHOS_PERSISTENT_SMP_POOL) && MAKHOS_PERSISTENT_SMP_POOL)
#include <malloc.h>
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#if defined(MAKHOS_SPEEDPACK_V3) && MAKHOS_SPEEDPACK_V3
#include <sys/mman.h>
#endif
#if defined(MAKHOS_NO_MAIN)
#include <fcntl.h>
#include <unistd.h>
#endif
#endif

#include "makhos_types.h"
#include "makhos_format.h"
#include "makhos_os_sync.h"

#ifndef MAKHOS_NNUE_SEARCH_CANDIDATE
#define MAKHOS_NNUE_SEARCH_CANDIDATE 0
#endif
#ifndef MAKHOS_NNUE_PARITY_GUARD
#define MAKHOS_NNUE_PARITY_GUARD 0
#endif
#ifndef MAKHOS_NNUE_MODEL_V2B
#define MAKHOS_NNUE_MODEL_V2B 0
#endif

#if MAKHOS_NNUE_SEARCH_CANDIDATE && !defined(MAKHOS_NNUE_RUNTIME_INCLUDED)
#error "NNUE search candidate must be built through makhos_native_nnue.c"
#endif

#if MAKHOS_NNUE_SEARCH_CANDIDATE
static MakhosNnueIncrementalModel *native_nnue_model = NULL;
static MakhosOsMutex native_nnue_model_lock = MAKHOS_OS_MUTEX_INIT;
static _Atomic(MakhosNnueIncrementalModel *) native_nnue_model_published = NULL;
/* The KEEP v1 model by default; MAKHOS_NNUE_MODEL_V2B=1 pins the NNUE V2 (v2b,
 * seed 20290001) model instead.  Each DLL loads only the model it pins.  Any
 * other model is pinned by a header passed with -include (written by
 * tools/nnue2/model_pin.py): it defines MAKHOS_NNUE_MODEL_PINNED and the four
 * pin values below.  Without it nothing here changes. */
#if defined(MAKHOS_NNUE_MODEL_PINNED) && MAKHOS_NNUE_MODEL_V2B
#error "pin one model: a model pin header or MAKHOS_NNUE_MODEL_V2B, not both"
#endif
#if defined(MAKHOS_NNUE_MODEL_PINNED)
static const uint8_t native_nnue_source_model_sha256[32] =
    MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256;
static const uint8_t native_nnue_binary_sha256[32] = MAKHOS_NNUE_PIN_MODEL_SHA256;
#define MAKHOS_NNUE_MODEL_SHA256_TEXT MAKHOS_NNUE_PIN_MODEL_SHA256_TEXT
#define MAKHOS_NNUE_SOURCE_MODEL_SHA256_TEXT MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256_TEXT
#elif MAKHOS_NNUE_MODEL_V2B
static const uint8_t native_nnue_source_model_sha256[32] = {
    0x69, 0xb0, 0x83, 0xda, 0xaf, 0xab, 0x86, 0x56,
    0xaa, 0xe7, 0x66, 0xbe, 0x26, 0x30, 0xb8, 0x96,
    0xb0, 0x39, 0x8b, 0x5b, 0x2c, 0x1f, 0x58, 0x90,
    0xce, 0xb9, 0xb0, 0x6d, 0x33, 0xa4, 0x79, 0x50
};
static const uint8_t native_nnue_binary_sha256[32] = {
    0xbc, 0x2b, 0x36, 0xcf, 0x5f, 0xb0, 0x49, 0x42,
    0xcc, 0x63, 0xce, 0x5d, 0x0c, 0x2e, 0x95, 0xfa,
    0x18, 0xfc, 0xe2, 0xca, 0xdf, 0x88, 0x55, 0x89,
    0x20, 0x90, 0x1c, 0x5d, 0xc6, 0x5a, 0x0d, 0x42
};
#define MAKHOS_NNUE_MODEL_SHA256_TEXT "BC2B36CF5FB04942CC63CE5D0C2E95FA18FCE2CADF88558920901C5DC65A0D42"
#define MAKHOS_NNUE_SOURCE_MODEL_SHA256_TEXT "69B083DAAFAB8656AAE766BE2630B896B0398B5B2C1F5890CEB9B06D33A47950"
#else
static const uint8_t native_nnue_source_model_sha256[32] = {
    0x5f, 0xd8, 0x7a, 0xbd, 0x2f, 0x9c, 0xaa, 0xc8,
    0x10, 0x45, 0xa5, 0x8a, 0xea, 0x42, 0x04, 0x45,
    0xb9, 0x0c, 0xac, 0x9a, 0x70, 0xd5, 0xff, 0xbd,
    0xfc, 0x56, 0x94, 0xba, 0x13, 0x38, 0xca, 0x4e
};
static const uint8_t native_nnue_binary_sha256[32] = {
    0x07, 0xb9, 0xab, 0x0f, 0x83, 0xe2, 0x53, 0xcb,
    0x74, 0xb2, 0xac, 0xd2, 0xbd, 0x52, 0x91, 0xf5,
    0xf9, 0x1e, 0xb0, 0x86, 0xe0, 0x42, 0x79, 0x0f,
    0x33, 0xea, 0x0a, 0x8c, 0x09, 0x14, 0x16, 0x4c
};
#define MAKHOS_NNUE_MODEL_SHA256_TEXT "07B9AB0F83E253CB74B2ACD2BD5291F5F91EB086E042790F33EA0A8C0914164C"
#define MAKHOS_NNUE_SOURCE_MODEL_SHA256_TEXT "5FD87ABD2F9CAAC81045A58AEA420445B90CAC9A70D5FFBDFC5694BA1338CA4E"
#endif
#endif

#if defined(MAKHOS_NO_MAIN)
/*
 * Flush a closed stdio temporary file, then replace the destination without
 * first unlinking it.  A failed replacement therefore leaves the previous
 * checkpoint usable and the caller can remove only the temporary file.
 */
static bool makhos_replace_file_atomically(
    const char *temporary_path,
    const char *destination_path
) {
#if defined(_WIN32)
    HANDLE temporary = CreateFileA(
        temporary_path,
        GENERIC_WRITE,
        FILE_SHARE_READ,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (temporary == INVALID_HANDLE_VALUE) {
        return false;
    }
    BOOL flushed = FlushFileBuffers(temporary);
    BOOL closed = CloseHandle(temporary);
    if (!flushed || !closed) {
        return false;
    }
    return MoveFileExA(
        temporary_path,
        destination_path,
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
    ) != 0;
#else
    int temporary = open(temporary_path, O_RDONLY);
    if (temporary < 0) {
        return false;
    }
    bool durable = fsync(temporary) == 0;
    if (close(temporary) != 0) {
        durable = false;
    }
    if (!durable || rename(temporary_path, destination_path) != 0) {
        return false;
    }

    /* The rename is already atomic.  Persist its directory entry if the host
       supports directory fsync; failure here is intentionally best-effort. */
    size_t length = strlen(destination_path);
    char *directory = malloc(length + 2);
    if (directory != NULL) {
        const char *slash = strrchr(destination_path, '/');
        if (slash == NULL) {
            memcpy(directory, ".", 2);
        } else if (slash == destination_path) {
            memcpy(directory, "/", 2);
        } else {
            size_t directory_length = (size_t)(slash - destination_path);
            memcpy(directory, destination_path, directory_length);
            directory[directory_length] = '\0';
        }
        int flags = O_RDONLY;
#if defined(O_DIRECTORY)
        flags |= O_DIRECTORY;
#endif
        int directory_fd = open(directory, flags);
        if (directory_fd >= 0) {
            (void)fsync(directory_fd);
            (void)close(directory_fd);
        }
        free(directory);
    }
    return true;
#endif
}
#endif


static Position move_and_capture(
    Position position,
    uint8_t player,
    int from,
    int landing,
    int captured,
    bool king,
    bool promotes
) {
    uint32_t from_bit = bit_at(from);
    uint32_t landing_bit = bit_at(landing);
    uint32_t captured_bit = bit_at(captured);
    if (player == RED) {
        position.red = (position.red & ~from_bit) | landing_bit;
        position.black &= ~captured_bit;
    } else {
        position.black = (position.black & ~from_bit) | landing_bit;
        position.red &= ~captured_bit;
    }
    position.kings &= ~(from_bit | captured_bit);
    if (king || promotes) {
        position.kings |= landing_bit;
    }
    position.reversible_plies = 0;
    return position;
}

static Position quiet_move(
    Position position,
    uint8_t player,
    int from,
    int landing,
    bool king,
    bool promotes
) {
    uint32_t from_bit = bit_at(from);
    uint32_t landing_bit = bit_at(landing);
    if (player == RED) {
        position.red = (position.red & ~from_bit) | landing_bit;
    } else {
        position.black = (position.black & ~from_bit) | landing_bit;
    }
    position.kings &= ~from_bit;
    if (king || promotes) {
        position.kings |= landing_bit;
    }
    position.reversible_plies = promotes ? 0 : (uint8_t)(position.reversible_plies + 1);
    position.turn = other(player);
    return position;
}

#if defined(__clang__) || defined(__GNUC__)
#define MAKHOS_MOVEGEN_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define MAKHOS_MOVEGEN_UNLIKELY(x) (x)
#endif

static bool append_move(MoveList *list, const Move *move, Position terminal_position) {
    if (MAKHOS_MOVEGEN_UNLIKELY(list->count >= MAX_MOVES)) {
        return false;
    }
    Move stored = *move;
    stored.next = terminal_position;
    stored.next.turn = other(terminal_position.turn);
    list->moves[list->count++] = stored;
    return true;
}

#if MAKHOS_QSEARCH_CAPTURE_ONLY
/* Experimental fast geometry for qsearch only. The normal generator uses
 * reference_capture_recursive below. */
static void qsearch_capture_recursive(
    Position position,
    int square,
    bool king,
    Move partial,
    MoveList *output,
    bool *overflow
) {
#if MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY
    static const int8_t captured_steps[4][32] = {
        {-1, -1, -1, -1, -1, 0, 1, 2, 4, 5, 6, 7, -1, 8, 9, 10, 12, 13, 14, 15, -1, 16, 17, 18, 20, 21, 22, 23, -1, 24, 25, 26},
        {-1, -1, -1, -1, 0, 1, 2, 3, 5, 6, 7, -1, 8, 9, 10, 11, 13, 14, 15, -1, 16, 17, 18, 19, 21, 22, 23, -1, 24, 25, 26, 27},
        {4, 5, 6, 7, -1, 8, 9, 10, 12, 13, 14, 15, -1, 16, 17, 18, 20, 21, 22, 23, -1, 24, 25, 26, 28, 29, 30, 31, -1, -1, -1, -1},
        {5, 6, 7, -1, 8, 9, 10, 11, 13, 14, 15, -1, 16, 17, 18, 19, 21, 22, 23, -1, 24, 25, 26, 27, 29, 30, 31, -1, -1, -1, -1, -1}
    };
    static const int8_t landing_steps[4][32] = {
        {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, -1, 4, 5, 6, -1, 8, 9, 10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22},
        {-1, -1, -1, -1, -1, -1, -1, -1, 1, 2, 3, -1, 5, 6, 7, -1, 9, 10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1},
        {-1, 8, 9, 10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22, -1, 24, 25, 26, -1, 28, 29, 30, -1, -1, -1, -1, -1, -1, -1, -1},
        {9, 10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1, 25, 26, 27, -1, 29, 30, 31, -1, -1, -1, -1, -1, -1, -1, -1, -1}
    };
#endif
#if MAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY
    static const int8_t king_rays[4][32][7] = {
        {
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            { 0, -1, -1, -1, -1, -1, -1},
            { 1, -1, -1, -1, -1, -1, -1},
            { 2, -1, -1, -1, -1, -1, -1},
            { 4, -1, -1, -1, -1, -1, -1},
            { 5,  0, -1, -1, -1, -1, -1},
            { 6,  1, -1, -1, -1, -1, -1},
            { 7,  2, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            { 8,  4, -1, -1, -1, -1, -1},
            { 9,  5,  0, -1, -1, -1, -1},
            {10,  6,  1, -1, -1, -1, -1},
            {12, -1, -1, -1, -1, -1, -1},
            {13,  8,  4, -1, -1, -1, -1},
            {14,  9,  5,  0, -1, -1, -1},
            {15, 10,  6,  1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {16, 12, -1, -1, -1, -1, -1},
            {17, 13,  8,  4, -1, -1, -1},
            {18, 14,  9,  5,  0, -1, -1},
            {20, -1, -1, -1, -1, -1, -1},
            {21, 16, 12, -1, -1, -1, -1},
            {22, 17, 13,  8,  4, -1, -1},
            {23, 18, 14,  9,  5,  0, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {24, 20, -1, -1, -1, -1, -1},
            {25, 21, 16, 12, -1, -1, -1},
            {26, 22, 17, 13,  8,  4, -1}
        },
        {
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            { 0, -1, -1, -1, -1, -1, -1},
            { 1, -1, -1, -1, -1, -1, -1},
            { 2, -1, -1, -1, -1, -1, -1},
            { 3, -1, -1, -1, -1, -1, -1},
            { 5,  1, -1, -1, -1, -1, -1},
            { 6,  2, -1, -1, -1, -1, -1},
            { 7,  3, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            { 8,  5,  1, -1, -1, -1, -1},
            { 9,  6,  2, -1, -1, -1, -1},
            {10,  7,  3, -1, -1, -1, -1},
            {11, -1, -1, -1, -1, -1, -1},
            {13,  9,  6,  2, -1, -1, -1},
            {14, 10,  7,  3, -1, -1, -1},
            {15, 11, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {16, 13,  9,  6,  2, -1, -1},
            {17, 14, 10,  7,  3, -1, -1},
            {18, 15, 11, -1, -1, -1, -1},
            {19, -1, -1, -1, -1, -1, -1},
            {21, 17, 14, 10,  7,  3, -1},
            {22, 18, 15, 11, -1, -1, -1},
            {23, 19, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {24, 21, 17, 14, 10,  7,  3},
            {25, 22, 18, 15, 11, -1, -1},
            {26, 23, 19, -1, -1, -1, -1},
            {27, -1, -1, -1, -1, -1, -1}
        },
        {
            { 4, -1, -1, -1, -1, -1, -1},
            { 5,  8, 12, -1, -1, -1, -1},
            { 6,  9, 13, 16, 20, -1, -1},
            { 7, 10, 14, 17, 21, 24, 28},
            {-1, -1, -1, -1, -1, -1, -1},
            { 8, 12, -1, -1, -1, -1, -1},
            { 9, 13, 16, 20, -1, -1, -1},
            {10, 14, 17, 21, 24, 28, -1},
            {12, -1, -1, -1, -1, -1, -1},
            {13, 16, 20, -1, -1, -1, -1},
            {14, 17, 21, 24, 28, -1, -1},
            {15, 18, 22, 25, 29, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {16, 20, -1, -1, -1, -1, -1},
            {17, 21, 24, 28, -1, -1, -1},
            {18, 22, 25, 29, -1, -1, -1},
            {20, -1, -1, -1, -1, -1, -1},
            {21, 24, 28, -1, -1, -1, -1},
            {22, 25, 29, -1, -1, -1, -1},
            {23, 26, 30, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {24, 28, -1, -1, -1, -1, -1},
            {25, 29, -1, -1, -1, -1, -1},
            {26, 30, -1, -1, -1, -1, -1},
            {28, -1, -1, -1, -1, -1, -1},
            {29, -1, -1, -1, -1, -1, -1},
            {30, -1, -1, -1, -1, -1, -1},
            {31, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1}
        },
        {
            { 5,  9, 14, 18, 23, 27, -1},
            { 6, 10, 15, 19, -1, -1, -1},
            { 7, 11, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            { 8, 13, 17, 22, 26, 31, -1},
            { 9, 14, 18, 23, 27, -1, -1},
            {10, 15, 19, -1, -1, -1, -1},
            {11, -1, -1, -1, -1, -1, -1},
            {13, 17, 22, 26, 31, -1, -1},
            {14, 18, 23, 27, -1, -1, -1},
            {15, 19, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {16, 21, 25, 30, -1, -1, -1},
            {17, 22, 26, 31, -1, -1, -1},
            {18, 23, 27, -1, -1, -1, -1},
            {19, -1, -1, -1, -1, -1, -1},
            {21, 25, 30, -1, -1, -1, -1},
            {22, 26, 31, -1, -1, -1, -1},
            {23, 27, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {24, 29, -1, -1, -1, -1, -1},
            {25, 30, -1, -1, -1, -1, -1},
            {26, 31, -1, -1, -1, -1, -1},
            {27, -1, -1, -1, -1, -1, -1},
            {29, -1, -1, -1, -1, -1, -1},
            {30, -1, -1, -1, -1, -1, -1},
            {31, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1},
            {-1, -1, -1, -1, -1, -1, -1}
        }
    };
#endif
#if !MAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY || !MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY
    static const int directions[4][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1}
    };
#endif
    bool continued = false;
    uint8_t player = position.turn;
    uint32_t enemy = pieces_for(position, other(player));
#if !MAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY || !MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY
    int row;
    int col;
    index_to_coord(square, &row, &col);
#endif

    int begin = 0;
    int end = 4;
    if (!king) {
        begin = player == RED ? 2 : 0;
        end = player == RED ? 4 : 2;
    }

    for (int direction_index = begin; direction_index < end; ++direction_index) {
#if !MAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY || !MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY
        int dr = directions[direction_index][0];
        int dc = directions[direction_index][1];
#endif
        int captured = -1;
        int landing = -1;

        if (!king) {
#if MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY
            captured = captured_steps[direction_index][square];
            landing = landing_steps[direction_index][square];
#else
            captured = coord_to_index(row + dr, col + dc);
            landing = coord_to_index(row + 2 * dr, col + 2 * dc);
#endif
            if (
                captured < 0 || landing < 0 ||
                (enemy & bit_at(captured)) == 0 ||
                (occupied(position) & bit_at(landing)) != 0
            ) {
                continue;
            }
        } else {
#if MAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY
            for (int ray_step = 0; ray_step < 7; ++ray_step) {
                int target = king_rays[direction_index][square][ray_step];
                if (target < 0) {
                    break;
                }
                uint32_t target_bit = bit_at(target);
                if ((occupied(position) & target_bit) == 0) {
                    continue;
                }
                if ((enemy & target_bit) != 0) {
                    int immediate = ray_step < 6
                        ? king_rays[direction_index][square][ray_step + 1]
                        : -1;
                    if (immediate >= 0 && (occupied(position) & bit_at(immediate)) == 0) {
                        captured = target;
                        landing = immediate; /* Thai king-halt rule. */
                    }
                }
                break;
            }
#endif
#if !MAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY
            int scan_row = row + dr;
            int scan_col = col + dc;
            while (true) {
                int target = coord_to_index(scan_row, scan_col);
                if (target < 0) {
                    break;
                }
                uint32_t target_bit = bit_at(target);
                if ((occupied(position) & target_bit) == 0) {
                    scan_row += dr;
                    scan_col += dc;
                    continue;
                }
                if ((enemy & target_bit) != 0) {
                    int immediate = coord_to_index(scan_row + dr, scan_col + dc);
                    if (immediate >= 0 && (occupied(position) & bit_at(immediate)) == 0) {
                        captured = target;
                        landing = immediate; /* Thai king-halt rule. */
                    }
                }
                break;
            }
#endif
            if (captured < 0) {
                continue;
            }
        }

        continued = true;
        bool promotes = !king && is_promotion_square(player, landing);
        Position next = move_and_capture(
            position, player, square, landing, captured, king, promotes
        );
        Move branch = partial;
        if (MAKHOS_MOVEGEN_UNLIKELY(
            branch.path_len >= MAKHOS_MAX_PATH ||
            branch.capture_count >= MAKHOS_MAX_PATH - 1
        )) {
            *overflow = true;
            return;
        }
        branch.path[branch.path_len++] = (uint8_t)landing;
        branch.captured[branch.capture_count++] = (uint8_t)captured;
        branch.promotes = promotes ? 1 : 0;

        if (promotes) {
            if (MAKHOS_MOVEGEN_UNLIKELY(!append_move(output, &branch, next))) {
                *overflow = true;
                return;
            }
        } else {
            qsearch_capture_recursive(next, landing, king, branch, output, overflow);
            if (MAKHOS_MOVEGEN_UNLIKELY(*overflow)) {
                return;
            }
        }
    }

    if (!continued && partial.capture_count > 0) {
        if (MAKHOS_MOVEGEN_UNLIKELY(!append_move(output, &partial, position))) {
            *overflow = true;
        }
    }
}

/* Quiescence never explores quiet turns; keep its capture path separate from
 * the authoritative full generator used by normal search and the rules tests.
 */
static bool generate_capture_moves(Position position, MoveList *output) {
    output->count = 0;
    uint32_t remaining = pieces_for(position, position.turn);
    bool overflow = false;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        Move partial;
        memset(&partial, 0, sizeof(partial));
        partial.path[0] = (uint8_t)square;
        partial.path_len = 1;
        bool king = (position.kings & bit_at(square)) != 0;
        qsearch_capture_recursive(position, square, king, partial, output, &overflow);
        if (MAKHOS_MOVEGEN_UNLIKELY(overflow)) {
            return false;
        }
    }
    return true;
}
#endif

/* The authoritative full generator deliberately retains the coordinate-based
 * capture recursion. Experimental qsearch geometry stays in
 * qsearch_capture_recursive above and is reached only through
 * generate_capture_moves. */
static void reference_capture_recursive(
    Position position,
    int square,
    bool king,
    Move partial,
    MoveList *output,
    bool *overflow
) {
    static const int directions[4][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1}
    };
    bool continued = false;
    uint8_t player = position.turn;
    uint32_t enemy = pieces_for(position, other(player));
    int row;
    int col;
    index_to_coord(square, &row, &col);

    int begin = 0;
    int end = 4;
    if (!king) {
        begin = player == RED ? 2 : 0;
        end = player == RED ? 4 : 2;
    }

    for (int direction_index = begin; direction_index < end; ++direction_index) {
        int dr = directions[direction_index][0];
        int dc = directions[direction_index][1];
        int captured = -1;
        int landing = -1;

        if (!king) {
            captured = coord_to_index(row + dr, col + dc);
            landing = coord_to_index(row + 2 * dr, col + 2 * dc);
            if (
                captured < 0 || landing < 0 ||
                (enemy & bit_at(captured)) == 0 ||
                (occupied(position) & bit_at(landing)) != 0
            ) {
                continue;
            }
        } else {
            int scan_row = row + dr;
            int scan_col = col + dc;
            while (true) {
                int target = coord_to_index(scan_row, scan_col);
                if (target < 0) {
                    break;
                }
                uint32_t target_bit = bit_at(target);
                if ((occupied(position) & target_bit) == 0) {
                    scan_row += dr;
                    scan_col += dc;
                    continue;
                }
                if ((enemy & target_bit) != 0) {
                    int immediate = coord_to_index(scan_row + dr, scan_col + dc);
                    if (immediate >= 0 && (occupied(position) & bit_at(immediate)) == 0) {
                        captured = target;
                        landing = immediate; /* Thai king-halt rule. */
                    }
                }
                break;
            }
            if (captured < 0) {
                continue;
            }
        }

        continued = true;
        bool promotes = !king && is_promotion_square(player, landing);
        Position next = move_and_capture(
            position, player, square, landing, captured, king, promotes
        );
        Move branch = partial;
        if (MAKHOS_MOVEGEN_UNLIKELY(
            branch.path_len >= MAKHOS_MAX_PATH ||
            branch.capture_count >= MAKHOS_MAX_PATH - 1
        )) {
            *overflow = true;
            return;
        }
        branch.path[branch.path_len++] = (uint8_t)landing;
        branch.captured[branch.capture_count++] = (uint8_t)captured;
        branch.promotes = promotes ? 1 : 0;

        if (promotes) {
            if (MAKHOS_MOVEGEN_UNLIKELY(!append_move(output, &branch, next))) {
                *overflow = true;
                return;
            }
        } else {
            reference_capture_recursive(next, landing, king, branch, output, overflow);
            if (MAKHOS_MOVEGEN_UNLIKELY(*overflow)) {
                return;
            }
        }
    }

    if (!continued && partial.capture_count > 0) {
        if (MAKHOS_MOVEGEN_UNLIKELY(!append_move(output, &partial, position))) {
            *overflow = true;
        }
    }
}

static bool generate_moves_checked(Position position, MoveList *output) {
    static const int directions[4][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1}
    };
    output->count = 0;
    uint32_t own = pieces_for(position, position.turn);
    uint32_t remaining = own;
    bool overflow = false;

    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        Move partial;
        memset(&partial, 0, sizeof(partial));
        partial.path[0] = (uint8_t)square;
        partial.path_len = 1;
        bool king = (position.kings & bit_at(square)) != 0;
        reference_capture_recursive(position, square, king, partial, output, &overflow);
        if (MAKHOS_MOVEGEN_UNLIKELY(overflow)) {
            return false;
        }
    }
    if (output->count > 0) {
        return true;
    }

    remaining = own;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        bool king = (position.kings & bit_at(square)) != 0;
        int row;
        int col;
        index_to_coord(square, &row, &col);
        int begin = 0;
        int end = 4;
        if (!king) {
            begin = position.turn == RED ? 2 : 0;
            end = position.turn == RED ? 4 : 2;
        }
        for (int direction_index = begin; direction_index < end; ++direction_index) {
            int dr = directions[direction_index][0];
            int dc = directions[direction_index][1];
            int scan_row = row + dr;
            int scan_col = col + dc;
            while (true) {
                int landing = coord_to_index(scan_row, scan_col);
                if (landing < 0 || (occupied(position) & bit_at(landing)) != 0) {
                    break;
                }
                bool promotes = !king && is_promotion_square(position.turn, landing);
                Move move;
                memset(&move, 0, sizeof(move));
                move.path[0] = (uint8_t)square;
                move.path[1] = (uint8_t)landing;
                move.path_len = 2;
                move.promotes = promotes ? 1 : 0;
                move.next = quiet_move(
                    position, position.turn, square, landing, king, promotes
                );
                if (MAKHOS_MOVEGEN_UNLIKELY(output->count >= MAX_MOVES)) {
                    return false;
                }
                output->moves[output->count++] = move;
                if (!king) {
                    break;
                }
                scan_row += dr;
                scan_col += dc;
            }
        }
    }
    return true;
}

static void generate_moves(Position position, MoveList *output) {
    (void)generate_moves_checked(position, output);
}

static Position initial_position(void) {
    Position position;
    position.red = UINT32_C(0x000000ff);
    position.black = UINT32_C(0xff000000);
    position.kings = 0;
    position.turn = BLACK;
    position.reversible_plies = 0;
    return position;
}



static int command_moves(const char *position_text) {
    Position position;
    if (!parse_position(position_text, &position)) {
        fprintf(stderr, "invalid position: %s\n", position_text);
        return 1;
    }
    MoveList *moves = calloc(1, sizeof(*moves));
    if (moves == NULL) {
        fprintf(stderr, "unable to allocate move list\n");
        return 2;
    }
    generate_moves(position, moves);
    for (uint32_t move_index = 0; move_index < moves->count; ++move_index) {
        Move *move = &moves->moves[move_index];
        print_move_notation(move);
        putchar('\n');
    }
    free(moves);
    return 0;
}

/*
 * Diagnostic output for cross-language verification.  Each line has six
 * tab-separated fields in a fixed order:
 *
 *   NOTATION  red=XXXXXXXX  black=XXXXXXXX  kings=XXXXXXXX  turn=N  clock=N
 *
 * The hexadecimal bitboards are always eight lowercase digits.  The regular
 * `moves` command deliberately remains unchanged for human-facing callers.
 */
static int command_move_states(const char *position_text, int reversible_plies) {
    Position position;
    if (!parse_position(position_text, &position)) {
        fprintf(stderr, "invalid position: %s\n", position_text);
        return 1;
    }
    position.reversible_plies = (uint8_t)reversible_plies;
    MoveList *moves = calloc(1, sizeof(*moves));
    if (moves == NULL) {
        fprintf(stderr, "unable to allocate move list\n");
        return 2;
    }
    generate_moves(position, moves);
    for (uint32_t move_index = 0; move_index < moves->count; ++move_index) {
        Move *move = &moves->moves[move_index];
        print_move_notation(move);
        printf(
            "\tred=%08" PRIx32
            "\tblack=%08" PRIx32
            "\tkings=%08" PRIx32
            "\tturn=%u\tclock=%u\n",
            move->next.red,
            move->next.black,
            move->next.kings,
            (unsigned)move->next.turn,
            (unsigned)move->next.reversible_plies
        );
    }
    free(moves);
    return 0;
}

static uint64_t perft(Position position, int depth, MoveList *workspace, int ply) {
    if (depth == 0) {
        return UINT64_C(1);
    }
    MoveList *moves = &workspace[ply];
    generate_moves(position, moves);
    if (depth == 1) {
        return moves->count;
    }
    uint64_t leaves = 0;
    for (uint32_t index = 0; index < moves->count; ++index) {
        leaves += perft(moves->moves[index].next, depth - 1, workspace, ply + 1);
    }
    return leaves;
}

static int command_perft(int depth) {
    MoveList *workspace = calloc((size_t)depth + 1, sizeof(*workspace));
    if (workspace == NULL) {
        fprintf(stderr, "unable to allocate perft workspace\n");
        return 2;
    }
    Position start = initial_position();
    for (int current = 1; current <= depth; ++current) {
        uint64_t leaves = perft(start, current, workspace, 0);
        printf("depth %d: %" PRIu64 "\n", current, leaves);
    }
    free(workspace);
    return 0;
}

static int command_position_perft(const char *position_text, int depth) {
    Position position;
    if (!parse_position(position_text, &position)) {
        fprintf(stderr, "invalid position: %s\n", position_text);
        return 1;
    }
    MoveList *workspace = calloc((size_t)depth + 1, sizeof(*workspace));
    if (workspace == NULL) {
        fprintf(stderr, "unable to allocate perft workspace\n");
        return 2;
    }
    uint64_t leaves = perft(position, depth, workspace, 0);
    printf("depth %d: %" PRIu64 "\n", depth, leaves);
    free(workspace);
    return 0;
}

static bool parse_depth(const char *text, int *depth) {
    char *end = NULL;
    long value = strtol(text, &end, 10);
    if (end == text || *end != '\0' || value < 1 || value > 15) {
        return false;
    }
    *depth = (int)value;
    return true;
}

static uint64_t mix64(uint64_t value) {
    value ^= value >> 30;
    value *= UINT64_C(0xbf58476d1ce4e5b9);
    value ^= value >> 27;
    value *= UINT64_C(0x94d049bb133111eb);
    value ^= value >> 31;
    return value;
}

static uint64_t hash_position(Position position) {
    uint64_t hash = mix64(position.red);
    hash ^= mix64((uint64_t)position.black + UINT64_C(0x9e3779b97f4a7c15));
    hash ^= mix64((uint64_t)position.kings + UINT64_C(0x3c6ef372fe94f82a));
    hash ^= mix64(
        ((uint64_t)position.turn << 8) | position.reversible_plies |
        UINT64_C(0xa54ff53a5f1d36f1)
    );
    return hash;
}

static bool same_exact_key(Position left, Position right) {
    return
        left.red == right.red &&
        left.black == right.black &&
        left.kings == right.kings &&
        left.turn == right.turn &&
        left.reversible_plies == right.reversible_plies;
}

static ExactEntry *exact_find_slot(ExactContext *context, Position position) {
    size_t mask = context->capacity - 1;
    size_t index = (size_t)hash_position(position) & mask;
    for (size_t probes = 0; probes < context->capacity; ++probes) {
        ExactEntry *entry = &context->entries[index];
        if (!entry->used || same_exact_key(entry->position, position)) {
            return entry;
        }
        index = (index + 1) & mask;
    }
    return NULL;
}

static bool exact_store(ExactContext *context, Position position, ExactValue value) {
    if (context->count * 10 >= context->capacity * 7) {
        context->failed = true;
        return false;
    }
    ExactEntry *entry = exact_find_slot(context, position);
    if (entry == NULL) {
        context->failed = true;
        return false;
    }
    if (!entry->used) {
        entry->used = 1;
        entry->position = position;
        ++context->count;
    }
    entry->outcome = value.outcome;
    entry->distance = value.distance;
    return true;
}

static bool exact_solve(
    ExactContext *context,
    Position position,
    size_t ply,
    ExactValue *output
) {
    ExactEntry *cached = exact_find_slot(context, position);
    if (cached != NULL && cached->used) {
        output->outcome = cached->outcome;
        output->distance = cached->distance;
        return true;
    }
    if (ply >= context->workspace_depth) {
        context->failed = true;
        return false;
    }
    if (position.reversible_plies >= context->no_progress_plies) {
        ExactValue draw = {OUTCOME_DRAW, 0};
        if (!exact_store(context, position, draw)) {
            return false;
        }
        *output = draw;
        return true;
    }

    MoveList *moves = &context->workspace[ply];
    generate_moves(position, moves);
    if (moves->count == 0) {
        ExactValue loss = {OUTCOME_LOSS, 0};
        if (!exact_store(context, position, loss)) {
            return false;
        }
        *output = loss;
        return true;
    }

    bool has_losing_child = false;
    bool has_drawing_child = false;
    uint16_t shortest_win = UINT16_MAX;
    uint16_t longest_loss = 0;
    for (uint32_t index = 0; index < moves->count; ++index) {
        ExactValue child;
        if (!exact_solve(context, moves->moves[index].next, ply + 1, &child)) {
            return false;
        }
        if (child.outcome == OUTCOME_LOSS) {
            has_losing_child = true;
            if (child.distance < shortest_win) {
                shortest_win = child.distance;
            }
        } else if (child.outcome == OUTCOME_DRAW) {
            has_drawing_child = true;
        } else if (child.distance > longest_loss) {
            longest_loss = child.distance;
        }
    }

    ExactValue value;
    if (has_losing_child) {
        value.outcome = OUTCOME_WIN;
        value.distance = (uint16_t)(shortest_win + 1);
    } else if (has_drawing_child) {
        value.outcome = OUTCOME_DRAW;
        value.distance = 0;
    } else {
        value.outcome = OUTCOME_LOSS;
        value.distance = (uint16_t)(longest_loss + 1);
    }
    if (!exact_store(context, position, value)) {
        return false;
    }
    *output = value;
    return true;
}

static bool exact_context_init(
    ExactContext *context,
    int no_progress_plies,
    int hash_power,
    int maximum_pieces
) {
    if (
        no_progress_plies < 1 || no_progress_plies > 200 ||
        hash_power < 16 || hash_power > 28 ||
        maximum_pieces < 1 || maximum_pieces > 16
    ) {
        return false;
    }
    memset(context, 0, sizeof(*context));
    context->capacity = (size_t)1 << hash_power;
    context->no_progress_plies = (uint8_t)no_progress_plies;
    context->workspace_depth =
        (size_t)no_progress_plies * (size_t)(maximum_pieces * 2 + 2) + 64;
    context->entries = calloc(context->capacity, sizeof(*context->entries));
    context->workspace = calloc(context->workspace_depth, sizeof(*context->workspace));
    if (context->entries == NULL || context->workspace == NULL) {
        free(context->entries);
        free(context->workspace);
        memset(context, 0, sizeof(*context));
        return false;
    }
    return true;
}

static void exact_context_destroy(ExactContext *context) {
    free(context->entries);
    free(context->workspace);
    memset(context, 0, sizeof(*context));
}


static int count_bits(uint32_t bits) {
#if defined(MAKHOS_SPEEDPACK_V3) && MAKHOS_SPEEDPACK_V3
#if defined(__clang__) || defined(__GNUC__)
    return __builtin_popcount(bits);
#elif defined(_MSC_VER)
    return (int)__popcnt(bits);
#else
    int count = 0;
    while (bits != 0) {
        bits &= bits - 1;
        ++count;
    }
    return count;
#endif
#else
    int count = 0;
    while (bits != 0) {
        bits &= bits - 1;
        ++count;
    }
    return count;
#endif
}

static const char *outcome_name(int8_t outcome) {
    if (outcome == OUTCOME_WIN) {
        return "WIN";
    }
    if (outcome == OUTCOME_DRAW) {
        return "DRAW";
    }
    return "LOSS";
}

static int command_exact_position(
    const char *position_text,
    int no_progress_plies,
    int hash_power
) {
    Position position;
    if (!parse_position(position_text, &position)) {
        fprintf(stderr, "invalid position: %s\n", position_text);
        return 1;
    }
    int piece_count = count_bits(occupied(position));
    if (piece_count < 1) {
        fprintf(stderr, "exact solve requires at least one piece\n");
        return 1;
    }
    ExactContext context;
    if (!exact_context_init(&context, no_progress_plies, hash_power, piece_count)) {
        fprintf(stderr, "unable to allocate exact solver (try another hash power)\n");
        return 2;
    }
    ExactValue value;
    if (!exact_solve(&context, position, 0, &value)) {
        fprintf(stderr, "exact solver capacity exceeded after %zu states\n", context.count);
        exact_context_destroy(&context);
        return 3;
    }
    printf("outcome: %s\n", outcome_name(value.outcome));
    if (value.outcome == OUTCOME_DRAW) {
        printf("distance: -\n");
    } else {
        printf("distance: %u\n", (unsigned)value.distance);
    }
    printf("unique solved states: %zu\n", context.count);
    exact_context_destroy(&context);
    return 0;
}

static int command_verify_one_vs_one(int no_progress_plies, int hash_power) {
    ExactContext context;
    if (!exact_context_init(&context, no_progress_plies, hash_power, 2)) {
        fprintf(stderr, "unable to allocate exact solver (try another hash power)\n");
        return 2;
    }
    uint64_t wins = 0;
    uint64_t draws = 0;
    uint64_t losses = 0;
    uint64_t roots = 0;

    for (int black_king = 0; black_king <= 1; ++black_king) {
        for (int red_king = 0; red_king <= 1; ++red_king) {
            for (int black_square = 0; black_square < 32; ++black_square) {
                if (!black_king && !valid_man_square(BLACK, black_square)) {
                    continue;
                }
                for (int red_square = 0; red_square < 32; ++red_square) {
                    if (
                        black_square == red_square ||
                        (!red_king && !valid_man_square(RED, red_square))
                    ) {
                        continue;
                    }
                    for (uint8_t turn = RED; turn <= BLACK; ++turn) {
                        Position position;
                        memset(&position, 0, sizeof(position));
                        position.black = bit_at(black_square);
                        position.red = bit_at(red_square);
                        position.kings =
                            (black_king ? bit_at(black_square) : 0) |
                            (red_king ? bit_at(red_square) : 0);
                        position.turn = turn;
                        ExactValue value;
                        if (!exact_solve(&context, position, 0, &value)) {
                            fprintf(
                                stderr,
                                "exact solver capacity exceeded after %zu states\n",
                                context.count
                            );
                            exact_context_destroy(&context);
                            return 3;
                        }
                        ++roots;
                        if (value.outcome == OUTCOME_WIN) {
                            ++wins;
                        } else if (value.outcome == OUTCOME_DRAW) {
                            ++draws;
                        } else {
                            ++losses;
                        }
                    }
                }
            }
        }
    }
    printf("root positions: %" PRIu64 "\n", roots);
    printf("side-to-move W/D/L: %" PRIu64 "/%" PRIu64 "/%" PRIu64 "\n", wins, draws, losses);
    printf("unique solved states: %zu\n", context.count);
    exact_context_destroy(&context);
    return 0;
}

static bool solve_three_piece_roots(ExactContext *context, ExactCounts *counts) {
    memset(counts, 0, sizeof(*counts));
    for (int square0 = 0; square0 < 30; ++square0) {
        for (int square1 = square0 + 1; square1 < 31; ++square1) {
            for (int square2 = square1 + 1; square2 < 32; ++square2) {
                int squares[3] = {square0, square1, square2};
                /* owner_mask has either one or two black pieces. */
                for (int owner_mask = 1; owner_mask < 7; ++owner_mask) {
                    int black_count =
                        ((owner_mask >> 0) & 1) +
                        ((owner_mask >> 1) & 1) +
                        ((owner_mask >> 2) & 1);
                    if (black_count != 1 && black_count != 2) {
                        continue;
                    }
                    for (int king_mask = 0; king_mask < 8; ++king_mask) {
                        Position position;
                        memset(&position, 0, sizeof(position));
                        bool valid = true;
                        for (int piece_index = 0; piece_index < 3; ++piece_index) {
                            int square = squares[piece_index];
                            uint8_t player =
                                ((owner_mask >> piece_index) & 1) ? BLACK : RED;
                            bool king = ((king_mask >> piece_index) & 1) != 0;
                            if (!king && !valid_man_square(player, square)) {
                                valid = false;
                                break;
                            }
                            if (player == BLACK) {
                                position.black |= bit_at(square);
                            } else {
                                position.red |= bit_at(square);
                            }
                            if (king) {
                                position.kings |= bit_at(square);
                            }
                        }
                        if (!valid) {
                            continue;
                        }
                        for (uint8_t turn = RED; turn <= BLACK; ++turn) {
                            position.turn = turn;
                            position.reversible_plies = 0;
                            ExactValue value;
                            if (!exact_solve(context, position, 0, &value)) {
                                return false;
                            }
                            ++counts->roots;
                            if (value.outcome == OUTCOME_WIN) {
                                ++counts->wins;
                            } else if (value.outcome == OUTCOME_DRAW) {
                                ++counts->draws;
                            } else {
                                ++counts->losses;
                            }
                        }
                    }
                }
            }
        }
    }
    return true;
}

static int command_verify_three_piece(int no_progress_plies, int hash_power) {
    ExactContext context;
    if (!exact_context_init(&context, no_progress_plies, hash_power, 3)) {
        fprintf(stderr, "unable to allocate exact solver (try another hash power)\n");
        return 2;
    }
    ExactCounts counts;
    if (!solve_three_piece_roots(&context, &counts)) {
        fprintf(
            stderr,
            "exact solver capacity exceeded after %zu states and %" PRIu64 " roots\n",
            context.count,
            counts.roots
        );
        exact_context_destroy(&context);
        return 3;
    }
    printf("root positions: %" PRIu64 "\n", counts.roots);
    printf(
        "side-to-move W/D/L: %" PRIu64 "/%" PRIu64 "/%" PRIu64 "\n",
        counts.wins,
        counts.draws,
        counts.losses
    );
    printf("unique solved states: %zu\n", context.count);
    exact_context_destroy(&context);
    return 0;
}

static bool parse_bounded_int(const char *text, int minimum, int maximum, int *value) {
    char *end = NULL;
    long parsed = strtol(text, &end, 10);
    if (end == text || *end != '\0' || parsed < minimum || parsed > maximum) {
        return false;
    }
    *value = (int)parsed;
    return true;
}

/*
 * Tournament search core
 * ----------------------
 *
 * This search deliberately reuses generate_moves() above.  That generator is
 * independently checked against the Python reference by perft, so the fast
 * search cannot silently acquire a second interpretation of the rules.
 */
#define MAKHOS_SEARCH_INFINITY 2000000
#define MAKHOS_SEARCH_MATE 1000000
#ifndef MAKHOS_HISTORY_GRAVITY
#define MAKHOS_HISTORY_GRAVITY 0
#endif
#define MAKHOS_HISTORY_GRAVITY_MAX 16384
#ifndef MAKHOS_HISTORY_MALUS
#define MAKHOS_HISTORY_MALUS 0
#endif
#if MAKHOS_HISTORY_MALUS && !MAKHOS_HISTORY_GRAVITY
#error "the history malus uses the bounded history-gravity update"
#endif
/* Tunable search parameters (SPSA builds only, default off): the values
 * below become variables read once per process from "<this DLL>.tune"
 * ("name value" lines).  Without the switch they are the constants. */
#ifndef MAKHOS_TUNABLE
#define MAKHOS_TUNABLE 0
#endif
#if MAKHOS_TUNABLE
static int tune_lmr_base = 75;          /* LMR: floor(base/100 + ln d ln m / (div/100)) */
static int tune_lmr_div = 225;
static int tune_null_deep_reduction = 3;
static int tune_null_deep_depth = 6;
static int tune_history_bonus = 32;     /* quiet history bonus per depth squared */
#define NULL_DEEP_REDUCTION tune_null_deep_reduction
#define NULL_DEEP_DEPTH tune_null_deep_depth
#define HISTORY_BONUS_SCALE tune_history_bonus
#else
#define NULL_DEEP_REDUCTION MAKHOS_NULL_DEEP_REDUCTION
#define NULL_DEEP_DEPTH 6
#define HISTORY_BONUS_SCALE 32
#endif
#ifndef MAKHOS_COMPACT_TT
#define MAKHOS_COMPACT_TT 1
#endif
#ifndef MAKHOS_STABLE_TT_MOVE
#define MAKHOS_STABLE_TT_MOVE 0
#endif
#ifndef MAKHOS_PRECOMPUTED_ORDERING
#define MAKHOS_PRECOMPUTED_ORDERING 1
#endif
#ifndef MAKHOS_EARLY_TT_CUTOFF
#define MAKHOS_EARLY_TT_CUTOFF 1
#endif
#ifndef MAKHOS_COMPACT_PV
#define MAKHOS_COMPACT_PV 1
#endif
#ifndef MAKHOS_COMPACT_KILLERS
#define MAKHOS_COMPACT_KILLERS 1
#endif
#ifndef MAKHOS_SEARCH_TELEMETRY
#define MAKHOS_SEARCH_TELEMETRY 0
#endif
#ifndef MAKHOS_SMART_TIME
#define MAKHOS_SMART_TIME 0
#endif
#ifndef MAKHOS_SMART_TIME_V2
#define MAKHOS_SMART_TIME_V2 0
#endif
#ifndef MAKHOS_NMP_MIN_PLY_DEPTH
#define MAKHOS_NMP_MIN_PLY_DEPTH 0
#endif
#ifndef MAKHOS_SMP_FRONTIER_VOTE
#define MAKHOS_SMP_FRONTIER_VOTE 0
#endif
#ifndef MAKHOS_NMP_TAINT_VERIFY
#define MAKHOS_NMP_TAINT_VERIFY 0
#endif
#ifndef MAKHOS_NMP_TAINT_SMP_ONLY
#define MAKHOS_NMP_TAINT_SMP_ONLY 0
#endif
#if MAKHOS_NMP_TAINT_VERIFY && (!MAKHOS_TT_CLUSTER16 || !MAKHOS_LOCKLESS_TT)
#error "MAKHOS_NMP_TAINT_VERIFY requires MAKHOS_TT_CLUSTER16 and MAKHOS_LOCKLESS_TT"
#endif
#ifndef MAKHOS_TAINT_DRAW_BAND
#define MAKHOS_TAINT_DRAW_BAND 32
#endif
#ifndef MAKHOS_NMP_TAINT_MIN_DEPTH
#define MAKHOS_NMP_TAINT_MIN_DEPTH 22
#endif
#ifndef MAKHOS_NMP_TAINT_REDUCE
#define MAKHOS_NMP_TAINT_REDUCE 5
#endif
#ifndef MAKHOS_NMP_TAINT_MAX_VDEPTH
#define MAKHOS_NMP_TAINT_MAX_VDEPTH 30
#endif
#ifndef MAKHOS_NMP_TAINT_MIN_PIECES
#define MAKHOS_NMP_TAINT_MIN_PIECES 10U
#endif
#ifndef MAKHOS_NMP_TAINT_LOCK_PLY
#define MAKHOS_NMP_TAINT_LOCK_PLY 14
#endif
#ifndef MAKHOS_NMP_TAINT_COOLDOWN
#define MAKHOS_NMP_TAINT_COOLDOWN 4
#endif
#define MAKHOS_ROOT_VERIFY_SLOTS 32U
#ifndef MAKHOS_CORR_HIST
#define MAKHOS_CORR_HIST 0
#endif
#ifndef MAKHOS_CORR_HIST_RAW
#define MAKHOS_CORR_HIST_RAW 0
#endif
#ifndef MAKHOS_CORR_HIST_LIMIT
#define MAKHOS_CORR_HIST_LIMIT 180
#endif
#ifndef MAKHOS_CORR_HIST_MEN_W
#define MAKHOS_CORR_HIST_MEN_W 3
#endif
#ifndef MAKHOS_CORR_HIST_MAT_W
#define MAKHOS_CORR_HIST_MAT_W 1
#endif
#ifndef MAKHOS_CONT_HIST
#define MAKHOS_CONT_HIST 0
#endif
#ifndef MAKHOS_HIST_DECAY
#define MAKHOS_HIST_DECAY 0
#endif
#ifndef MAKHOS_ADAPTIVE_NMP
#define MAKHOS_ADAPTIVE_NMP 0
#endif
#ifndef MAKHOS_CUT_NODE_LMR
#define MAKHOS_CUT_NODE_LMR 0
#endif
#ifndef MAKHOS_HIST_LMR
#define MAKHOS_HIST_LMR 0
#endif
#ifndef MAKHOS_HIST_LMR_DIV
#define MAKHOS_HIST_LMR_DIV 6144
#endif
#ifndef MAKHOS_HIST_LMR_MAX
#define MAKHOS_HIST_LMR_MAX 2
#endif
#ifndef MAKHOS_HIST_LMR_BIAS
#define MAKHOS_HIST_LMR_BIAS 0
#endif
#ifndef MAKHOS_FAST_SEARCH_MOVEGEN
#define MAKHOS_FAST_SEARCH_MOVEGEN 0
#endif
#ifndef MAKHOS_TT_PREFETCH
#define MAKHOS_TT_PREFETCH 0
#endif
#ifndef MAKHOS_SPEEDPACK_V3
#define MAKHOS_SPEEDPACK_V3 0
#endif
#ifndef MAKHOS_SPEEDPACK_V3B
#define MAKHOS_SPEEDPACK_V3B 0
#endif
#ifndef MAKHOS_PERSISTENT_SMP_POOL
#define MAKHOS_PERSISTENT_SMP_POOL 0
#endif
#if MAKHOS_SPEEDPACK_V3B
#ifndef MAKHOS_USE_PEXT
#if defined(__BMI2__)
#define MAKHOS_USE_PEXT 1
#else
#define MAKHOS_USE_PEXT 0
#endif
#endif
#if MAKHOS_USE_PEXT && !defined(__BMI2__)
#error "MAKHOS_USE_PEXT=1 requires a BMI2 target (-mbmi2)"
#endif
#endif
#if MAKHOS_PERSISTENT_SMP_POOL && !MAKHOS_NATIVE_LAZY_SMP
#error "MAKHOS_PERSISTENT_SMP_POOL requires MAKHOS_NATIVE_LAZY_SMP"
#endif
#ifndef MAKHOS_NNUE_ALLOW_NON_AVX2
#define MAKHOS_NNUE_ALLOW_NON_AVX2 0
#endif
#if MAKHOS_SPEEDPACK_V3 && (defined(__clang__) || defined(__GNUC__))
#define MAKHOS_LIKELY(x)   __builtin_expect(!!(x), 1)
#define MAKHOS_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define MAKHOS_COLD        __attribute__((cold))
#define MAKHOS_NOINLINE    __attribute__((noinline))
#define MAKHOS_RESTRICT    restrict
#else
#define MAKHOS_LIKELY(x)   (x)
#define MAKHOS_UNLIKELY(x) (x)
#define MAKHOS_COLD
#define MAKHOS_NOINLINE
#define MAKHOS_RESTRICT
#endif
#if MAKHOS_SPEEDPACK_V3 || MAKHOS_PERSISTENT_SMP_POOL
static void *makhos_aligned_calloc64(size_t count, size_t elem_size) {
    if (elem_size != 0U && count > SIZE_MAX / elem_size) return NULL;
    size_t bytes = count * elem_size;
    if (bytes == 0U) bytes = 64U;
#if defined(_WIN32)
    void *ptr = _aligned_malloc(bytes, 64U);
    if (ptr != NULL) memset(ptr, 0, bytes);
    return ptr;
#else
    size_t aligned_bytes = (bytes + 63U) & ~(size_t)63U;
    void *ptr = NULL;
    if (posix_memalign(&ptr, 64U, aligned_bytes) != 0) return NULL;
    memset(ptr, 0, bytes);
    return ptr;
#endif
}

static void makhos_aligned_free64(void *ptr) {
    if (ptr == NULL) return;
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    free(ptr);
#endif
}
#endif
#if MAKHOS_FAST_SEARCH_MOVEGEN && (!MAKHOS_QSEARCH_CAPTURE_ONLY || !MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY || !MAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY)
#error "MAKHOS_FAST_SEARCH_MOVEGEN requires QsearchFast geometry flags"
#endif
#ifndef MAKHOS_IIR_CENSUS
#define MAKHOS_IIR_CENSUS 0
#endif
#ifndef MAKHOS_REPETITION_CENSUS
#define MAKHOS_REPETITION_CENSUS 0
#endif
#ifndef MAKHOS_LMR_SECOND_REDUCTION
#define MAKHOS_LMR_SECOND_REDUCTION 1
#endif
#ifndef MAKHOS_LMR_LOG
#define MAKHOS_LMR_LOG 0
#endif
/* Singular extension (default off): when the TT move's lower bound holds and
 * every other move fails low against tt_score - margin * depth at half depth,
 * the TT move is searched one ply deeper. */
#ifndef MAKHOS_SINGULAR
#define MAKHOS_SINGULAR 0
#endif
#ifndef MAKHOS_SINGULAR_MIN_DEPTH
#define MAKHOS_SINGULAR_MIN_DEPTH 6
#endif
#ifndef MAKHOS_SINGULAR_MARGIN
#define MAKHOS_SINGULAR_MARGIN 2
#endif
/* Verified null move (default off): from depth 3, a null-move fail high
 * counts only when a reduced null-window search of the real moves, without
 * null move, also reaches beta (zugzwang guard). */
#ifndef MAKHOS_NULL_VERIFY
#define MAKHOS_NULL_VERIFY 0
#endif
#ifndef MAKHOS_NULL_VERIFY_MIN_DEPTH
#define MAKHOS_NULL_VERIFY_MIN_DEPTH 3
#endif
/* Clockless TT key (default off): while the clock rule is off
 * (MAKHOS_NO_PROGRESS_OFF) the line clock leaves the TT key except for its
 * zero / non-zero bit, so entries survive from one root to the next. */
#ifndef MAKHOS_TT_CLOCKLESS_KEY
#define MAKHOS_TT_CLOCKLESS_KEY 0
#endif
#ifndef MAKHOS_TT_CLUSTER16
#define MAKHOS_TT_CLUSTER16 0
#endif
#ifndef MAKHOS_NULL_MOVE
#define MAKHOS_NULL_MOVE 1
#endif
#ifndef MAKHOS_NULL_EVAL_GUARD
#define MAKHOS_NULL_EVAL_GUARD 0
#endif
#ifndef MAKHOS_NULL_DEEP_REDUCTION
#define MAKHOS_NULL_DEEP_REDUCTION 3
#endif
#ifndef MAKHOS_SHARED_TT
#define MAKHOS_SHARED_TT 0
#endif
#ifndef MAKHOS_LOCKLESS_TT
#define MAKHOS_LOCKLESS_TT 0
#endif
#if MAKHOS_LOCKLESS_TT && (!MAKHOS_SHARED_TT || !MAKHOS_COMPACT_TT)
#error "MAKHOS_LOCKLESS_TT publishes the shared compact/cluster TT entry"
#endif
#ifndef MAKHOS_ENDGAME_KING_VALUE
#define MAKHOS_ENDGAME_KING_VALUE 330
#endif
#ifndef MAKHOS_ENDGAME_KING_EDGE
#define MAKHOS_ENDGAME_KING_EDGE -12
#endif
#ifndef MAKHOS_FITTED_ENDGAME_EVAL
#define MAKHOS_FITTED_ENDGAME_EVAL 0
#endif
#ifndef MAKHOS_QSEARCH_CAPTURE_ONLY
#define MAKHOS_QSEARCH_CAPTURE_ONLY 0
#endif
#ifndef MAKHOS_FAST_QUIET_MOBILITY
#define MAKHOS_FAST_QUIET_MOBILITY 0
#endif
#ifndef MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY
#define MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY 0
#endif
#ifndef MAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY
#define MAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY 0
#endif
#ifndef MAKHOS_QSEARCH_FAST_CAPTURE_EXISTS
#define MAKHOS_QSEARCH_FAST_CAPTURE_EXISTS 0
#endif
#ifndef MAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY
#define MAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY 0
#endif
#ifndef MAKHOS_QSEARCH_SINGLE_MOVE_FASTPATH
#define MAKHOS_QSEARCH_SINGLE_MOVE_FASTPATH 1
#endif
#ifndef MAKHOS_QSEARCH_TT_CENSUS
#define MAKHOS_QSEARCH_TT_CENSUS 0
#endif
#ifndef MAKHOS_QSEARCH_PVS
#define MAKHOS_QSEARCH_PVS 0
#endif
#ifndef MAKHOS_TT_KEEP_DEEP_STALE_SAME_KEY
#define MAKHOS_TT_KEEP_DEEP_STALE_SAME_KEY 0
#endif
#ifndef MAKHOS_STRICT_SEARCH_POSITION_KEY
#define MAKHOS_STRICT_SEARCH_POSITION_KEY 0
#endif
#ifndef MAKHOS_STRICT_SEARCH_POSITION_KEY_COMPAT
#define MAKHOS_STRICT_SEARCH_POSITION_KEY_COMPAT 0
#endif
#ifndef MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX
#define MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX 0
#endif
#ifndef MAKHOS_SEARCH_KEY_TEST_API
#define MAKHOS_SEARCH_KEY_TEST_API 0
#endif
#ifndef MAKHOS_SEARCH_TB_DRAW
#define MAKHOS_SEARCH_TB_DRAW 0
#endif
/* Strength candidate (default off, needs MAKHOS_SEARCH_TB_DRAW): the main
 * search also returns an exact tablebase WIN or LOSS, as a score band well
 * above every evaluation and below every mate score, at non-root nodes whose
 * no-progress clock is 0.  Such a node follows a capture or a promotion, so
 * no earlier position can recur and the history-free result is exact. */
#ifndef MAKHOS_SEARCH_TB_WDL
#define MAKHOS_SEARCH_TB_WDL 0
#endif
#if MAKHOS_SEARCH_TB_WDL && !MAKHOS_SEARCH_TB_DRAW
#error "MAKHOS_SEARCH_TB_WDL extends MAKHOS_SEARCH_TB_DRAW"
#endif
#define MAKHOS_SEARCH_TB_BAND 500000
/* The invincible2 profile (clock off) can attach the clockless WDL + distance
 * tables (makhos_tbc_probe.c) instead of the clock-layered ones.  Attached
 * with the limit sentinel MAKHOS_NO_PROGRESS_OFF as their horizon, they are
 * probed only by clock-off searches, and a WIN or LOSS scores
 * +-(MAKHOS_SEARCH_TB_BAND - ply - distance): the shortest win and the
 * longest loss, counted in plies from the root, inside the same band.  Such
 * scores are stored in the TT relative to the node like mate scores. */
#ifndef MAKHOS_SEARCH_TB_CLOCKLESS
#define MAKHOS_SEARCH_TB_CLOCKLESS 0
#endif
#if MAKHOS_SEARCH_TB_CLOCKLESS && !MAKHOS_SEARCH_TB_WDL
#error "MAKHOS_SEARCH_TB_CLOCKLESS extends MAKHOS_SEARCH_TB_WDL"
#endif
#define MAKHOS_SEARCH_TB_PLY_WINDOW 2000
#ifndef MAKHOS_REVERSE_FUTILITY
#define MAKHOS_REVERSE_FUTILITY 0
#endif
#ifndef MAKHOS_RFP_CENSUS
#define MAKHOS_RFP_CENSUS 0
#endif
#if MAKHOS_REVERSE_FUTILITY || MAKHOS_RFP_CENSUS
#ifndef MAKHOS_RFP_MAX_DEPTH
#define MAKHOS_RFP_MAX_DEPTH 3
#endif
#ifndef MAKHOS_RFP_MARGIN
#define MAKHOS_RFP_MARGIN 48
#endif
#ifndef MAKHOS_RFP_MIN_PIECES
#define MAKHOS_RFP_MIN_PIECES 11
#endif
#ifndef MAKHOS_RFP_NO_PROGRESS_MARGIN
#define MAKHOS_RFP_NO_PROGRESS_MARGIN 16
#endif
#endif
#ifndef MAKHOS_EXPERIMENTAL_SEARCH_APIS
#define MAKHOS_EXPERIMENTAL_SEARCH_APIS 1
#endif
#ifndef MAKHOS_ITERATIVE_SESSION
#define MAKHOS_ITERATIVE_SESSION 0
#endif
#ifndef MAKHOS_NATIVE_LAZY_SMP
#define MAKHOS_NATIVE_LAZY_SMP 0
#endif
/* Helpers diversify by one rule: rotate the root order (the striped-lock
 * prototype) or skip iterations by worker index (the lockless track). */
#ifndef MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH
#define MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH 0
#endif
#ifndef MAKHOS_NATIVE_LAZY_SMP_ROOT_ROTATION
#define MAKHOS_NATIVE_LAZY_SMP_ROOT_ROTATION (!MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH)
#endif
#if MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH && MAKHOS_NATIVE_LAZY_SMP_ROOT_ROTATION
#error "Lazy SMP helpers use one diversification rule"
#endif
#if MAKHOS_NATIVE_LAZY_SMP && !MAKHOS_SHARED_TT
#error "MAKHOS_NATIVE_LAZY_SMP workers share one TT"
#endif
#ifndef MAKHOS_NATIVE_ROOT_PVS_SMP
#define MAKHOS_NATIVE_ROOT_PVS_SMP 0
#endif
#if MAKHOS_QSEARCH_TT_CENSUS && MAKHOS_SHARED_TT
#error "MAKHOS_QSEARCH_TT_CENSUS requires private search contexts"
#endif
#if MAKHOS_SEARCH_TB_DRAW
/* The probe and set are borrowed from an already loaded endgame tablebase
 * library.  Its owner keeps one set reference and the library loaded for as
 * long as any search context stays attached. */
#include "makhos_endgame_tb.h"
typedef int32_t (*NativeSearchTBProbe)(
    const MakhosTBSet *set,
    const MakhosEndgamePosition *position,
    MakhosTBProbe *output
);
#endif
#if MAKHOS_REVERSE_FUTILITY && MAKHOS_RFP_CENSUS
#error "MAKHOS_RFP_CENSUS measures the unpruned search"
#endif
#if (MAKHOS_REVERSE_FUTILITY || MAKHOS_RFP_CENSUS) && !MAKHOS_EARLY_TT_CUTOFF
#error "reverse futility guards use native_has_capture()"
#endif

#if MAKHOS_LMR_LOG
/*
 * Late-move reduction by depth and move number:
 * floor(0.75 + ln(depth) * ln(move number) / 2.25).  The integers are
 * precomputed so every platform reduces identically.
 */
static const uint8_t lmr_log_table[64][32] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1},
    {0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2},
    {0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2},
    {0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3},
    {0, 0, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3},
    {0, 0, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3},
    {0, 0, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3},
    {0, 0, 1, 1, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4},
    {0, 0, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 2, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 2, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7},
    {0, 0, 2, 2, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7, 7},
};
#if MAKHOS_TUNABLE
static uint8_t lmr_tuned_table[64][32];
static bool lmr_tuned;
#define LMR_TABLE (lmr_tuned ? (const uint8_t (*)[32])lmr_tuned_table : lmr_log_table)
#else
#define LMR_TABLE lmr_log_table
#endif
#endif

enum {
    SEARCH_TT_EMPTY = 0,
    SEARCH_TT_EXACT = 1,
    SEARCH_TT_LOWER = 2,
    SEARCH_TT_UPPER = 3
};


#if MAKHOS_TT_CLUSTER16
#define NATIVE_TT_WORDS 2
typedef union {
    struct {
        uint64_t key;
        int32_t score;
        uint16_t move_sig;
        int8_t depth;
        uint8_t flag_gen;
    };
    uint64_t words[NATIVE_TT_WORDS];
#if !defined(__clang__) && !defined(__GNUC__) && !defined(_MSC_VER)
    _Atomic uint64_t atomic_words[NATIVE_TT_WORDS];
#endif
} NativeTTEntry;
#elif MAKHOS_COMPACT_TT
#define NATIVE_TT_WORDS 5
typedef union {
    struct {
        uint64_t key;
        int32_t score;
        int16_t depth;
        uint8_t flag;
        uint8_t generation;
        NativeCompactMove best_move;
    };
    uint64_t words[NATIVE_TT_WORDS];
#if !defined(__clang__) && !defined(__GNUC__) && !defined(_MSC_VER)
    _Atomic uint64_t atomic_words[NATIVE_TT_WORDS];
#endif
} NativeTTEntry;
#else
typedef struct {
    uint64_t key;
    int32_t score;
    int16_t depth;
    uint8_t flag;
    uint8_t generation;
    Move best_move;
} NativeTTEntry;
#endif

/* The striped-lock shared TT; the lockless one has no locks and keeps the
 * generation in each search context, exactly like a private TT. */
#define MAKHOS_LOCKED_SHARED_TT (MAKHOS_SHARED_TT && !MAKHOS_LOCKLESS_TT)

#if MAKHOS_LOCKED_SHARED_TT
#define MAKHOS_SHARED_TT_LOCKS 4096
typedef struct {
    atomic_flag flag;
    uint8_t padding[63];
} NativeTTLock;
_Static_assert(sizeof(NativeTTLock) == 64, "shared TT lock must fill a cache line");
#endif
#if MAKHOS_SHARED_TT
#if MAKHOS_SPEEDPACK_V3 && MAKHOS_NMP_TAINT_VERIFY
typedef struct {
    _Alignas(64) _Atomic uint64_t key;
    _Atomic uint64_t val;
    _Atomic uint64_t claim;
} NativeRootVerifySlot;
#endif
typedef struct {
#if MAKHOS_SPEEDPACK_V3
    _Alignas(64) NativeTTEntry *entries;
    size_t count;
    atomic_uint references;
    bool large_pages;
#if MAKHOS_NMP_TAINT_VERIFY
    _Alignas(64) NativeRootVerifySlot root_verify[MAKHOS_ROOT_VERIFY_SLOTS];
#endif
#if MAKHOS_LOCKED_SHARED_TT
    _Alignas(64) atomic_uint generation;
    _Alignas(64) NativeTTLock locks[MAKHOS_SHARED_TT_LOCKS];
#endif
#else
    NativeTTEntry *entries;
    size_t count;
    atomic_uint references;
#if MAKHOS_NMP_TAINT_VERIFY
    _Atomic uint64_t root_verify_key[MAKHOS_ROOT_VERIFY_SLOTS];
    _Atomic uint64_t root_verify_val[MAKHOS_ROOT_VERIFY_SLOTS];
    _Atomic uint64_t root_verify_claim[MAKHOS_ROOT_VERIFY_SLOTS];
#endif
#if MAKHOS_LOCKED_SHARED_TT
    atomic_uint generation;
    NativeTTLock locks[MAKHOS_SHARED_TT_LOCKS];
#endif
#endif
} NativeSharedTT;
#endif

typedef struct {
    uint64_t qnodes;
    uint64_t movegen_calls;
    uint64_t moves_generated;
    uint64_t ordering_calls;
    uint64_t moves_ordered;
    uint64_t tt_probes;
    uint64_t tt_hits;
    uint64_t tt_cutoffs;
    uint64_t tt_collisions;
    uint64_t tt_stores;
    uint64_t tt_replacements;
    uint64_t null_attempts;
    uint64_t null_cutoffs;
    uint64_t beta_cutoffs;
    uint64_t beta_cutoff_first;
    uint64_t beta_cutoff_index_sum;
    uint64_t q_beta_cutoffs;
    uint64_t pvs_researches;
    uint64_t lmr_researches;
} MakhosSearchTelemetry;

#if MAKHOS_IIR_CENSUS
/*
 * Measurement-only census for deciding whether internal iterative reduction
 * has enough scope to justify a behavioral experiment.  The counters are
 * recorded only after a normal node survives its TT cutoff and terminal-move
 * checks, matching the point where an IIR candidate would be applied.
 */
typedef struct {
    uint64_t post_tt_nodes;
    uint64_t eligible_nodes;
    uint64_t depth_ge6_nodes;
    uint64_t full_window_nodes;
    uint64_t null_window_nodes;
    uint64_t capture_nodes;
    uint64_t quiet_nodes;
    uint64_t with_tt_move;
    uint64_t without_tt_move;
    uint64_t missing_full_window;
    uint64_t missing_null_window;
    uint64_t missing_capture;
    uint64_t missing_quiet;
    uint64_t missing_depth4;
    uint64_t missing_depth5;
    uint64_t missing_depth6_plus;
    uint64_t missing_depth_sum;
} MakhosIirCensusTelemetry;
#endif

#if MAKHOS_REPETITION_CENSUS
/*
 * Measurement-only census for the exact history/line scans used to adjudicate
 * threefold repetition.  It changes no comparison, cutoff, or search state.
 */
typedef struct {
    uint64_t calls;
    uint64_t normal_calls;
    uint64_t qsearch_calls;
    uint64_t initial_linear_calls;
    uint64_t initial_linear_entries;
    uint64_t initial_hash_calls;
    uint64_t initial_hash_probes;
    uint64_t initial_hits;
    uint64_t line_entries;
    uint64_t line_matches;
    uint64_t draw_hits;
    uint64_t span_zero;
    uint64_t span_1_4;
    uint64_t span_5_16;
    uint64_t span_17_plus;
} MakhosRepetitionCensusTelemetry;
#endif

#if MAKHOS_RFP_CENSUS
#define MAKHOS_RFP_CENSUS_DEPTHS 4
#define MAKHOS_RFP_CENSUS_REASONS 8
#define MAKHOS_RFP_CENSUS_BINS 128
#define MAKHOS_RFP_CENSUS_BIN_WIDTH 8
/*
 * Measurement-only census for a reverse futility candidate.  At null-window
 * nodes of depth 1..4 it records which guard rejected the node, and for
 * guarded nodes the static evaluation minus beta against the node's real
 * outcome.  The search itself is unchanged.
 */
typedef struct {
    uint64_t rejected[MAKHOS_RFP_CENSUS_DEPTHS][MAKHOS_RFP_CENSUS_REASONS];
    uint64_t below_beta[MAKHOS_RFP_CENSUS_DEPTHS][2];
    uint64_t fail_low[MAKHOS_RFP_CENSUS_DEPTHS][MAKHOS_RFP_CENSUS_BINS];
    uint64_t fail_high[MAKHOS_RFP_CENSUS_DEPTHS][MAKHOS_RFP_CENSUS_BINS];
} MakhosRfpCensusTelemetry;
#endif

#if MAKHOS_QSEARCH_TT_CENSUS
typedef struct {
    uint64_t key;
    uint8_t generation;
    uint8_t reserved[7];
} NativeQttCensusEntry;

typedef struct {
    uint64_t capture_nodes;
    uint64_t probes;
    uint64_t same_key_hits;
    uint64_t collisions;
    uint64_t stores;
    uint64_t table_entries;
} MakhosQttCensusTelemetry;

_Static_assert(
    sizeof(NativeQttCensusEntry) == 16,
    "qsearch census entry layout drifted"
);
#endif

#if MAKHOS_COMPACT_PV
/*
 * PV lines never need Move.next.  MakhosPackedMove keeps the path bytes in a
 * directly copyable form, avoiding the bit-packing cost that is worthwhile in
 * the much larger TT but repeatably slowed the hot PV update path.
 */
typedef MakhosPackedMove NativePVMove;
#else
typedef Move NativePVMove;
#endif

#if MAKHOS_TT_CLUSTER16
_Static_assert(sizeof(NativeTTEntry) == 16, "TT16 cluster entry must be 16 bytes");
#elif MAKHOS_COMPACT_TT
_Static_assert(sizeof(NativeTTEntry) == 40, "TT entry layout drifted");
#endif

#if MAKHOS_NATIVE_LAZY_SMP
typedef struct NativeLazySmpControl NativeLazySmpControl;
#endif
#if MAKHOS_NATIVE_ROOT_PVS_SMP
typedef struct NativeRootPvsControl NativeRootPvsControl;
typedef struct NativeRootPvsHandle NativeRootPvsHandle;
#endif

typedef struct {
#if MAKHOS_SPEEDPACK_V3
    _Alignas(64) NativeTTEntry *tt;
#else
    NativeTTEntry *tt;
#endif
    size_t tt_count;
#if MAKHOS_SPEEDPACK_V3 && !MAKHOS_SHARED_TT
    bool tt_is_large_pages;
#endif
#if MAKHOS_NATIVE_LAZY_SMP
    bool tt_power_of_two;
#endif
#if MAKHOS_SHARED_TT
    NativeSharedTT *shared_tt;
    bool owns_shared_tt;
#if MAKHOS_LOCKED_SHARED_TT
    bool tt_requires_lock;
#endif
#endif
    MoveList *workspace[MAKHOS_SEARCH_MAX_PLY];
    size_t workspace_count;
#if MAKHOS_SPEEDPACK_V3B
    Move *move_arena;
    uint32_t move_arena_top;
    uint64_t *order_keys_overflow;
#endif
    uint64_t nodes;
#if MAKHOS_SEARCH_TELEMETRY
    MakhosSearchTelemetry telemetry;
#endif
#if MAKHOS_IIR_CENSUS
    MakhosIirCensusTelemetry iir_census_telemetry;
#endif
#if MAKHOS_REPETITION_CENSUS
    MakhosRepetitionCensusTelemetry repetition_census_telemetry;
#endif
#if MAKHOS_RFP_CENSUS
    MakhosRfpCensusTelemetry rfp_census_telemetry;
#endif
#if MAKHOS_QSEARCH_TT_CENSUS
    NativeQttCensusEntry *qtt_census;
    size_t qtt_census_count;
    MakhosQttCensusTelemetry qtt_census_telemetry;
#endif
    double start;
    double deadline;
#if MAKHOS_SPEEDPACK_V3B
    int64_t deadline_ticks;
#endif
    bool has_deadline;
#if MAKHOS_SMART_TIME
    int pending_soft_time_ms;
    double soft_time_sec;
#endif
    bool stopped;
    bool allocation_failed;
#if MAKHOS_NATIVE_LAZY_SMP
    NativeLazySmpControl *lazy_smp_control;
#if MAKHOS_PERSISTENT_SMP_POOL
    uint32_t lazy_worker_index;
#endif
#endif
#if MAKHOS_NATIVE_ROOT_PVS_SMP
    NativeRootPvsControl *root_pvs_control;
#endif
    uint8_t no_progress_plies;
    uint8_t repetition_limit;
    uint8_t generation;
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
    int nmp_min_ply;
    uint8_t nmp_side;
#endif
#if MAKHOS_NMP_TAINT_VERIFY
    int verify_nmp_min_ply;
    uint8_t verify_nmp_side;
    bool verify_nmp_draw;
    uint8_t nmp_tainted[MAKHOS_SEARCH_MAX_PLY];
#endif
    const MakhosHistoryEntry *initial_history;
    uint32_t initial_history_count;
    NativeHistoryLookupEntry *history_lookup;
    size_t history_lookup_capacity;
    bool history_lookup_ready;
#if MAKHOS_SPEEDPACK_V3B
    MakhosHistoryEntry *filtered_history;
    uint32_t filtered_history_count;
    size_t filtered_history_capacity;
    bool filtered_history_ready;
    bool has_sub_root_history;
#endif
    Position line[MAKHOS_SEARCH_MAX_PLY + 1];
#if MAKHOS_COMPACT_KILLERS
    MakhosPackedMove killers[MAKHOS_SEARCH_MAX_PLY][2];
#else
    Move killers[MAKHOS_SEARCH_MAX_PLY][2];
#endif
    uint8_t killer_count[MAKHOS_SEARCH_MAX_PLY];
    int32_t history[3][32][32];
#if MAKHOS_CORR_HIST
    int16_t corr_men[2][4096];
    int16_t corr_mat[2][1024];
#endif
#if MAKHOS_CONT_HIST
    int16_t cont_hist[2][32][2][32];
    uint8_t prev_move_to[MAKHOS_SEARCH_MAX_PLY + 1];
#endif
    uint64_t cached_root_key;
    Move cached_root_best;
    bool has_cached_root_best;
#if MAKHOS_ITERATIVE_SESSION
    bool session_active;
    Position session_root;
    uint64_t session_root_key;
    uint32_t session_completed_depth;
    Move session_completed_move;
    int session_completed_score;
    NativePVMove session_completed_pv[MAKHOS_SEARCH_MAX_PLY];
    uint8_t session_completed_pv_length;
    Move session_previous_best;
    bool session_has_previous_best;
    MakhosHistoryEntry *session_history;
    uint32_t session_history_count;
    size_t session_history_capacity;
#endif
#if MAKHOS_SPEEDPACK_V3
    uint8_t pv_length[MAKHOS_SEARCH_MAX_PLY];
    uint8_t repetition_dependent[MAKHOS_SEARCH_MAX_PLY];
#if MAKHOS_SEARCH_TB_DRAW
    const MakhosTBSet *tb_set;
    NativeSearchTBProbe tb_probe;
    uint32_t tb_no_progress_plies;
    uint32_t tb_max_pieces;
    uint64_t tb_probes;
    uint64_t tb_draw_cutoffs;
    uint64_t tb_errors;
    uint64_t tb_decisive_cutoffs;
#endif
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    uint8_t nnue_valid[MAKHOS_SEARCH_MAX_PLY + 1];
#if MAKHOS_SPEEDPACK_V3B && MAKHOS_NNUE_FAST_AVX2
    uint8_t nnue_slot[MAKHOS_SEARCH_MAX_PLY + 1];
#endif
    uint64_t nnue_refreshes;
    uint64_t nnue_updates;
    uint64_t nnue_evaluations;
#if MAKHOS_NNUE_FAST_AVX2
    _Alignas(64) int16_t nnue_sums[MAKHOS_SEARCH_MAX_PLY + 1][2][FEATURE_WIDTH];
#if MAKHOS_NNUE_U2
    _Alignas(64) int32_t nnue_psqt[MAKHOS_SEARCH_MAX_PLY + 1][2][OUTPUT_BUCKETS];
    uint8_t nnue_pc[MAKHOS_SEARCH_MAX_PLY + 1][2];
#endif
#else
    _Alignas(64) MakhosNnueAccumulator nnue_stack[MAKHOS_SEARCH_MAX_PLY + 1];
#endif
#endif
    /* Cold bulk arrays placed after hot search + NNUE state. */
    NativePVMove pv[MAKHOS_SEARCH_MAX_PLY][MAKHOS_SEARCH_MAX_PLY];
#if MAKHOS_PRECOMPUTED_ORDERING
    int32_t order_scores[MAX_MOVES];
#endif
#else
    NativePVMove pv[MAKHOS_SEARCH_MAX_PLY][MAKHOS_SEARCH_MAX_PLY];
    uint8_t pv_length[MAKHOS_SEARCH_MAX_PLY];
    uint8_t repetition_dependent[MAKHOS_SEARCH_MAX_PLY];
#if MAKHOS_PRECOMPUTED_ORDERING
    int32_t order_scores[MAX_MOVES];
#endif
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    MakhosNnueAccumulator nnue_stack[MAKHOS_SEARCH_MAX_PLY + 1];
    uint8_t nnue_valid[MAKHOS_SEARCH_MAX_PLY + 1];
    uint64_t nnue_refreshes;
    uint64_t nnue_updates;
    uint64_t nnue_evaluations;
#endif
#if MAKHOS_SEARCH_TB_DRAW
    const MakhosTBSet *tb_set;
    NativeSearchTBProbe tb_probe;
    uint32_t tb_no_progress_plies;
    uint32_t tb_max_pieces;
    uint64_t tb_probes;
    uint64_t tb_draw_cutoffs;
    uint64_t tb_errors;
    uint64_t tb_decisive_cutoffs;
#endif
#endif
} NativeSearchContext;

#if MAKHOS_NNUE_SEARCH_CANDIDATE
#if MAKHOS_NNUE_U3
enum {
    MAKHOS_NNUE_INPUT_DIMENSIONS = 921,
    MAKHOS_NNUE_MAX_ACTIVE = 48,
    MAKHOS_NNUE_CLOCK_OFFSET = 128,
    MAKHOS_NNUE_PAIR_OFFSET = 137,
    MAKHOS_NNUE_CP_CLIP = 2000
};

static const uint8_t U3_PAIR_A[49] = {
    0, 0, 1, 1, 2, 2, 3, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11,
    12, 13, 13, 14, 14, 15, 15, 16, 16, 17, 17, 18, 18, 19, 20, 21, 21,
    22, 22, 23, 23, 24, 24, 25, 25, 26, 26, 27
};
static const uint8_t U3_PAIR_B[49] = {
    4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 12, 13, 13, 14, 14, 15,
    15, 16, 16, 17, 17, 18, 18, 19, 20, 21, 21, 22, 22, 23, 23, 24, 24,
    25, 25, 26, 26, 27, 28, 29, 29, 30, 30, 31, 31
};
static const uint8_t U3_CSQ_EDGE_COUNT[32] = {
    2, 2, 2, 1, 2, 4, 4, 4, 4, 4, 4, 2, 2, 4, 4, 4,
    4, 4, 4, 2, 2, 4, 4, 4, 4, 4, 4, 2, 1, 2, 2, 2
};
static const uint8_t U3_CSQ_EDGES[32][4] = {
    {0, 1, 0, 0}, {2, 3, 0, 0}, {4, 5, 0, 0}, {6, 0, 0, 0},
    {0, 7, 0, 0}, {1, 2, 8, 9}, {3, 4, 10, 11}, {5, 6, 12, 13},
    {7, 8, 14, 15}, {9, 10, 16, 17}, {11, 12, 18, 19}, {13, 20, 0, 0},
    {14, 21, 0, 0}, {15, 16, 22, 23}, {17, 18, 24, 25}, {19, 20, 26, 27},
    {21, 22, 28, 29}, {23, 24, 30, 31}, {25, 26, 32, 33}, {27, 34, 0, 0},
    {28, 35, 0, 0}, {29, 30, 36, 37}, {31, 32, 38, 39}, {33, 34, 40, 41},
    {35, 36, 42, 43}, {37, 38, 44, 45}, {39, 40, 46, 47}, {41, 48, 0, 0},
    {42, 0, 0, 0}, {43, 44, 0, 0}, {45, 46, 0, 0}, {47, 48, 0, 0}
};

static const uint64_t U3_SQ_EDGE_MASK[32] = {
    UINT64_C(0x0000000000003), UINT64_C(0x000000000000C), UINT64_C(0x0000000000030), UINT64_C(0x0000000000040),
    UINT64_C(0x0000000000081), UINT64_C(0x0000000000306), UINT64_C(0x0000000000C18), UINT64_C(0x0000000003060),
    UINT64_C(0x000000000C180), UINT64_C(0x0000000030600), UINT64_C(0x00000000C1800), UINT64_C(0x0000000102000),
    UINT64_C(0x0000000204000), UINT64_C(0x0000000C18000), UINT64_C(0x0000003060000), UINT64_C(0x000000C180000),
    UINT64_C(0x0000030600000), UINT64_C(0x00000C1800000), UINT64_C(0x0000306000000), UINT64_C(0x0000408000000),
    UINT64_C(0x0000810000000), UINT64_C(0x0003060000000), UINT64_C(0x000C180000000), UINT64_C(0x0030600000000),
    UINT64_C(0x00C1800000000), UINT64_C(0x0306000000000), UINT64_C(0x0C18000000000), UINT64_C(0x1020000000000),
    UINT64_C(0x0040000000000), UINT64_C(0x0180000000000), UINT64_C(0x0600000000000), UINT64_C(0x1800000000000)
};

static inline uint16_t u3_black_cat(Position position, int square) {
    uint32_t bit = UINT32_C(1) << square;
    uint16_t is_red = (position.red & bit) != 0U ? 2U : 0U;
    uint16_t is_king = (position.kings & bit) != 0U ? 1U : 0U;
    return (uint16_t)(is_red | is_king);
}

#if MAKHOS_SPEEDPACK_V3B
static const uint8_t U3_CLK_BUCKET[80] = {
    0U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U,
    2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U,
    3U, 3U, 3U, 3U, 3U, 3U, 3U, 3U, 3U, 3U,
    4U, 4U, 4U, 4U, 4U, 4U, 4U, 4U, 4U, 4U,
    5U, 5U, 5U, 5U, 5U, 5U, 5U, 5U, 5U, 5U,
    6U, 6U, 6U, 6U, 6U, 6U, 6U, 6U, 6U, 6U,
    7U, 7U, 7U, 7U, 7U, 7U, 7U, 7U, 7U, 7U,
    8U, 8U, 8U, 8U, 8U, 8U, 8U, 8U, 8U, 8U
};

static const uint8_t U3_EDGE_IDX_4[28] = {
     0U,  2U,  4U,  6U,  7U,  9U, 11U, 13U, 14U, 16U, 18U, 20U, 21U, 23U,
    25U, 27U, 28U, 30U, 32U, 34U, 35U, 37U, 39U, 41U, 42U, 44U, 46U, 48U
};
static const uint8_t U3_EDGE_IDX_5[28] = {
     1U,  3U,  5U, 255U, 255U, 255U, 255U, 255U,
    15U, 17U, 19U, 255U, 255U, 255U, 255U, 255U,
    29U, 31U, 33U, 255U, 255U, 255U, 255U, 255U,
    43U, 45U, 47U, 255U
};
static const uint8_t U3_EDGE_IDX_3[24] = {
    255U, 255U, 255U, 255U, 255U,  8U, 10U, 12U,
    255U, 255U, 255U, 255U, 255U, 22U, 24U, 26U,
    255U, 255U, 255U, 255U, 255U, 36U, 38U, 40U
};

static inline uint16_t u3_black_cat_ptr(const Position *position, int square) {
    uint32_t bit = UINT32_C(1) << square;
    uint16_t is_red = (position->red & bit) != 0U ? 2U : 0U;
    uint16_t is_king = (position->kings & bit) != 0U ? 1U : 0U;
    return (uint16_t)(is_red | is_king);
}

static inline void u3_emit_edge_delta(
    const Position *MAKHOS_RESTRICT parent,
    const Position *MAKHOS_RESTRICT child,
    uint32_t parent_occ,
    uint32_t child_occ,
    int pa,
    int pb,
    uint32_t e,
    uint16_t *MAKHOS_RESTRICT rem_r,
    uint16_t *MAKHOS_RESTRICT rem_b,
    uint32_t *MAKHOS_RESTRICT rc_io,
    uint16_t *MAKHOS_RESTRICT add_r,
    uint16_t *MAKHOS_RESTRICT add_b,
    uint32_t *MAKHOS_RESTRICT ac_io
) {
    uint32_t ba = UINT32_C(1) << pa;
    uint32_t bb = UINT32_C(1) << pb;
    bool had_old = ((parent_occ & ba) != 0U) && ((parent_occ & bb) != 0U);
    bool has_new = ((child_occ & ba) != 0U) && ((child_occ & bb) != 0U);
    uint16_t oca = 0U, ocb = 0U, nca = 0U, ncb = 0U;
    if (had_old) {
        oca = u3_black_cat_ptr(parent, pa);
        ocb = u3_black_cat_ptr(parent, pb);
    }
    if (has_new) {
        nca = u3_black_cat_ptr(child, pa);
        ncb = u3_black_cat_ptr(child, pb);
    }
    if (had_old && has_new && oca == nca && ocb == ncb) return;
    uint32_t b_base = MAKHOS_NNUE_PAIR_OFFSET + e * 16U;
    uint32_t r_base = MAKHOS_NNUE_PAIR_OFFSET + (48U - e) * 16U;
    if (had_old) {
        uint32_t rc = *rc_io;
        rem_b[rc] = (uint16_t)(b_base + oca * 4U + ocb);
        rem_r[rc] = (uint16_t)(r_base + (ocb ^ 2U) * 4U + (oca ^ 2U));
        *rc_io = rc + 1U;
    }
    if (has_new) {
        uint32_t ac = *ac_io;
        add_b[ac] = (uint16_t)(b_base + nca * 4U + ncb);
        add_r[ac] = (uint16_t)(r_base + (ncb ^ 2U) * 4U + (nca ^ 2U));
        *ac_io = ac + 1U;
    }
}

static inline void u3_compute_dual_delta(
    const Position *MAKHOS_RESTRICT parent,
    const Position *MAKHOS_RESTRICT child,
    uint16_t rem_r[MAKHOS_NNUE_MAX_ACTIVE],
    uint16_t rem_b[MAKHOS_NNUE_MAX_ACTIVE],
    uint32_t *MAKHOS_RESTRICT rc_out,
    uint16_t add_r[MAKHOS_NNUE_MAX_ACTIVE],
    uint16_t add_b[MAKHOS_NNUE_MAX_ACTIVE],
    uint32_t *MAKHOS_RESTRICT ac_out,
    uint32_t *MAKHOS_RESTRICT child_occ_out
) {
    uint32_t parent_occ = parent->red | parent->black;
    uint32_t child_occ = child->red | child->black;
    *child_occ_out = child_occ;
    uint32_t changed =
        (parent->red ^ child->red) |
        (parent->black ^ child->black) |
        (parent->kings ^ child->kings);
    uint32_t rc = 0U;
    uint32_t ac = 0U;
    uint32_t ch = changed;
    while (ch != 0U) {
        int sq = pop_lsb(&ch);
        uint32_t bit = UINT32_C(1) << sq;
        if ((parent_occ & bit) != 0U) {
            uint16_t bc = u3_black_cat_ptr(parent, sq);
            rem_b[rc] = (uint16_t)(bc * 32U + (uint16_t)sq);
            rem_r[rc] = (uint16_t)((bc ^ 2U) * 32U + (uint16_t)(31 - sq));
            ++rc;
        }
        if ((child_occ & bit) != 0U) {
            uint16_t bc = u3_black_cat_ptr(child, sq);
            add_b[ac] = (uint16_t)(bc * 32U + (uint16_t)sq);
            add_r[ac] = (uint16_t)((bc ^ 2U) * 32U + (uint16_t)(31 - sq));
            ++ac;
        }
    }
    uint16_t parent_bucket = U3_CLK_BUCKET[parent->reversible_plies];
    uint16_t child_bucket = U3_CLK_BUCKET[child->reversible_plies];
    if (parent_bucket != child_bucket) {
        uint16_t rclk = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + parent_bucket);
        uint16_t aclk = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + child_bucket);
        rem_b[rc] = rclk;
        rem_r[rc] = rclk;
        ++rc;
        add_b[ac] = aclk;
        add_r[ac] = aclk;
        ++ac;
    }
    if (changed != 0U) {
        uint32_t m4 = (changed | (changed >> 4)) & UINT32_C(0x0FFFFFFF) &
            ((parent_occ & (parent_occ >> 4)) | (child_occ & (child_occ >> 4)));
        while (m4 != 0U) {
            int pa = pop_lsb(&m4);
            u3_emit_edge_delta(
                parent, child, parent_occ, child_occ, pa, pa + 4,
                (uint32_t)U3_EDGE_IDX_4[pa],
                rem_r, rem_b, &rc, add_r, add_b, &ac
            );
        }
        uint32_t m5 = (changed | (changed >> 5)) & UINT32_C(0x07070707) &
            ((parent_occ & (parent_occ >> 5)) | (child_occ & (child_occ >> 5)));
        while (m5 != 0U) {
            int pa = pop_lsb(&m5);
            u3_emit_edge_delta(
                parent, child, parent_occ, child_occ, pa, pa + 5,
                (uint32_t)U3_EDGE_IDX_5[pa],
                rem_r, rem_b, &rc, add_r, add_b, &ac
            );
        }
        uint32_t m3 = (changed | (changed >> 3)) & UINT32_C(0x00E0E0E0) &
            ((parent_occ & (parent_occ >> 3)) | (child_occ & (child_occ >> 3)));
        while (m3 != 0U) {
            int pa = pop_lsb(&m3);
            u3_emit_edge_delta(
                parent, child, parent_occ, child_occ, pa, pa + 3,
                (uint32_t)U3_EDGE_IDX_3[pa],
                rem_r, rem_b, &rc, add_r, add_b, &ac
            );
        }
    }
    *rc_out = rc;
    *ac_out = ac;
}
#endif

static inline uint32_t u3_pop_lsb64(uint64_t *mask) {
    uint32_t bit = (uint32_t)__builtin_ctzll(*mask);
    *mask &= *mask - UINT64_C(1);
    return bit;
}

static inline uint16_t native_nnue_piece_category(
    Position position,
    int square,
    uint8_t perspective
) {
    uint32_t bit = UINT32_C(1) << square;
    bool red_piece = (position.red & bit) != 0U;
    bool own_piece = perspective == RED ? red_piece : !red_piece;
    bool king = (position.kings & bit) != 0U;
    if (own_piece) {
        return king ? 1U : 0U;
    }
    return king ? 3U : 2U;
}
#else
enum {
    MAKHOS_NNUE_INPUT_DIMENSIONS = 137,
    MAKHOS_NNUE_MAX_ACTIVE = 17,
    MAKHOS_NNUE_CLOCK_OFFSET = 128,
    MAKHOS_NNUE_CP_CLIP = 2000
};
#endif

static uint16_t native_nnue_piece_feature(
    Position position,
    int square,
    uint8_t perspective
) {
    uint32_t bit = UINT32_C(1) << square;
    bool red_piece = (position.red & bit) != 0U;
    bool own_piece = perspective == RED ? red_piece : !red_piece;
    bool king = (position.kings & bit) != 0U;
    uint16_t category;
    if (own_piece) {
        category = king ? 1U : 0U;
    } else {
        category = king ? 3U : 2U;
    }
    uint16_t canonical = perspective == BLACK
        ? (uint16_t)square
        : (uint16_t)(31 - square);
    return (uint16_t)(category * 32U + canonical);
}

static bool native_nnue_features(
    Position position,
    uint8_t perspective,
    uint16_t output[MAKHOS_NNUE_MAX_ACTIVE],
    uint32_t *count
) {
    if (
        output == NULL || count == NULL ||
        (perspective != RED && perspective != BLACK) ||
        position.reversible_plies >= 80
    ) {
        set_error("NNUE position cannot be encoded");
        return false;
    }
    uint32_t occupied_bits = position.red | position.black;
    uint32_t used = 0U;
#if MAKHOS_NNUE_U3
    uint8_t ccat[32];
    memset(ccat, 0, sizeof(ccat));
    for (int square = 0; square < 32; ++square) {
        if ((occupied_bits & (UINT32_C(1) << square)) == 0U) continue;
        if (used >= 16U) {
            set_error("NNUE active feature count exceeds u3 contract");
            return false;
        }
        uint16_t feat = native_nnue_piece_feature(position, square, perspective);
        output[used++] = feat;
        ccat[feat & 31U] = (uint8_t)((feat >> 5U) + 1U);
    }
    uint16_t bucket = position.reversible_plies == 0
        ? 0U
        : (uint16_t)(1U + position.reversible_plies / 10U);
    output[used++] = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + bucket);
    for (uint32_t e = 0U; e < 49U; ++e) {
        uint8_t ca = ccat[U3_PAIR_A[e]];
        uint8_t cb = ccat[U3_PAIR_B[e]];
        if (ca != 0U && cb != 0U) {
            if (used >= MAKHOS_NNUE_MAX_ACTIVE) {
                set_error("NNUE active pair count exceeds u3 contract");
                return false;
            }
            output[used++] = (uint16_t)(
                MAKHOS_NNUE_PAIR_OFFSET + e * 16U
                + (uint32_t)(ca - 1U) * 4U + (uint32_t)(cb - 1U));
        }
    }
#else
    for (int square = 0; square < 32; ++square) {
        if ((occupied_bits & (UINT32_C(1) << square)) == 0U) continue;
        if (used >= MAKHOS_NNUE_MAX_ACTIVE - 1U) {
            set_error("NNUE active feature count exceeds v1 contract");
            return false;
        }
        output[used++] = native_nnue_piece_feature(
            position, square, perspective);
    }
    uint16_t bucket = position.reversible_plies == 0
        ? 0U
        : (uint16_t)(1U + position.reversible_plies / 10U);
    output[used++] = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + bucket);
#endif
    *count = used;
    return true;
}

#if MAKHOS_SPEEDPACK_V3 || MAKHOS_NNUE_ALLOW_NON_AVX2 || defined(MAKHOS_ISA_TIER) || defined(__AVX2__)
#define MAKHOS_NNUE_HOST_READY() native_nnue_isa_host_supported()
#else
#define MAKHOS_NNUE_HOST_READY() avx2_supported_cached()
#endif

static void native_nnue_initialize_stack(NativeSearchContext *context) {
#if MAKHOS_SPEEDPACK_V3 && MAKHOS_NNUE_FAST_AVX2
    (void)context;
#else
    for (size_t ply = 0U; ply <= MAKHOS_SEARCH_MAX_PLY; ++ply) {
        context->nnue_stack[ply].magic = INCREMENTAL_ACCUMULATOR_MAGIC;
    }
#endif
}

static bool native_nnue_refresh_root(
    NativeSearchContext *context,
    Position root
) {
    uint16_t red[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t black[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t red_count = 0U;
    uint32_t black_count = 0U;
#if MAKHOS_SPEEDPACK_V3 && MAKHOS_NNUE_FAST_AVX2
    MakhosNnueAccumulator root_acc;
    memset(&root_acc, 0, sizeof(root_acc));
    root_acc.magic = INCREMENTAL_ACCUMULATOR_MAGIC;
    if (
        MAKHOS_UNLIKELY(
            native_nnue_model == NULL ||
            !native_nnue_features(root, RED, red, &red_count) ||
            !native_nnue_features(root, BLACK, black, &black_count) ||
            !makhos_nnue_incremental_refresh(
                native_nnue_model,
                &root_acc,
                red,
                red_count,
                black,
                black_count
            )
        )
    ) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    memcpy(context->nnue_sums[0], root_acc.sums, sizeof(context->nnue_sums[0]));
#if MAKHOS_NNUE_U2
    memcpy(context->nnue_psqt[0], root_acc.psqt, sizeof(context->nnue_psqt[0]));
    context->nnue_pc[0][0] = root_acc.piece_count[0];
    context->nnue_pc[0][1] = root_acc.piece_count[1];
#endif
#else
    if (
        native_nnue_model == NULL ||
        !native_nnue_features(root, RED, red, &red_count) ||
        !native_nnue_features(root, BLACK, black, &black_count) ||
        !makhos_nnue_incremental_refresh(
            native_nnue_model,
            &context->nnue_stack[0],
            red,
            red_count,
            black,
            black_count
        )
    ) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
#endif
    memset(context->nnue_valid, 0, sizeof(context->nnue_valid));
    context->nnue_valid[0] = 1U;
#if MAKHOS_SPEEDPACK_V3B && MAKHOS_NNUE_FAST_AVX2
    context->nnue_slot[0] = 0U;
#endif
    ++context->nnue_refreshes;
    return true;
}

static bool native_nnue_perspective_delta(
    Position parent,
    Position child,
    uint8_t perspective,
    uint16_t removed[MAKHOS_NNUE_MAX_ACTIVE],
    uint32_t *removed_count,
    uint16_t added[MAKHOS_NNUE_MAX_ACTIVE],
    uint32_t *added_count
) {
    if (
        (perspective != RED && perspective != BLACK) ||
        parent.reversible_plies >= 80 || child.reversible_plies >= 80
    ) {
        set_error("NNUE delta position cannot be encoded");
        return false;
    }
    *removed_count = 0U;
    *added_count = 0U;
    uint32_t parent_occupied = parent.red | parent.black;
    uint32_t child_occupied = child.red | child.black;
    uint32_t changed =
        (parent.red ^ child.red) |
        (parent.black ^ child.black) |
        (parent.kings ^ child.kings);
#if MAKHOS_NNUE_U3
    uint32_t changed_orig = changed;
#endif
    while (changed != 0U) {
        int square = pop_lsb(&changed);
        uint32_t bit = UINT32_C(1) << square;
        if ((parent_occupied & bit) != 0U) {
            removed[(*removed_count)++] = native_nnue_piece_feature(
                parent, square, perspective);
        }
        if ((child_occupied & bit) != 0U) {
            added[(*added_count)++] = native_nnue_piece_feature(
                child, square, perspective);
        }
    }
    uint16_t parent_bucket = parent.reversible_plies == 0
        ? 0U
        : (uint16_t)(1U + parent.reversible_plies / 10U);
    uint16_t child_bucket = child.reversible_plies == 0
        ? 0U
        : (uint16_t)(1U + child.reversible_plies / 10U);
    if (parent_bucket != child_bucket) {
        removed[(*removed_count)++] = (uint16_t)(
            MAKHOS_NNUE_CLOCK_OFFSET + parent_bucket);
        added[(*added_count)++] = (uint16_t)(
            MAKHOS_NNUE_CLOCK_OFFSET + child_bucket);
    }
#if MAKHOS_NNUE_U3
    uint64_t seen_edges = 0U;
    uint32_t ch = changed_orig;
    while (ch != 0U) {
        int sq = pop_lsb(&ch);
        uint32_t csq = perspective == BLACK ? (uint32_t)sq : (uint32_t)(31 - sq);
        uint32_t ec = U3_CSQ_EDGE_COUNT[csq];
        for (uint32_t k = 0U; k < ec; ++k) {
            uint32_t e = U3_CSQ_EDGES[csq][k];
            uint64_t ebit = UINT64_C(1) << e;
            if ((seen_edges & ebit) != 0U) continue;
            seen_edges |= ebit;
            int pa = perspective == BLACK ? (int)U3_PAIR_A[e] : (31 - (int)U3_PAIR_A[e]);
            int pb = perspective == BLACK ? (int)U3_PAIR_B[e] : (31 - (int)U3_PAIR_B[e]);
            uint32_t ba = UINT32_C(1) << pa;
            uint32_t bb = UINT32_C(1) << pb;
            bool had_old = ((parent_occupied & ba) != 0U) && ((parent_occupied & bb) != 0U);
            bool has_new = ((child_occupied & ba) != 0U) && ((child_occupied & bb) != 0U);
            uint16_t old_f = 0U;
            uint16_t new_f = 0U;
            if (had_old) {
                uint16_t ca = native_nnue_piece_category(parent, pa, perspective);
                uint16_t cb = native_nnue_piece_category(parent, pb, perspective);
                old_f = (uint16_t)(MAKHOS_NNUE_PAIR_OFFSET + e * 16U + ca * 4U + cb);
            }
            if (has_new) {
                uint16_t ca = native_nnue_piece_category(child, pa, perspective);
                uint16_t cb = native_nnue_piece_category(child, pb, perspective);
                new_f = (uint16_t)(MAKHOS_NNUE_PAIR_OFFSET + e * 16U + ca * 4U + cb);
            }
            if (had_old && has_new && old_f == new_f) continue;
            if (had_old) removed[(*removed_count)++] = old_f;
            if (has_new) added[(*added_count)++] = new_f;
        }
    }
#endif
    return true;
}

static bool native_nnue_materialize_child(
    NativeSearchContext *context,
    Position child,
    int child_ply
) {
    if (MAKHOS_UNLIKELY(child_ply < 1 || child_ply > MAKHOS_SEARCH_MAX_PLY)) {
        set_error("NNUE child ply is invalid");
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    if (MAKHOS_UNLIKELY(child.reversible_plies >= 80)) {
#if MAKHOS_SPEEDPACK_V3 && MAKHOS_NNUE_FAST_AVX2
#if MAKHOS_SPEEDPACK_V3B
        context->nnue_slot[child_ply] = (uint8_t)child_ply;
#endif
        memset(context->nnue_sums[child_ply], 0, sizeof(context->nnue_sums[child_ply]));
#if MAKHOS_NNUE_U2
        memset(context->nnue_psqt[child_ply], 0, sizeof(context->nnue_psqt[child_ply]));
        context->nnue_pc[child_ply][0] = 0U;
        context->nnue_pc[child_ply][1] = 0U;
#endif
#else
        memset(&context->nnue_stack[child_ply], 0, sizeof(context->nnue_stack[child_ply]));
        context->nnue_stack[child_ply].magic = INCREMENTAL_ACCUMULATOR_MAGIC;
#endif
        return true;
    }
#if MAKHOS_NNUE_FAST_AVX2
#if MAKHOS_SPEEDPACK_V3
#if MAKHOS_SPEEDPACK_V3B
    const uint8_t parent_slot = context->nnue_slot[child_ply - 1];
    const int16_t *parent_sums_r = context->nnue_sums[parent_slot][0];
    const int16_t *parent_sums_b = context->nnue_sums[parent_slot][1];
#else
    const int16_t *parent_sums_r = context->nnue_sums[child_ply - 1][0];
    const int16_t *parent_sums_b = context->nnue_sums[child_ply - 1][1];
#endif
    int16_t *child_sums_r = context->nnue_sums[child_ply][0];
    int16_t *child_sums_b = context->nnue_sums[child_ply][1];
#if MAKHOS_NNUE_U2
#if MAKHOS_SPEEDPACK_V3B
    const int32_t *parent_psqt_r = context->nnue_psqt[parent_slot][0];
    const int32_t *parent_psqt_b = context->nnue_psqt[parent_slot][1];
#else
    const int32_t *parent_psqt_r = context->nnue_psqt[child_ply - 1][0];
    const int32_t *parent_psqt_b = context->nnue_psqt[child_ply - 1][1];
#endif
    int32_t *child_psqt_r = context->nnue_psqt[child_ply][0];
    int32_t *child_psqt_b = context->nnue_psqt[child_ply][1];
#endif
#else
    const MakhosNnueAccumulator *parent_acc = &context->nnue_stack[child_ply - 1];
    MakhosNnueAccumulator *child_acc = &context->nnue_stack[child_ply];
#endif
    Position parent = context->line[child_ply - 1];
#if MAKHOS_NNUE_U3
    if (MAKHOS_UNLIKELY(parent.reversible_plies >= 80)) {
        set_error("NNUE delta position cannot be encoded");
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    uint16_t rem_r[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t add_r[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t rem_b[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t add_b[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t rc = 0U;
    uint32_t ac = 0U;
#if MAKHOS_SPEEDPACK_V3B
    uint32_t child_occ = 0U;
    u3_compute_dual_delta(
        &context->line[child_ply - 1],
        &child,
        rem_r, rem_b, &rc,
        add_r, add_b, &ac,
        &child_occ
    );
    if (rc == 0U && ac == 0U) {
        context->nnue_slot[child_ply] = parent_slot;
        context->nnue_valid[child_ply] = 1U;
        ++context->nnue_updates;
        return true;
    }
#else
    uint32_t parent_occ = parent.red | parent.black;
    uint32_t child_occ = child.red | child.black;
    uint32_t changed =
        (parent.red ^ child.red) |
        (parent.black ^ child.black) |
        (parent.kings ^ child.kings);
    uint64_t touched_edges = 0U;
    while (changed != 0U) {
        int sq = pop_lsb(&changed);
        uint32_t bit = UINT32_C(1) << sq;
        touched_edges |= U3_SQ_EDGE_MASK[sq];
        if ((parent_occ & bit) != 0U) {
            uint16_t bc = u3_black_cat(parent, sq);
            rem_b[rc] = (uint16_t)(bc * 32U + (uint16_t)sq);
            rem_r[rc] = (uint16_t)((bc ^ 2U) * 32U + (uint16_t)(31 - sq));
            ++rc;
        }
        if ((child_occ & bit) != 0U) {
            uint16_t bc = u3_black_cat(child, sq);
            add_b[ac] = (uint16_t)(bc * 32U + (uint16_t)sq);
            add_r[ac] = (uint16_t)((bc ^ 2U) * 32U + (uint16_t)(31 - sq));
            ++ac;
        }
    }
    uint16_t parent_bucket = parent.reversible_plies == 0
        ? 0U
        : (uint16_t)(1U + parent.reversible_plies / 10U);
    uint16_t child_bucket = child.reversible_plies == 0
        ? 0U
        : (uint16_t)(1U + child.reversible_plies / 10U);
    if (parent_bucket != child_bucket) {
        uint16_t rclk = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + parent_bucket);
        uint16_t aclk = (uint16_t)(MAKHOS_NNUE_CLOCK_OFFSET + child_bucket);
        rem_b[rc] = rclk;
        rem_r[rc] = rclk;
        ++rc;
        add_b[ac] = aclk;
        add_r[ac] = aclk;
        ++ac;
    }
    while (touched_edges != 0U) {
        uint32_t e = u3_pop_lsb64(&touched_edges);
        int pa = (int)U3_PAIR_A[e];
        int pb = (int)U3_PAIR_B[e];
        uint32_t ba = UINT32_C(1) << pa;
        uint32_t bb = UINT32_C(1) << pb;
        bool had_old = ((parent_occ & ba) != 0U) && ((parent_occ & bb) != 0U);
        bool has_new = ((child_occ & ba) != 0U) && ((child_occ & bb) != 0U);
        uint16_t oca = 0U, ocb = 0U, nca = 0U, ncb = 0U;
        if (had_old) {
            oca = u3_black_cat(parent, pa);
            ocb = u3_black_cat(parent, pb);
        }
        if (has_new) {
            nca = u3_black_cat(child, pa);
            ncb = u3_black_cat(child, pb);
        }
        if (had_old && has_new && oca == nca && ocb == ncb) continue;
        uint32_t b_base = MAKHOS_NNUE_PAIR_OFFSET + e * 16U;
        uint32_t r_base = MAKHOS_NNUE_PAIR_OFFSET + (48U - e) * 16U;
        if (had_old) {
            rem_b[rc] = (uint16_t)(b_base + oca * 4U + ocb);
            rem_r[rc] = (uint16_t)(r_base + (ocb ^ 2U) * 4U + (oca ^ 2U));
            ++rc;
        }
        if (has_new) {
            add_b[ac] = (uint16_t)(b_base + nca * 4U + ncb);
            add_r[ac] = (uint16_t)(r_base + (ncb ^ 2U) * 4U + (nca ^ 2U));
            ++ac;
        }
    }
#endif
#if MAKHOS_SPEEDPACK_V3
#if defined(MAKHOS_HAS_NNUE_DUAL_UPDATE) && MAKHOS_HAS_NNUE_DUAL_UPDATE
    update_accumulator_dual_fast_avx2(
        &native_nnue_model->scalar,
        parent_sums_r, child_sums_r,
        parent_sums_b, child_sums_b,
        rem_r, rem_b, rc,
        add_r, add_b, ac,
        parent_psqt_r, child_psqt_r,
        parent_psqt_b, child_psqt_b);
#else
    update_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        parent_sums_r, child_sums_r,
        rem_r, rc, add_r, ac);
    update_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        parent_sums_b, child_sums_b,
        rem_b, rc, add_b, ac);
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        int32_t psqt0 = parent_psqt_r[b];
        int32_t psqt1 = parent_psqt_b[b];
        for (uint32_t i = 0U; i < rc; ++i) {
            psqt0 -= native_nnue_model->scalar.psqt_weights[rem_r[i]][b];
            psqt1 -= native_nnue_model->scalar.psqt_weights[rem_b[i]][b];
        }
        for (uint32_t i = 0U; i < ac; ++i) {
            psqt0 += native_nnue_model->scalar.psqt_weights[add_r[i]][b];
            psqt1 += native_nnue_model->scalar.psqt_weights[add_b[i]][b];
        }
        child_psqt_r[b] = psqt0;
        child_psqt_b[b] = psqt1;
    }
#endif
    uint8_t child_pc = (uint8_t)count_bits(child_occ);
    context->nnue_pc[child_ply][0] = child_pc;
    context->nnue_pc[child_ply][1] = child_pc;
#else
    update_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        parent_acc->sums[0],
        child_acc->sums[0],
        rem_r, rc, add_r, ac);
    update_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        parent_acc->sums[1],
        child_acc->sums[1],
        rem_b, rc, add_b, ac);
    for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
        int32_t psqt0 = parent_acc->psqt[0][b];
        int32_t psqt1 = parent_acc->psqt[1][b];
        for (uint32_t i = 0U; i < rc; ++i) {
            psqt0 -= native_nnue_model->scalar.psqt_weights[rem_r[i]][b];
            psqt1 -= native_nnue_model->scalar.psqt_weights[rem_b[i]][b];
        }
        for (uint32_t i = 0U; i < ac; ++i) {
            psqt0 += native_nnue_model->scalar.psqt_weights[add_r[i]][b];
            psqt1 += native_nnue_model->scalar.psqt_weights[add_b[i]][b];
        }
        child_acc->psqt[0][b] = psqt0;
        child_acc->psqt[1][b] = psqt1;
    }
    uint8_t child_pc = (uint8_t)count_bits(child_occ);
    child_acc->piece_count[0] = child_pc;
    child_acc->piece_count[1] = child_pc;
#endif
#else
    uint16_t removed[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t added[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t removed_count;
    uint32_t added_count;
    if (
        !native_nnue_perspective_delta(
            parent,
            child,
            RED,
            removed,
            &removed_count,
            added,
            &added_count
        )
    ) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
#if MAKHOS_SPEEDPACK_V3
    update_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        parent_sums_r,
        child_sums_r,
        removed,
        removed_count,
        added,
        added_count
    );
#if MAKHOS_NNUE_U2
    {
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            int32_t psqt0 = parent_psqt_r[b];
            for (uint32_t i = 0U; i < removed_count; ++i) psqt0 -= native_nnue_model->scalar.psqt_weights[removed[i]][b];
            for (uint32_t i = 0U; i < added_count; ++i) psqt0 += native_nnue_model->scalar.psqt_weights[added[i]][b];
            child_psqt_r[b] = psqt0;
        }
#if MAKHOS_SPEEDPACK_V3B
        context->nnue_pc[child_ply][0] = (uint8_t)((int)context->nnue_pc[parent_slot][0] + (int)added_count - (int)removed_count);
#else
        context->nnue_pc[child_ply][0] = (uint8_t)((int)context->nnue_pc[child_ply - 1][0] + (int)added_count - (int)removed_count);
#endif
    }
#endif
#else
    update_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        parent_acc->sums[0],
        child_acc->sums[0],
        removed,
        removed_count,
        added,
        added_count
    );
#if MAKHOS_NNUE_U2
    {
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            int32_t psqt0 = parent_acc->psqt[0][b];
            for (uint32_t i = 0U; i < removed_count; ++i) psqt0 -= native_nnue_model->scalar.psqt_weights[removed[i]][b];
            for (uint32_t i = 0U; i < added_count; ++i) psqt0 += native_nnue_model->scalar.psqt_weights[added[i]][b];
            child_acc->psqt[0][b] = psqt0;
        }
        child_acc->piece_count[0] = (uint8_t)((int)parent_acc->piece_count[0] + (int)added_count - (int)removed_count);
    }
#endif
#endif
    if (
        !native_nnue_perspective_delta(
            parent,
            child,
            BLACK,
            removed,
            &removed_count,
            added,
            &added_count
        )
    ) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
#if MAKHOS_SPEEDPACK_V3
    update_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        parent_sums_b,
        child_sums_b,
        removed,
        removed_count,
        added,
        added_count
    );
#if MAKHOS_NNUE_U2
    {
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            int32_t psqt1 = parent_psqt_b[b];
            for (uint32_t i = 0U; i < removed_count; ++i) psqt1 -= native_nnue_model->scalar.psqt_weights[removed[i]][b];
            for (uint32_t i = 0U; i < added_count; ++i) psqt1 += native_nnue_model->scalar.psqt_weights[added[i]][b];
            child_psqt_b[b] = psqt1;
        }
#if MAKHOS_SPEEDPACK_V3B
        context->nnue_pc[child_ply][1] = (uint8_t)((int)context->nnue_pc[parent_slot][1] + (int)added_count - (int)removed_count);
#else
        context->nnue_pc[child_ply][1] = (uint8_t)((int)context->nnue_pc[child_ply - 1][1] + (int)added_count - (int)removed_count);
#endif
    }
#endif
#else
    update_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        parent_acc->sums[1],
        child_acc->sums[1],
        removed,
        removed_count,
        added,
        added_count
    );
#if MAKHOS_NNUE_U2
    {
        for (size_t b = 0U; b < OUTPUT_BUCKETS; ++b) {
            int32_t psqt1 = parent_acc->psqt[1][b];
            for (uint32_t i = 0U; i < removed_count; ++i) psqt1 -= native_nnue_model->scalar.psqt_weights[removed[i]][b];
            for (uint32_t i = 0U; i < added_count; ++i) psqt1 += native_nnue_model->scalar.psqt_weights[added[i]][b];
            child_acc->psqt[1][b] = psqt1;
        }
        child_acc->piece_count[1] = (uint8_t)((int)parent_acc->piece_count[1] + (int)added_count - (int)removed_count);
    }
#endif
#endif
#endif
#if !MAKHOS_SPEEDPACK_V3
    child_acc->model_instance = parent_acc->model_instance;
    child_acc->valid = 1U;
#endif
#if MAKHOS_SPEEDPACK_V3B
    context->nnue_slot[child_ply] = (uint8_t)child_ply;
#endif
    context->nnue_valid[child_ply] = 1U;
    ++context->nnue_updates;
    return true;
#else
    MakhosNnueAccumulator candidate = context->nnue_stack[child_ply - 1];
    Position parent = context->line[child_ply - 1];
    uint16_t removed[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t added[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t removed_count;
    uint32_t added_count;
    if (
        !native_nnue_perspective_delta(
            parent,
            child,
            RED,
            removed,
            &removed_count,
            added,
            &added_count
        ) ||
        !makhos_nnue_avx2_update(
            native_nnue_model,
            &candidate,
            RED,
            removed,
            removed_count,
            added,
            added_count
        ) ||
        !native_nnue_perspective_delta(
            parent,
            child,
            BLACK,
            removed,
            &removed_count,
            added,
            &added_count
        ) ||
        !makhos_nnue_avx2_update(
            native_nnue_model,
            &candidate,
            BLACK,
            removed,
            removed_count,
            added,
            added_count
        )
    ) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    context->nnue_stack[child_ply] = candidate;
    context->nnue_valid[child_ply] = 1U;
    ++context->nnue_updates;
    return true;
#endif
}

#if MAKHOS_SPEEDPACK_V3B
static MAKHOS_NOINLINE bool native_nnue_ensure_accumulator_slow(
    NativeSearchContext *context,
    int ply
) {
    if (MAKHOS_UNLIKELY(ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY)) {
        set_error("NNUE accumulator ply is invalid");
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    int first = ply;
    while (first > 0 && !context->nnue_valid[first]) {
        --first;
    }
    if (MAKHOS_UNLIKELY(!context->nnue_valid[first])) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    for (int p = first + 1; p <= ply; ++p) {
        if (MAKHOS_UNLIKELY(!native_nnue_materialize_child(context, context->line[p], p))) {
            context->allocation_failed = true;
            context->stopped = true;
            return false;
        }
    }
    return true;
}

static inline bool native_nnue_ensure_accumulator(
    NativeSearchContext *context,
    int ply
) {
    if (MAKHOS_LIKELY(ply >= 0 && ply <= MAKHOS_SEARCH_MAX_PLY && context->nnue_valid[ply])) {
        return true;
    }
    return native_nnue_ensure_accumulator_slow(context, ply);
}
#else
static bool native_nnue_ensure_accumulator(
    NativeSearchContext *context,
    int ply
) {
    if (ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY) {
        set_error("NNUE accumulator ply is invalid");
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    if (context->nnue_valid[ply]) return true;
    if (
        ply == 0 ||
        !native_nnue_ensure_accumulator(context, ply - 1) ||
        !native_nnue_materialize_child(context, context->line[ply], ply)
    ) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    return true;
}
#endif

static bool native_nnue_prepare_child(
    NativeSearchContext *context,
    Position child,
    int child_ply
) {
    (void)child;
    if (child_ply < 1 || child_ply > MAKHOS_SEARCH_MAX_PLY) {
        set_error("NNUE child ply is invalid");
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    context->nnue_valid[child_ply] = 0U;
    return true;
}

#if MAKHOS_NNUE_FAST_AVX2
#if MAKHOS_NNUE_U2
enum { MAKHOS_NNUE_ATANH_LUT_SIZE = 16343 };
#define MAKHOS_NNUE_OUTPUT_DENOM 16384.0
#else
enum { MAKHOS_NNUE_ATANH_LUT_SIZE = 24323 };
#define MAKHOS_NNUE_OUTPUT_DENOM (127.0 * 192.0)
#endif
static int16_t native_nnue_atanh_lut[MAKHOS_NNUE_ATANH_LUT_SIZE];

static void native_nnue_init_atanh_lut(void) {
    for (int s = 0; s < MAKHOS_NNUE_ATANH_LUT_SIZE; ++s) {
        const double normalized = (double)s / MAKHOS_NNUE_OUTPUT_DENOM;
        const double centipawns = 600.0 * atanh(normalized);
        native_nnue_atanh_lut[s] = (int16_t)floor(centipawns + 0.5);
    }
}

static inline int native_nnue_score_from_sum(int32_t output_sum) {
    if (output_sum >= MAKHOS_NNUE_ATANH_LUT_SIZE) return MAKHOS_NNUE_CP_CLIP;
    if (output_sum <= -MAKHOS_NNUE_ATANH_LUT_SIZE) return -MAKHOS_NNUE_CP_CLIP;
    return output_sum >= 0
        ? (int)native_nnue_atanh_lut[output_sum]
        : -(int)native_nnue_atanh_lut[-output_sum];
}
#else
static int native_nnue_score_from_sum(int32_t output_sum) {
#if MAKHOS_NNUE_U2
    const double normalized = (double)output_sum / 16384.0;
#else
    const double normalized = (double)output_sum / (127.0 * 192.0);
#endif
    const double normalized_clip = 0.9974579674738373; /* tanh(2000 / 600) */
    if (normalized >= normalized_clip) return MAKHOS_NNUE_CP_CLIP;
    if (normalized <= -normalized_clip) return -MAKHOS_NNUE_CP_CLIP;
    const double centipawns = 600.0 * atanh(normalized);
    return centipawns >= 0.0
        ? (int)floor(centipawns + 0.5)
        : (int)ceil(centipawns - 0.5);
}
#endif

static int native_nnue_evaluate(
    NativeSearchContext *context,
    Position position,
    uint8_t perspective,
    int ply
) {
    if (position.reversible_plies >= 80) return 0;
    int32_t output_sum = 0;
#if MAKHOS_NNUE_FAST_AVX2
    if (
        MAKHOS_UNLIKELY(
            context == NULL || ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY ||
            (perspective != RED && perspective != BLACK) ||
            !native_nnue_ensure_accumulator(context, ply)
        )
    ) {
        if (context != NULL) {
            context->allocation_failed = true;
            context->stopped = true;
        }
        return 0;
    }
    const int first = perspective == RED ? 0 : 1;
    const int second = first ^ 1;
#if MAKHOS_SPEEDPACK_V3
#if MAKHOS_SPEEDPACK_V3B
    const uint8_t eval_slot = context->nnue_slot[ply];
#else
    const int eval_slot = ply;
#endif
#if MAKHOS_NNUE_U2
    const size_t bucket = u2_piece_bucket(context->nnue_pc[eval_slot][first]);
#endif
#if MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2
    output_sum = evaluate_accumulator_sums_sparse_avx2(
        native_nnue_model,
        context->nnue_sums[eval_slot][first],
        context->nnue_sums[eval_slot][second],
        bucket,
        context->nnue_psqt[eval_slot][first][bucket],
        context->nnue_psqt[eval_slot][second][bucket]
    );
#else
    output_sum = evaluate_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        context->nnue_sums[eval_slot][first],
        context->nnue_sums[eval_slot][second]
#if MAKHOS_NNUE_U2
        ,
        bucket,
        context->nnue_psqt[eval_slot][first][bucket],
        context->nnue_psqt[eval_slot][second][bucket]
#endif
    );
#endif
#else
#if MAKHOS_NNUE_U2
    const size_t bucket = u2_piece_bucket(context->nnue_stack[ply].piece_count[first]);
#endif
#if MAKHOS_NNUE_SPARSE_L1 && MAKHOS_NNUE_U2
    output_sum = evaluate_accumulator_sums_sparse_avx2(
        native_nnue_model,
        context->nnue_stack[ply].sums[first],
        context->nnue_stack[ply].sums[second],
        bucket,
        context->nnue_stack[ply].psqt[first][bucket],
        context->nnue_stack[ply].psqt[second][bucket]
    );
#else
    output_sum = evaluate_accumulator_sums_fast_avx2(
        &native_nnue_model->scalar,
        context->nnue_stack[ply].sums[first],
        context->nnue_stack[ply].sums[second]
#if MAKHOS_NNUE_U2
        ,
        bucket,
        context->nnue_stack[ply].psqt[first][bucket],
        context->nnue_stack[ply].psqt[second][bucket]
#endif
    );
#endif
#endif
#else
    if (
        context == NULL || ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY ||
        !native_nnue_ensure_accumulator(context, ply) ||
        !makhos_nnue_avx2_eval(
            native_nnue_model,
            &context->nnue_stack[ply],
            perspective,
            &output_sum
        )
    ) {
        if (context != NULL) {
            context->allocation_failed = true;
            context->stopped = true;
        }
        return 0;
    }
#endif
#if MAKHOS_NNUE_PARITY_GUARD
    uint16_t red[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t black[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t red_count = 0U;
    uint32_t black_count = 0U;
    int32_t refreshed_sum = 0;
    if (
        !native_nnue_features(position, RED, red, &red_count) ||
        !native_nnue_features(position, BLACK, black, &black_count) ||
        !makhos_nnue_incremental_eval_full(
            native_nnue_model,
            red,
            red_count,
            black,
            black_count,
            perspective,
            &refreshed_sum
        ) ||
        refreshed_sum != output_sum
    ) {
        set_error("NNUE search accumulator differs from full refresh");
        context->allocation_failed = true;
        context->stopped = true;
        return 0;
    }
#endif
    ++context->nnue_evaluations;
    return native_nnue_score_from_sum(output_sum);
}

#if MAKHOS_SPEEDPACK_V3B
static int native_nnue_evaluate_leaf_ptr(
    NativeSearchContext *context,
    const Position *position,
    uint8_t perspective,
    int ply
) {
#if defined(MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL) && MAKHOS_HAS_NNUE_LEAF_DELTA_EVAL && MAKHOS_NNUE_FAST_AVX2 && MAKHOS_NNUE_U3 && MAKHOS_NNUE_U2 && MAKHOS_NNUE_SPARSE_L1
    if (position->reversible_plies >= 80) return 0;
    if (
        MAKHOS_UNLIKELY(
            context == NULL || ply < 0 || ply > MAKHOS_SEARCH_MAX_PLY ||
            (perspective != RED && perspective != BLACK)
        )
    ) {
        if (context != NULL) {
            context->allocation_failed = true;
            context->stopped = true;
        }
        return 0;
    }
    const int first = perspective == RED ? 0 : 1;
    const int second = first ^ 1;
    int32_t output_sum = 0;
    if (context->nnue_valid[ply]) {
        const uint8_t slot = context->nnue_slot[ply];
        const size_t bucket = u2_piece_bucket(context->nnue_pc[slot][first]);
        output_sum = evaluate_accumulator_sums_sparse_avx2(
            native_nnue_model,
            context->nnue_sums[slot][first],
            context->nnue_sums[slot][second],
            bucket,
            context->nnue_psqt[slot][first][bucket],
            context->nnue_psqt[slot][second][bucket]
        );
    } else {
        if (MAKHOS_UNLIKELY(ply == 0 || !native_nnue_ensure_accumulator(context, ply - 1))) {
            context->allocation_failed = true;
            context->stopped = true;
            return 0;
        }
        const Position *parent = &context->line[ply - 1];
        if (MAKHOS_UNLIKELY(parent->reversible_plies >= 80)) {
            set_error("NNUE delta position cannot be encoded");
            context->allocation_failed = true;
            context->stopped = true;
            return 0;
        }
        uint16_t rem_r[MAKHOS_NNUE_MAX_ACTIVE];
        uint16_t add_r[MAKHOS_NNUE_MAX_ACTIVE];
        uint16_t rem_b[MAKHOS_NNUE_MAX_ACTIVE];
        uint16_t add_b[MAKHOS_NNUE_MAX_ACTIVE];
        uint32_t rc = 0U;
        uint32_t ac = 0U;
        uint32_t child_occ = 0U;
        u3_compute_dual_delta(
            parent,
            position,
            rem_r, rem_b, &rc,
            add_r, add_b, &ac,
            &child_occ
        );
        const uint8_t pslot = context->nnue_slot[ply - 1];
        const size_t bucket = u2_piece_bucket((uint8_t)count_bits(child_occ));
        if (rc == 0U && ac == 0U) {
            output_sum = evaluate_accumulator_sums_sparse_avx2(
                native_nnue_model,
                context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second],
                bucket,
                context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]
            );
        } else {
            const uint16_t *rem_first = first == 0 ? rem_r : rem_b;
            const uint16_t *add_first = first == 0 ? add_r : add_b;
            const uint16_t *rem_second = first == 0 ? rem_b : rem_r;
            const uint16_t *add_second = first == 0 ? add_b : add_r;
            output_sum = evaluate_leaf_delta_fast_avx2(
                native_nnue_model,
                context->nnue_sums[pslot][first],
                context->nnue_sums[pslot][second],
                rem_first, rc, add_first, ac,
                rem_second, rc, add_second, ac,
                bucket,
                context->nnue_psqt[pslot][first][bucket],
                context->nnue_psqt[pslot][second][bucket]
            );
            ++context->nnue_updates;
        }
    }
#if MAKHOS_NNUE_PARITY_GUARD
    uint16_t red[MAKHOS_NNUE_MAX_ACTIVE];
    uint16_t black[MAKHOS_NNUE_MAX_ACTIVE];
    uint32_t red_count = 0U;
    uint32_t black_count = 0U;
    int32_t refreshed_sum = 0;
    if (
        !native_nnue_features(*position, RED, red, &red_count) ||
        !native_nnue_features(*position, BLACK, black, &black_count) ||
        !makhos_nnue_incremental_eval_full(
            native_nnue_model,
            red,
            red_count,
            black,
            black_count,
            perspective,
            &refreshed_sum
        ) ||
        refreshed_sum != output_sum
    ) {
        set_error("NNUE leaf evaluator differs from full refresh");
        context->allocation_failed = true;
        context->stopped = true;
        return 0;
    }
#endif
    ++context->nnue_evaluations;
    return native_nnue_score_from_sum(output_sum);
#else
    return native_nnue_evaluate(context, *position, perspective, ply);
#endif
}
#endif
#endif

#if MAKHOS_NATIVE_ROOT_PVS_SMP
#define MAKHOS_NATIVE_ROOT_PVS_MAX_THREADS 12
#define MAKHOS_NATIVE_ROOT_PVS_MAX_HELPERS \
    (MAKHOS_NATIVE_ROOT_PVS_MAX_THREADS - 1)

struct NativeRootPvsControl {
    atomic_bool stop;
};

typedef struct {
    uint32_t requested_threads;
    uint32_t effective_threads;
    uint32_t active_helpers;
    uint32_t completed_depth;
    uint32_t attempted_depth;
    uint32_t main_hash_power;
    uint32_t helper_hash_power;
    uint32_t shadow_iterations;
    uint64_t allocated_tt_bytes;
    uint64_t main_nodes;
    uint64_t helper_nodes;
    uint64_t scout_tasks_started;
    uint64_t scout_tasks_completed;
    uint64_t scout_fail_highs;
    uint64_t scout_ready_before_main;
    uint64_t scout_ready_fail_highs;
    uint64_t scout_ready_above_current_alpha;
    uint64_t scout_tasks_aborted;
    uint64_t worker_failures;
    uint64_t main_wait_us;
} MakhosRootPvsStats;

typedef struct {
    NativeRootPvsHandle *owner;
    uint32_t index;
    uint64_t tasks_started;
    uint64_t tasks_completed;
    uint64_t fail_highs;
    uint64_t tasks_aborted;
    uint64_t failures;
} NativeRootPvsWorker;

struct NativeRootPvsHandle {
    NativeRootPvsControl control;
    atomic_bool shutdown;
    NativeSearchContext main_context;
    NativeSearchContext helpers[MAKHOS_NATIVE_ROOT_PVS_MAX_HELPERS];
    NativeRootPvsWorker workers[MAKHOS_NATIVE_ROOT_PVS_MAX_HELPERS];
    MakhosOsEvent start_events[MAKHOS_NATIVE_ROOT_PVS_MAX_HELPERS];
    MakhosOsEvent done_events[MAKHOS_NATIVE_ROOT_PVS_MAX_HELPERS];
    MakhosOsThread worker_threads[MAKHOS_NATIVE_ROOT_PVS_MAX_HELPERS];
    Position task_root;
    Move task_moves[MAX_MOVES];
    atomic_uint task_states[MAX_MOVES];
    int32_t task_scores[MAX_MOVES];
    uint32_t task_move_count;
    uint32_t active_helpers;
    int task_depth;
    int task_alpha;
    uint32_t requested_threads;
    uint32_t effective_threads;
    uint32_t helper_count;
    uint32_t allocated_helpers;
    uint32_t created_helpers;
    int main_hash_power;
    int helper_hash_power;
    bool main_allocated;
    bool running;
    MakhosRootPvsStats stats;
};
#endif

#if MAKHOS_NATIVE_LAZY_SMP
struct NativeLazySmpControl {
#if MAKHOS_PERSISTENT_SMP_POOL
    _Alignas(64) atomic_bool stop;
#else
    atomic_bool stop;
#endif
    double deadline;
#if MAKHOS_SPEEDPACK_V3B
    int64_t deadline_ticks;
#endif
    bool has_deadline;
};
#endif

#if MAKHOS_NATIVE_LAZY_SMP
/* Server-class limits: Threads up to 1024 and any Hash from 4096 entries
 * to 2^36 entries (2.5 TiB of 40-byte entries). */
#define MAKHOS_NATIVE_LAZY_SMP_MAX_THREADS 1024
#define MAKHOS_NATIVE_LAZY_SMP_MIN_TT_ENTRIES ((uint64_t)1 << 12)
#define MAKHOS_NATIVE_LAZY_SMP_MAX_TT_ENTRIES ((uint64_t)1 << 36)
/* A TT at least this large is zeroed by several threads. */
#define MAKHOS_NATIVE_LAZY_SMP_PARALLEL_CLEAR_BYTES ((size_t)64 << 20)
#define MAKHOS_NATIVE_LAZY_SMP_MAX_CLEAR_THREADS 64

/* Per-worker counters come from makhos_lazy_smp_worker_stats. */
typedef struct {
    uint32_t requested_threads;
    uint32_t completed_threads;
    uint64_t aggregate_nodes;
    uint64_t leader_nodes;
    uint32_t leader_depth;
} MakhosLazySmpStats;

typedef struct NativeLazySmpJob NativeLazySmpJob;

typedef struct {
    NativeLazySmpControl control;
    NativeSearchContext *workers;
    NativeLazySmpJob *jobs;
    MakhosOsThread *thread_handles;
    uint64_t *worker_nodes;
    uint32_t *worker_depth;
    MakhosLazySmpStats stats;
    uint32_t threads;
    bool running;
#if MAKHOS_PERSISTENT_SMP_POOL
    MakhosOsMutex pool_lock;
    MakhosOsCond pool_wake_cv;
    MakhosOsCond pool_done_cv;
    bool pool_sync_initialized;
    uint64_t pool_epoch;
    uint32_t pool_active_helpers;
    uint32_t pool_created_helpers;
    bool pool_shutdown;
    Position pool_root;
    int pool_max_depth;
    int pool_no_progress_plies;
    int pool_repetition_limit;
    const MakhosHistoryEntry *pool_history;
    uint32_t pool_history_count;
    double pool_common_start;
    uint8_t pool_generation;
#endif
} NativeLazySmpHandle;
#endif

#if MAKHOS_SEARCH_TELEMETRY
#define SEARCH_TELEMETRY_INC(context, field) (++(context)->telemetry.field)
#define SEARCH_TELEMETRY_ADD(context, field, value) \
    ((context)->telemetry.field += (uint64_t)(value))
#else
#define SEARCH_TELEMETRY_INC(context, field) ((void)0)
#define SEARCH_TELEMETRY_ADD(context, field, value) ((void)0)
#endif

#if MAKHOS_IIR_CENSUS
static void record_iir_census(
    NativeSearchContext *context,
    int depth,
    int alpha,
    int beta,
    int ply,
    const Move *tt_move,
    bool has_capture
) {
    MakhosIirCensusTelemetry *telemetry = &context->iir_census_telemetry;
    ++telemetry->post_tt_nodes;
    if (ply <= 0 || depth < 4) return;

    bool full_window = beta - alpha > 1;
    ++telemetry->eligible_nodes;
    telemetry->depth_ge6_nodes += depth >= 6;
    telemetry->full_window_nodes += full_window;
    telemetry->null_window_nodes += !full_window;
    telemetry->capture_nodes += has_capture;
    telemetry->quiet_nodes += !has_capture;
    if (tt_move != NULL) {
        ++telemetry->with_tt_move;
        return;
    }

    ++telemetry->without_tt_move;
    telemetry->missing_full_window += full_window;
    telemetry->missing_null_window += !full_window;
    telemetry->missing_capture += has_capture;
    telemetry->missing_quiet += !has_capture;
    telemetry->missing_depth4 += depth == 4;
    telemetry->missing_depth5 += depth == 5;
    telemetry->missing_depth6_plus += depth >= 6;
    telemetry->missing_depth_sum += (uint64_t)depth;
}
#endif

static inline size_t native_tt_index(
    const NativeSearchContext *context,
    uint64_t key
) {
#if MAKHOS_TT_CLUSTER16
    size_t clusters = context->tt_count >> 2;
    size_t cluster;
#if MAKHOS_NATIVE_LAZY_SMP
    if (!context->tt_power_of_two) {
        cluster = (size_t)(
            ((unsigned __int128)key * (unsigned __int128)clusters)
            >> 64
        );
    } else
#endif
    {
        cluster = (size_t)(key & (clusters - 1U));
    }
    return cluster << 2;
#else
#if MAKHOS_NATIVE_LAZY_SMP
    /* A free-size Hash maps the key by its multiply-high product; a
     * power-of-two Hash keeps the mask, so one thread replays the private-TT
     * search node for node. */
    if (!context->tt_power_of_two) {
        return (size_t)(
            ((unsigned __int128)key * (unsigned __int128)context->tt_count)
            >> 64
        );
    }
#endif
    return (size_t)(key & (context->tt_count - 1));
#endif
}

#if MAKHOS_TT_CLUSTER16
static inline uint16_t encode_tt16_move(const Move *move) {
    if (move == NULL || move->path_len == 0) return 0U;
    uint32_t from = (uint32_t)(move->path[0] & 31U);
    uint32_t to = (uint32_t)(move->path[move->path_len - 1] & 31U);
    uint32_t cap = move->capture_count < 7U ? (uint32_t)move->capture_count : 7U;
    uint32_t h = (uint32_t)(move->promotes != 0);
    for (uint8_t i = 0; i < move->capture_count; ++i) {
        h = h * 33U + (uint32_t)(move->captured[i] + 1U);
    }
    uint16_t sig = (uint16_t)(from | (to << 5) | (cap << 10) | ((h & 7U) << 13));
    return sig == 0U ? 0x2000U : sig;
}
#endif

#if MAKHOS_SPEEDPACK_V3
#if defined(_WIN32)
static INIT_ONCE makhos_lp_once = INIT_ONCE_STATIC_INIT;
static size_t makhos_lp_min_bytes = 0U;

static BOOL CALLBACK makhos_init_large_pages_cb(
    PINIT_ONCE once,
    PVOID param,
    PVOID *ctx
) {
    (void)once;
    (void)param;
    (void)ctx;
    SIZE_T min_lp = GetLargePageMinimum();
    if (min_lp == 0U) return TRUE;
    /* Load advapi32 dynamically so static DLL imports stay KERNEL32.dll-only. */
    HMODULE advapi = LoadLibraryA("advapi32.dll");
    if (advapi == NULL) return TRUE;
    typedef BOOL (WINAPI *OpenProcessTokenFn)(HANDLE, DWORD, PHANDLE);
    typedef BOOL (WINAPI *LookupPrivilegeValueAFn)(LPCSTR, LPCSTR, PLUID);
    typedef BOOL (WINAPI *AdjustTokenPrivilegesFn)(
        HANDLE, BOOL, PTOKEN_PRIVILEGES, DWORD, PTOKEN_PRIVILEGES, PDWORD
    );
    OpenProcessTokenFn pOpenProcessToken = NULL;
    LookupPrivilegeValueAFn pLookupPrivilegeValueA = NULL;
    AdjustTokenPrivilegesFn pAdjustTokenPrivileges = NULL;
    FARPROC fp_open = GetProcAddress(advapi, "OpenProcessToken");
    FARPROC fp_lookup = GetProcAddress(advapi, "LookupPrivilegeValueA");
    FARPROC fp_adjust = GetProcAddress(advapi, "AdjustTokenPrivileges");
    memcpy(&pOpenProcessToken, &fp_open, sizeof(pOpenProcessToken));
    memcpy(&pLookupPrivilegeValueA, &fp_lookup, sizeof(pLookupPrivilegeValueA));
    memcpy(&pAdjustTokenPrivileges, &fp_adjust, sizeof(pAdjustTokenPrivileges));
    if (pOpenProcessToken && pLookupPrivilegeValueA && pAdjustTokenPrivileges) {
        HANDLE token = NULL;
        if (pOpenProcessToken(
            GetCurrentProcess(),
            TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY,
            &token
        )) {
            TOKEN_PRIVILEGES tp;
            memset(&tp, 0, sizeof(tp));
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            if (pLookupPrivilegeValueA(NULL, "SeLockMemoryPrivilege", &tp.Privileges[0].Luid)) {
                SetLastError(0);
                if (
                    pAdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL) &&
                    GetLastError() == ERROR_SUCCESS
                ) {
                    makhos_lp_min_bytes = (size_t)min_lp;
                }
            }
            CloseHandle(token);
        }
    }
    FreeLibrary(advapi);
    return TRUE;
}

static void *alloc_tt_large_or_aligned64(
    size_t count,
    size_t elem_size,
    bool *used_large_pages
) {
    *used_large_pages = false;
    if (elem_size != 0U && count > SIZE_MAX / elem_size) return NULL;
    size_t bytes = count * elem_size;
    if (bytes == 0U) return NULL;
    InitOnceExecuteOnce(&makhos_lp_once, makhos_init_large_pages_cb, NULL, NULL);
    if (makhos_lp_min_bytes != 0U && bytes >= makhos_lp_min_bytes) {
        size_t lp = makhos_lp_min_bytes;
        if (bytes <= SIZE_MAX - (lp - 1U)) {
            size_t rounded = ((bytes + lp - 1U) / lp) * lp;
            void *ptr = VirtualAlloc(
                NULL,
                rounded,
                MEM_RESERVE | MEM_COMMIT | MEM_LARGE_PAGES,
                PAGE_READWRITE
            );
            if (ptr != NULL) {
                *used_large_pages = true;
                return ptr;
            }
        }
    }
    void *ptr = _aligned_malloc(bytes, 64U);
    if (ptr != NULL) memset(ptr, 0, bytes);
    return ptr;
}

static void free_tt_large_or_aligned64(void *ptr, bool used_large_pages) {
    if (ptr == NULL) return;
    if (used_large_pages) {
        VirtualFree(ptr, 0, MEM_RELEASE);
    } else {
        _aligned_free(ptr);
    }
}
#else
static void *alloc_tt_large_or_aligned64(
    size_t count,
    size_t elem_size,
    bool *used_large_pages
) {
    *used_large_pages = false;
    if (elem_size != 0U && count > SIZE_MAX / elem_size) return NULL;
    size_t bytes = count * elem_size;
    if (bytes == 0U) return NULL;
    const size_t hp = (size_t)2U << 20;
    void *ptr = NULL;
    if (bytes >= hp && bytes <= SIZE_MAX - (hp - 1U)) {
        size_t rounded = ((bytes + hp - 1U) / hp) * hp;
        if (posix_memalign(&ptr, hp, rounded) == 0 && ptr != NULL) {
#if defined(MADV_HUGEPAGE)
            if (madvise(ptr, rounded, MADV_HUGEPAGE) == 0) {
                *used_large_pages = true;
            }
#endif
            memset(ptr, 0, bytes);
            return ptr;
        }
        ptr = NULL;
    }
    if (posix_memalign(&ptr, 64U, bytes) != 0) return NULL;
    memset(ptr, 0, bytes);
    return ptr;
}

static void free_tt_large_or_aligned64(void *ptr, bool used_large_pages) {
    (void)used_large_pages;
    free(ptr);
}
#endif
#endif

#if MAKHOS_TT_CLUSTER16
static void *alloc_tt_aligned64(size_t count, size_t elem_size) {
    size_t bytes = count * elem_size;
    if (count != 0 && bytes / count != elem_size) return NULL;
#if defined(_WIN32)
    void *ptr = _aligned_malloc(bytes, 64);
    if (ptr != NULL) memset(ptr, 0, bytes);
    return ptr;
#else
    void *ptr = NULL;
    if (posix_memalign(&ptr, 64, bytes) != 0) return NULL;
    memset(ptr, 0, bytes);
    return ptr;
#endif
}

static void free_tt_aligned64(void *ptr) {
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    free(ptr);
#endif
}
#endif

#if MAKHOS_LOCKLESS_TT
/*
 * Lockless shared TT.  Every entry is NATIVE_TT_WORDS 64-bit words that threads
 * read and write only with relaxed atomics, so concurrent access is not a data
 * race. Word 0 stores the key XOR the payload words. A reader that mixes words
 * from two stores decodes a key no probe asks for, so a torn entry is a miss.
 */
_Static_assert(
    sizeof(NativeTTEntry) == NATIVE_TT_WORDS * sizeof(uint64_t),
    "lockless TT entry must be exact 64-bit words"
);

static inline uint64_t native_tt_load_word(
    const NativeTTEntry *slot,
    size_t word
) {
#if defined(__clang__) || defined(__GNUC__)
    return __atomic_load_n(&slot->words[word], __ATOMIC_RELAXED);
#elif defined(_MSC_VER)
    return (uint64_t)ReadNoFence64((const volatile LONG64 *)&slot->words[word]);
#else
    return atomic_load_explicit(&slot->atomic_words[word], memory_order_relaxed);
#endif
}

static inline void native_tt_store_word(
    NativeTTEntry *slot,
    size_t word,
    uint64_t value
) {
#if defined(__clang__) || defined(__GNUC__)
    __atomic_store_n(&slot->words[word], value, __ATOMIC_RELAXED);
#elif defined(_MSC_VER)
    WriteNoFence64((volatile LONG64 *)&slot->words[word], (LONG64)value);
#else
    atomic_store_explicit(&slot->atomic_words[word], value, memory_order_relaxed);
#endif
}

static void load_native_tt_entry(
    NativeSearchContext *context,
    size_t index,
    NativeTTEntry *output
) {
    const NativeTTEntry *slot = &context->tt[index];
    uint64_t w0 = native_tt_load_word(slot, 0);
    for (size_t word = 1; word < NATIVE_TT_WORDS; ++word) {
        uint64_t wi = native_tt_load_word(slot, word);
        output->words[word] = wi;
        w0 ^= wi;
    }
    output->words[0] = w0;
}

static void publish_native_tt_entry(
    NativeSearchContext *context,
    size_t index,
    const NativeTTEntry *entry
) {
    NativeTTEntry *slot = &context->tt[index];
    uint64_t w0 = entry->words[0];
    for (size_t word = 1; word < NATIVE_TT_WORDS; ++word) {
        uint64_t wi = entry->words[word];
        native_tt_store_word(slot, word, wi);
        w0 ^= wi;
    }
    native_tt_store_word(slot, 0, w0);
}
#elif MAKHOS_SHARED_TT
static void lock_native_tt(NativeSearchContext *context, size_t index) {
    if (!context->tt_requires_lock) return;
    atomic_flag *lock = &context->shared_tt->locks[
        index & (MAKHOS_SHARED_TT_LOCKS - 1)
    ].flag;
    while (atomic_flag_test_and_set_explicit(lock, memory_order_acquire)) {
        /* TT critical sections only copy or replace one 40-byte entry. */
    }
}

static void unlock_native_tt(NativeSearchContext *context, size_t index) {
    if (!context->tt_requires_lock) return;
    atomic_flag_clear_explicit(
        &context->shared_tt->locks[
            index & (MAKHOS_SHARED_TT_LOCKS - 1)
        ].flag,
        memory_order_release
    );
}

static void load_native_tt_entry(
    NativeSearchContext *context,
    size_t index,
    NativeTTEntry *output
) {
    lock_native_tt(context, index);
    *output = context->tt[index];
    unlock_native_tt(context, index);
}
#endif

static int native_count_bits(uint32_t bits) {
#if MAKHOS_SPEEDPACK_V3 && (defined(__clang__) || defined(__GNUC__))
    return __builtin_popcount(bits);
#elif defined(_MSC_VER)
    return (int)__popcnt(bits);
#else
    return __builtin_popcount(bits);
#endif
}

static bool same_search_position(Position left, Position right) {
    return
        left.red == right.red &&
        left.black == right.black &&
        left.kings == right.kings &&
        left.turn == right.turn;
}

#if MAKHOS_SPEEDPACK_V3B
static inline bool same_search_position_ptr(const Position *left, const Position *right) {
    return
        left->red == right->red &&
        left->black == right->black &&
        left->kings == right->kings &&
        left->turn == right->turn;
}

static inline bool same_history_entry_ptr(
    const MakhosHistoryEntry *entry,
    const Position *position
) {
    return
        entry->red == position->red &&
        entry->black == position->black &&
        entry->kings == position->kings &&
        entry->turn == position->turn;
}
#endif

/* The clock rule is off for this search (MAKHOS_NO_PROGRESS_OFF). */
static inline bool search_clock_off(const NativeSearchContext *context) {
    return context->no_progress_plies == MAKHOS_NO_PROGRESS_OFF;
}

/* Draw by the rules of this search besides repetition: the no-progress clock.
 * With the clock off (MAKHOS_NO_PROGRESS_OFF, 255) no line reaches it, because
 * the clock-horizon leaf (search_clock_horizon) comes first.
 * One king against one king is an ordinary position under both rules. */
static inline bool search_rules_draw(
    const NativeSearchContext *context,
    Position position
) {
    return position.reversible_plies >= context->no_progress_plies;
}

/* Clock off: a line this many quiet plies deep ends as a leaf. */
static inline bool search_clock_horizon(
    const NativeSearchContext *context,
    Position position
) {
    return
        search_clock_off(context) &&
        position.reversible_plies >= MAKHOS_NO_PROGRESS_OFF_LINE_HORIZON;
}

#if MAKHOS_SPEEDPACK_V3B
static inline bool search_rules_draw_ptr(
    const NativeSearchContext *context,
    const Position *position
) {
    return position->reversible_plies >= context->no_progress_plies;
}

static inline bool search_clock_horizon_ptr(
    const NativeSearchContext *context,
    const Position *position
) {
    return
        search_clock_off(context) &&
        position->reversible_plies >= MAKHOS_NO_PROGRESS_OFF_LINE_HORIZON;
}
#endif

static bool same_move(const Move *left, const Move *right) {
    return
        left->path_len == right->path_len &&
        left->capture_count == right->capture_count &&
        left->promotes == right->promotes &&
        memcmp(left->path, right->path, left->path_len) == 0 &&
        memcmp(left->captured, right->captured, left->capture_count) == 0;
}

#if MAKHOS_COMPACT_KILLERS
static bool same_packed_killer(
    const Move *move,
    const MakhosPackedMove *packed
) {
    return
        move->path_len == packed->path_len &&
        move->capture_count == packed->capture_count &&
        move->promotes == packed->promotes &&
        memcmp(move->path, packed->path, move->path_len) == 0 &&
        memcmp(move->captured, packed->captured, move->capture_count) == 0;
}
#endif

static void compact_tt_move(NativeCompactMove *output, const Move *move) {
    memset(output, 0, sizeof(*output));
    uint8_t low_path_count = move->path_len < 12 ? move->path_len : 12;
    for (uint8_t index = 0; index < low_path_count; ++index) {
        output->path_low |=
            (uint64_t)(move->path[index] & 31) << (index * 5);
    }
    for (uint8_t index = 12; index < move->path_len; ++index) {
        output->path_high_meta |=
            (uint32_t)(move->path[index] & 31) << ((index - 12) * 5);
    }
    uint8_t low_capture_count =
        move->capture_count < 12 ? move->capture_count : 12;
    for (uint8_t index = 0; index < low_capture_count; ++index) {
        output->captured_low |=
            (uint64_t)(move->captured[index] & 31) << (index * 5);
    }
    for (uint8_t index = 12; index < move->capture_count; ++index) {
        output->captured_high_meta |=
            (uint32_t)(move->captured[index] & 31) << ((index - 12) * 5);
    }
    output->path_high_meta |= (uint32_t)move->path_len << 25;
    output->path_high_meta |= (uint32_t)(move->promotes != 0) << 30;
    output->captured_high_meta |= (uint32_t)move->capture_count << 20;
}

static bool same_compact_tt_move(
    const Move *move,
    const NativeCompactMove *compact
) {
    uint8_t path_len = (uint8_t)((compact->path_high_meta >> 25) & 31);
    uint8_t capture_count =
        (uint8_t)((compact->captured_high_meta >> 20) & 31);
    uint8_t promotes = (uint8_t)((compact->path_high_meta >> 30) & 1);
    if (
        move->path_len != path_len ||
        move->capture_count != capture_count ||
        move->promotes != promotes
    ) {
        return false;
    }
    for (uint8_t index = 0; index < move->path_len; ++index) {
        uint8_t square = index < 12
            ? (uint8_t)((compact->path_low >> (index * 5)) & 31)
            : (uint8_t)(
                (compact->path_high_meta >> ((index - 12) * 5)) & 31
            );
        if (move->path[index] != square) return false;
    }
    for (uint8_t index = 0; index < move->capture_count; ++index) {
        uint8_t square = index < 12
            ? (uint8_t)((compact->captured_low >> (index * 5)) & 31)
            : (uint8_t)(
                (compact->captured_high_meta >> ((index - 12) * 5)) & 31
            );
        if (move->captured[index] != square) return false;
    }
    return true;
}

static void expand_compact_tt_move(
    Move *output,
    const NativeCompactMove *compact
) {
    memset(&output->next, 0, sizeof(output->next));
    output->path_len = (uint8_t)((compact->path_high_meta >> 25) & 31);
    output->capture_count =
        (uint8_t)((compact->captured_high_meta >> 20) & 31);
    output->promotes = (uint8_t)((compact->path_high_meta >> 30) & 1);
    uint8_t low_path_count = output->path_len < 12 ? output->path_len : 12;
    for (uint8_t index = 0; index < low_path_count; ++index) {
        output->path[index] =
            (uint8_t)((compact->path_low >> (index * 5)) & 31);
    }
    for (uint8_t index = 12; index < output->path_len; ++index) {
        output->path[index] = (uint8_t)(
            (compact->path_high_meta >> ((index - 12) * 5)) & 31
        );
    }
    uint8_t low_capture_count =
        output->capture_count < 12 ? output->capture_count : 12;
    for (uint8_t index = 0; index < low_capture_count; ++index) {
        output->captured[index] =
            (uint8_t)((compact->captured_low >> (index * 5)) & 31);
    }
    for (uint8_t index = 12; index < output->capture_count; ++index) {
        output->captured[index] = (uint8_t)(
            (compact->captured_high_meta >> ((index - 12) * 5)) & 31
        );
    }
}

#if MAKHOS_FAST_SEARCH_MOVEGEN || MAKHOS_SPEEDPACK_V3
static const int8_t fast_search_king_rays[4][32][7] = {
    {
        {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1},
        {-1,-1,-1,-1,-1,-1,-1}, { 0,-1,-1,-1,-1,-1,-1}, { 1,-1,-1,-1,-1,-1,-1}, { 2,-1,-1,-1,-1,-1,-1},
        { 4,-1,-1,-1,-1,-1,-1}, { 5, 0,-1,-1,-1,-1,-1}, { 6, 1,-1,-1,-1,-1,-1}, { 7, 2,-1,-1,-1,-1,-1},
        {-1,-1,-1,-1,-1,-1,-1}, { 8, 4,-1,-1,-1,-1,-1}, { 9, 5, 0,-1,-1,-1,-1}, {10, 6, 1,-1,-1,-1,-1},
        {12,-1,-1,-1,-1,-1,-1}, {13, 8, 4,-1,-1,-1,-1}, {14, 9, 5, 0,-1,-1,-1}, {15,10, 6, 1,-1,-1,-1},
        {-1,-1,-1,-1,-1,-1,-1}, {16,12,-1,-1,-1,-1,-1}, {17,13, 8, 4,-1,-1,-1}, {18,14, 9, 5, 0,-1,-1},
        {20,-1,-1,-1,-1,-1,-1}, {21,16,12,-1,-1,-1,-1}, {22,17,13, 8, 4,-1,-1}, {23,18,14, 9, 5, 0,-1},
        {-1,-1,-1,-1,-1,-1,-1}, {24,20,-1,-1,-1,-1,-1}, {25,21,16,12,-1,-1,-1}, {26,22,17,13, 8, 4,-1}
    },
    {
        {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1},
        { 0,-1,-1,-1,-1,-1,-1}, { 1,-1,-1,-1,-1,-1,-1}, { 2,-1,-1,-1,-1,-1,-1}, { 3,-1,-1,-1,-1,-1,-1},
        { 5, 1,-1,-1,-1,-1,-1}, { 6, 2,-1,-1,-1,-1,-1}, { 7, 3,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1},
        { 8, 5, 1,-1,-1,-1,-1}, { 9, 6, 2,-1,-1,-1,-1}, {10, 7, 3,-1,-1,-1,-1}, {11,-1,-1,-1,-1,-1,-1},
        {13, 9, 6, 2,-1,-1,-1}, {14,10, 7, 3,-1,-1,-1}, {15,11,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1},
        {16,13, 9, 6, 2,-1,-1}, {17,14,10, 7, 3,-1,-1}, {18,15,11,-1,-1,-1,-1}, {19,-1,-1,-1,-1,-1,-1},
        {21,17,14,10, 7, 3,-1}, {22,18,15,11,-1,-1,-1}, {23,19,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1},
        {24,21,17,14,10, 7, 3}, {25,22,18,15,11,-1,-1}, {26,23,19,-1,-1,-1,-1}, {27,-1,-1,-1,-1,-1,-1}
    },
    {
        { 4,-1,-1,-1,-1,-1,-1}, { 5, 8,12,-1,-1,-1,-1}, { 6, 9,13,16,20,-1,-1}, { 7,10,14,17,21,24,28},
        {-1,-1,-1,-1,-1,-1,-1}, { 8,12,-1,-1,-1,-1,-1}, { 9,13,16,20,-1,-1,-1}, {10,14,17,21,24,28,-1},
        {12,-1,-1,-1,-1,-1,-1}, {13,16,20,-1,-1,-1,-1}, {14,17,21,24,28,-1,-1}, {15,18,22,25,29,-1,-1},
        {-1,-1,-1,-1,-1,-1,-1}, {16,20,-1,-1,-1,-1,-1}, {17,21,24,28,-1,-1,-1}, {18,22,25,29,-1,-1,-1},
        {20,-1,-1,-1,-1,-1,-1}, {21,24,28,-1,-1,-1,-1}, {22,25,29,-1,-1,-1,-1}, {23,26,30,-1,-1,-1,-1},
        {-1,-1,-1,-1,-1,-1,-1}, {24,28,-1,-1,-1,-1,-1}, {25,29,-1,-1,-1,-1,-1}, {26,30,-1,-1,-1,-1,-1},
        {28,-1,-1,-1,-1,-1,-1}, {29,-1,-1,-1,-1,-1,-1}, {30,-1,-1,-1,-1,-1,-1}, {31,-1,-1,-1,-1,-1,-1},
        {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}
    },
    {
        { 5, 9,14,18,23,27,-1}, { 6,10,15,19,-1,-1,-1}, { 7,11,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1},
        { 8,13,17,22,26,31,-1}, { 9,14,18,23,27,-1,-1}, {10,15,19,-1,-1,-1,-1}, {11,-1,-1,-1,-1,-1,-1},
        {13,17,22,26,31,-1,-1}, {14,18,23,27,-1,-1,-1}, {15,19,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1},
        {16,21,25,30,-1,-1,-1}, {17,22,26,31,-1,-1,-1}, {18,23,27,-1,-1,-1,-1}, {19,-1,-1,-1,-1,-1,-1},
        {21,25,30,-1,-1,-1,-1}, {22,26,31,-1,-1,-1,-1}, {23,27,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1},
        {24,29,-1,-1,-1,-1,-1}, {25,30,-1,-1,-1,-1,-1}, {26,31,-1,-1,-1,-1,-1}, {27,-1,-1,-1,-1,-1,-1},
        {29,-1,-1,-1,-1,-1,-1}, {30,-1,-1,-1,-1,-1,-1}, {31,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1},
        {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}, {-1,-1,-1,-1,-1,-1,-1}
    }
};

#if MAKHOS_SPEEDPACK_V3B
static const int8_t v3b_king_step1[4][32] = {
    {-1, -1, -1, -1, -1,  0,  1,  2,  4,  5,  6,  7, -1,  8,  9, 10, 12, 13, 14, 15, -1, 16, 17, 18, 20, 21, 22, 23, -1, 24, 25, 26},
    {-1, -1, -1, -1,  0,  1,  2,  3,  5,  6,  7, -1,  8,  9, 10, 11, 13, 14, 15, -1, 16, 17, 18, 19, 21, 22, 23, -1, 24, 25, 26, 27},
    { 4,  5,  6,  7, -1,  8,  9, 10, 12, 13, 14, 15, -1, 16, 17, 18, 20, 21, 22, 23, -1, 24, 25, 26, 28, 29, 30, 31, -1, -1, -1, -1},
    { 5,  6,  7, -1,  8,  9, 10, 11, 13, 14, 15, -1, 16, 17, 18, 19, 21, 22, 23, -1, 24, 25, 26, 27, 29, 30, 31, -1, -1, -1, -1, -1}
};

static const int8_t v3b_man_land_step[4][32] = {
    {-1, -1, -1, -1, -1, -1, -1, -1, -1,  0,  1,  2, -1,  4,  5,  6, -1,  8,  9, 10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22},
    {-1, -1, -1, -1, -1, -1, -1, -1,  1,  2,  3, -1,  5,  6,  7, -1,  9, 10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1},
    {-1,  8,  9, 10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22, -1, 24, 25, 26, -1, 28, 29, 30, -1, -1, -1, -1, -1, -1, -1, -1},
    { 9, 10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1, 25, 26, 27, -1, 29, 30, 31, -1, -1, -1, -1, -1, -1, -1, -1, -1}
};

static const uint32_t v3b_man_quiet_red[32] = {
    UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000C0), UINT32_C(0x00000080),
    UINT32_C(0x00000100), UINT32_C(0x00000300), UINT32_C(0x00000600), UINT32_C(0x00000C00),
    UINT32_C(0x00003000), UINT32_C(0x00006000), UINT32_C(0x0000C000), UINT32_C(0x00008000),
    UINT32_C(0x00010000), UINT32_C(0x00030000), UINT32_C(0x00060000), UINT32_C(0x000C0000),
    UINT32_C(0x00300000), UINT32_C(0x00600000), UINT32_C(0x00C00000), UINT32_C(0x00800000),
    UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0C000000),
    UINT32_C(0x30000000), UINT32_C(0x60000000), UINT32_C(0xC0000000), UINT32_C(0x80000000),
    UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000)
};

static const uint32_t v3b_man_quiet_black[32] = {
    UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000),
    UINT32_C(0x00000001), UINT32_C(0x00000003), UINT32_C(0x00000006), UINT32_C(0x0000000C),
    UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000C0), UINT32_C(0x00000080),
    UINT32_C(0x00000100), UINT32_C(0x00000300), UINT32_C(0x00000600), UINT32_C(0x00000C00),
    UINT32_C(0x00003000), UINT32_C(0x00006000), UINT32_C(0x0000C000), UINT32_C(0x00008000),
    UINT32_C(0x00010000), UINT32_C(0x00030000), UINT32_C(0x00060000), UINT32_C(0x000C0000),
    UINT32_C(0x00300000), UINT32_C(0x00600000), UINT32_C(0x00C00000), UINT32_C(0x00800000),
    UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0C000000)
};

#if MAKHOS_USE_PEXT
static const uint32_t v3b_king_main_mask[32] = {
    UINT32_C(0x08844220), UINT32_C(0x00088440), UINT32_C(0x00000880), UINT32_C(0x00000000),
    UINT32_C(0x84422100), UINT32_C(0x08844201), UINT32_C(0x00088402), UINT32_C(0x00000804),
    UINT32_C(0x84422010), UINT32_C(0x08844021), UINT32_C(0x00088042), UINT32_C(0x00000084),
    UINT32_C(0x42210000), UINT32_C(0x84420110), UINT32_C(0x08840221), UINT32_C(0x00080442),
    UINT32_C(0x42201000), UINT32_C(0x84402110), UINT32_C(0x08804221), UINT32_C(0x00008442),
    UINT32_C(0x21000000), UINT32_C(0x42011000), UINT32_C(0x84022110), UINT32_C(0x08044221),
    UINT32_C(0x20100000), UINT32_C(0x40211000), UINT32_C(0x80422110), UINT32_C(0x00844221),
    UINT32_C(0x00000000), UINT32_C(0x01100000), UINT32_C(0x02211000), UINT32_C(0x04422110)
};
static const uint16_t v3b_king_main_off[32] = {
       0U,   64U,   80U,   84U,   85U,  149U,  213U,  229U,
     233U,  297U,  361U,  377U,  381U,  397U,  461U,  525U,
     541U,  557U,  621U,  685U,  701U,  705U,  721U,  785U,
     849U,  853U,  869U,  933U,  997U,  998U, 1002U, 1018U
};
static const uint32_t v3b_king_anti_mask[32] = {
    UINT32_C(0x00000010), UINT32_C(0x00001120), UINT32_C(0x00112240), UINT32_C(0x11224480),
    UINT32_C(0x00000001), UINT32_C(0x00001102), UINT32_C(0x00112204), UINT32_C(0x11224408),
    UINT32_C(0x00001022), UINT32_C(0x00112044), UINT32_C(0x11224088), UINT32_C(0x22448000),
    UINT32_C(0x00000122), UINT32_C(0x00110244), UINT32_C(0x11220488), UINT32_C(0x22440800),
    UINT32_C(0x00102244), UINT32_C(0x11204488), UINT32_C(0x22408800), UINT32_C(0x44800000),
    UINT32_C(0x00012244), UINT32_C(0x11024488), UINT32_C(0x22048800), UINT32_C(0x44080000),
    UINT32_C(0x10224488), UINT32_C(0x20448800), UINT32_C(0x40880000), UINT32_C(0x80000000),
    UINT32_C(0x01224488), UINT32_C(0x02448800), UINT32_C(0x04880000), UINT32_C(0x08000000)
};
static const uint16_t v3b_king_anti_off[32] = {
    1082U, 1084U, 1092U, 1124U, 1252U, 1254U, 1262U, 1294U,
    1422U, 1430U, 1462U, 1590U, 1622U, 1630U, 1662U, 1790U,
    1822U, 1854U, 1982U, 2014U, 2022U, 2054U, 2182U, 2214U,
    2222U, 2350U, 2382U, 2390U, 2392U, 2520U, 2552U, 2560U
};
static uint32_t v3b_king_quiet_tbl[2562];
static uint32_t v3b_king_cap_tbl[2562];

static inline uint32_t v3b_king_main_idx(int sq, uint32_t occ) {
    return (uint32_t)v3b_king_main_off[sq] + _pext_u32(occ, v3b_king_main_mask[sq]);
}

static inline uint32_t v3b_king_anti_idx(int sq, uint32_t occ) {
    return (uint32_t)v3b_king_anti_off[sq] + _pext_u32(occ, v3b_king_anti_mask[sq]);
}
#else
typedef struct {
    uint32_t mask;
    uint32_t magic;
    uint16_t off;
    uint8_t shift;
    uint8_t pad;
} V3bKingMagic;

static const V3bKingMagic v3b_king_main_magic[32] = {
    {UINT32_C(0x08844220), UINT32_C(0x06C050A9),    0U, 25U, 0U},
    {UINT32_C(0x00088440), UINT32_C(0x6A85083B),  128U, 28U, 0U},
    {UINT32_C(0x00000880), UINT32_C(0xBB6948A7),  144U, 30U, 0U},
    {UINT32_C(0x00000000), UINT32_C(0x00000000),  148U, 31U, 0U},
    {UINT32_C(0x84422100), UINT32_C(0x61620443),  149U, 26U, 0U},
    {UINT32_C(0x08844201), UINT32_C(0xD6E60163),  213U, 25U, 0U},
    {UINT32_C(0x00088402), UINT32_C(0x9E26F53D),  341U, 28U, 0U},
    {UINT32_C(0x00000804), UINT32_C(0x71B0E3B1),  357U, 30U, 0U},
    {UINT32_C(0x84422010), UINT32_C(0xE4049063),  361U, 26U, 0U},
    {UINT32_C(0x08844021), UINT32_C(0x089159A7),  425U, 25U, 0U},
    {UINT32_C(0x00088042), UINT32_C(0xE20E6C25),  553U, 28U, 0U},
    {UINT32_C(0x00000084), UINT32_C(0x60D5BA19),  569U, 30U, 0U},
    {UINT32_C(0x42210000), UINT32_C(0xBE6E5413),  573U, 28U, 0U},
    {UINT32_C(0x84420110), UINT32_C(0x9C091045),  589U, 26U, 0U},
    {UINT32_C(0x08840221), UINT32_C(0x81204821),  653U, 26U, 0U},
    {UINT32_C(0x00080442), UINT32_C(0x1DB6EF1D),  717U, 28U, 0U},
    {UINT32_C(0x42201000), UINT32_C(0x7EE1BB3D),  733U, 28U, 0U},
    {UINT32_C(0x84402110), UINT32_C(0x12098103),  749U, 26U, 0U},
    {UINT32_C(0x08804221), UINT32_C(0x207AAD93),  813U, 25U, 0U},
    {UINT32_C(0x00008442), UINT32_C(0xFE056DB5),  941U, 28U, 0U},
    {UINT32_C(0x21000000), UINT32_C(0xDC9C5CD5),  957U, 30U, 0U},
    {UINT32_C(0x42011000), UINT32_C(0xEF452141),  961U, 28U, 0U},
    {UINT32_C(0x84022110), UINT32_C(0x1FE942D3),  977U, 26U, 0U},
    {UINT32_C(0x08044221), UINT32_C(0xFE05BBBD), 1041U, 26U, 0U},
    {UINT32_C(0x20100000), UINT32_C(0x5FC7BDAD), 1105U, 30U, 0U},
    {UINT32_C(0x40211000), UINT32_C(0x4C986485), 1109U, 28U, 0U},
    {UINT32_C(0x80422110), UINT32_C(0x0391FA81), 1125U, 26U, 0U},
    {UINT32_C(0x00844221), UINT32_C(0xE0E0E021), 1189U, 26U, 0U},
    {UINT32_C(0x00000000), UINT32_C(0x00000000), 1253U, 31U, 0U},
    {UINT32_C(0x01100000), UINT32_C(0x4222E94D), 1254U, 30U, 0U},
    {UINT32_C(0x02211000), UINT32_C(0x9C0C35B1), 1258U, 28U, 0U},
    {UINT32_C(0x04422110), UINT32_C(0x42C2C063), 1274U, 25U, 0U}
};

static const V3bKingMagic v3b_king_anti_magic[32] = {
    {UINT32_C(0x00000010), UINT32_C(0x691A351D), 1402U, 31U, 0U},
    {UINT32_C(0x00001120), UINT32_C(0xC58EF8B5), 1404U, 29U, 0U},
    {UINT32_C(0x00112240), UINT32_C(0xC541420B), 1412U, 27U, 0U},
    {UINT32_C(0x11224480), UINT32_C(0xFE301103), 1444U, 24U, 0U},
    {UINT32_C(0x00000001), UINT32_C(0xC568927F), 1700U, 31U, 0U},
    {UINT32_C(0x00001102), UINT32_C(0xF3C87E29), 1702U, 29U, 0U},
    {UINT32_C(0x00112204), UINT32_C(0x9C41C20D), 1710U, 27U, 0U},
    {UINT32_C(0x11224408), UINT32_C(0x6F5FFAC3), 1742U, 24U, 0U},
    {UINT32_C(0x00001022), UINT32_C(0x3404528F), 1998U, 29U, 0U},
    {UINT32_C(0x00112044), UINT32_C(0x61030909), 2006U, 27U, 0U},
    {UINT32_C(0x11224088), UINT32_C(0x012840B9), 2038U, 24U, 0U},
    {UINT32_C(0x22448000), UINT32_C(0x6F826023), 2294U, 27U, 0U},
    {UINT32_C(0x00000122), UINT32_C(0x7B3A1E79), 2326U, 29U, 0U},
    {UINT32_C(0x00110244), UINT32_C(0x6A40E40B), 2334U, 27U, 0U},
    {UINT32_C(0x11220488), UINT32_C(0x52C7E0C5), 2366U, 24U, 0U},
    {UINT32_C(0x22440800), UINT32_C(0x764D30C1), 2622U, 27U, 0U},
    {UINT32_C(0x00102244), UINT32_C(0xFF412683), 2654U, 27U, 0U},
    {UINT32_C(0x11204488), UINT32_C(0x64F06EFF), 2686U, 24U, 0U},
    {UINT32_C(0x22408800), UINT32_C(0x444B81C1), 2942U, 27U, 0U},
    {UINT32_C(0x44800000), UINT32_C(0x34EA56E1), 2974U, 29U, 0U},
    {UINT32_C(0x00012244), UINT32_C(0x7EF085A3), 2982U, 27U, 0U},
    {UINT32_C(0x11024488), UINT32_C(0x1FF83D4D), 3014U, 24U, 0U},
    {UINT32_C(0x22048800), UINT32_C(0x3A1E10C1), 3270U, 27U, 0U},
    {UINT32_C(0x44080000), UINT32_C(0xE8F63721), 3302U, 29U, 0U},
    {UINT32_C(0x10224488), UINT32_C(0x60DAE477), 3310U, 24U, 0U},
    {UINT32_C(0x20448800), UINT32_C(0xF01050C3), 3566U, 27U, 0U},
    {UINT32_C(0x40880000), UINT32_C(0x555B10C3), 3598U, 29U, 0U},
    {UINT32_C(0x80000000), UINT32_C(0x6B100D31), 3606U, 31U, 0U},
    {UINT32_C(0x01224488), UINT32_C(0xED52ABFB), 3608U, 24U, 0U},
    {UINT32_C(0x02448800), UINT32_C(0xBEBF5361), 3864U, 27U, 0U},
    {UINT32_C(0x04880000), UINT32_C(0x5419CB33), 3896U, 29U, 0U},
    {UINT32_C(0x08000000), UINT32_C(0x93116E9F), 3904U, 31U, 0U}
};

static uint32_t v3b_king_quiet_tbl[3906];
static uint32_t v3b_king_cap_tbl[3906];

static inline uint32_t v3b_king_main_idx(int sq, uint32_t occ) {
    const V3bKingMagic *m = &v3b_king_main_magic[sq];
    return (uint32_t)m->off + (((occ & m->mask) * m->magic) >> m->shift);
}

static inline uint32_t v3b_king_anti_idx(int sq, uint32_t occ) {
    const V3bKingMagic *m = &v3b_king_anti_magic[sq];
    return (uint32_t)m->off + (((occ & m->mask) * m->magic) >> m->shift);
}
#endif

static void v3b_compute_king_diag_state(
    int sq,
    uint32_t occ,
    int d_neg,
    int d_pos,
    uint32_t *quiet_out,
    uint32_t *cap_out
) {
    uint32_t q = 0U;
    uint32_t c = 0U;
    int dirs[2] = {d_neg, d_pos};
    for (int di = 0; di < 2; ++di) {
        int d = dirs[di];
        for (int step = 0; step < 7; ++step) {
            int s = (int)fast_search_king_rays[d][sq][step];
            if (s < 0) break;
            uint32_t sbit = bit_at(s);
            if ((occ & sbit) == 0U) {
                q |= sbit;
            } else {
                if (step < 6) {
                    int next_s = (int)fast_search_king_rays[d][sq][step + 1];
                    if (next_s >= 0 && (occ & bit_at(next_s)) == 0U) {
                        c |= sbit;
                    }
                }
                break;
            }
        }
    }
    *quiet_out = q;
    *cap_out = c;
}

static void v3b_init_king_tables_body(void) {
    for (int sq = 0; sq < 32; ++sq) {
        for (int kind = 0; kind < 2; ++kind) {
            int d_neg = kind == 0 ? 0 : 1;
            int d_pos = kind == 0 ? 3 : 2;
#if MAKHOS_USE_PEXT
            uint32_t mask = kind == 0 ? v3b_king_main_mask[sq] : v3b_king_anti_mask[sq];
            uint32_t base = kind == 0 ? (uint32_t)v3b_king_main_off[sq] : (uint32_t)v3b_king_anti_off[sq];
#else
            const V3bKingMagic *meta = kind == 0 ? &v3b_king_main_magic[sq] : &v3b_king_anti_magic[sq];
            uint32_t mask = meta->mask;
#endif
            int bits[8];
            int n = 0;
            uint32_t tmp = mask;
            while (tmp != 0U) {
                bits[n++] = pop_lsb(&tmp);
            }
            uint32_t limit = UINT32_C(1) << n;
            for (uint32_t st = 0U; st < limit; ++st) {
                uint32_t occ = 0U;
                for (int i = 0; i < n; ++i) {
                    if (((st >> i) & 1U) != 0U) {
                        occ |= bit_at(bits[i]);
                    }
                }
                uint32_t q = 0U;
                uint32_t c = 0U;
                v3b_compute_king_diag_state(sq, occ, d_neg, d_pos, &q, &c);
#if MAKHOS_USE_PEXT
                uint32_t idx = base + st;
#else
                uint32_t idx = (uint32_t)meta->off + (((occ & mask) * meta->magic) >> meta->shift);
#endif
                v3b_king_quiet_tbl[idx] = q;
                v3b_king_cap_tbl[idx] = c;
            }
        }
    }
}

static MakhosOsOnce v3b_king_init_once = MAKHOS_OS_ONCE_INIT;
MAKHOS_OS_DEFINE_ONCE_FN(v3b_init_king_tables_cb, v3b_init_king_tables_body)
static inline void v3b_ensure_king_tables(void) {
    makhos_os_call_once(&v3b_king_init_once, v3b_init_king_tables_cb);
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((constructor))
static void v3b_king_tables_ctor(void) {
    v3b_ensure_king_tables();
}
#endif

static inline uint32_t v3b_fast_capturers_bitboard_ptr(const Position *position) {
    uint8_t player = position->turn;
    uint32_t own = player == RED ? position->red : position->black;
    uint32_t enemy = player == RED ? position->black : position->red;
    uint32_t occ = position->red | position->black;
    uint32_t empty = ~occ;
    uint32_t capturers = 0U;
    uint32_t men = own & ~position->kings;
    if (men != 0U) {
        if (player == RED) {
            uint32_t t_dl = (((empty & UINT32_C(0xF0F0F0F0)) >> 4) | ((empty & UINT32_C(0x07070700)) >> 3)) & enemy;
            capturers |= (((t_dl & UINT32_C(0xF0F0F0F0)) >> 4) | ((t_dl & UINT32_C(0x07070700)) >> 3)) & men;
            uint32_t t_dr = (((empty & UINT32_C(0xE0E0E0E0)) >> 5) | ((empty & UINT32_C(0x0F0F0F00)) >> 4)) & enemy;
            capturers |= (((t_dr & UINT32_C(0xE0E0E0E0)) >> 5) | ((t_dr & UINT32_C(0x0F0F0F00)) >> 4)) & men;
        } else {
            uint32_t t_ul = (((empty & UINT32_C(0x00F0F0F0)) << 4) | ((empty & UINT32_C(0x07070707)) << 5)) & enemy;
            capturers |= (((t_ul & UINT32_C(0x00F0F0F0)) << 4) | ((t_ul & UINT32_C(0x07070707)) << 5)) & men;
            uint32_t t_ur = (((empty & UINT32_C(0x00E0E0E0)) << 3) | ((empty & UINT32_C(0x0F0F0F0F)) << 4)) & enemy;
            capturers |= (((t_ur & UINT32_C(0x00E0E0E0)) << 3) | ((t_ur & UINT32_C(0x0F0F0F0F)) << 4)) & men;
        }
    }
    uint32_t kings = own & position->kings;
    while (kings != 0U) {
        int sq = pop_lsb(&kings);
        uint32_t caps =
            v3b_king_cap_tbl[v3b_king_main_idx(sq, occ)] |
            v3b_king_cap_tbl[v3b_king_anti_idx(sq, occ)];
        if ((caps & enemy) != 0U) {
            capturers |= bit_at(sq);
        }
    }
    return capturers;
}

static inline bool fast_has_capture_bitboard_ptr(const Position *position) {
    uint8_t player = position->turn;
    uint32_t own = player == RED ? position->red : position->black;
    uint32_t enemy = player == RED ? position->black : position->red;
    uint32_t occ = position->red | position->black;
    uint32_t empty = ~occ;
    uint32_t men = own & ~position->kings;
    if (men != 0U) {
        if (player == RED) {
            uint32_t dl = (((men & UINT32_C(0x0f0f0f0f)) << 4) | ((men & UINT32_C(0x00e0e0e0)) << 3)) & enemy;
            if (((((dl & UINT32_C(0x0f0f0f0f)) << 4) | ((dl & UINT32_C(0x00e0e0e0)) << 3)) & empty) != 0U) return true;
            uint32_t dr = (((men & UINT32_C(0x07070707)) << 5) | ((men & UINT32_C(0x00f0f0f0)) << 4)) & enemy;
            if (((((dr & UINT32_C(0x07070707)) << 5) | ((dr & UINT32_C(0x00f0f0f0)) << 4)) & empty) != 0U) return true;
        } else {
            uint32_t ul = (((men & UINT32_C(0x0f0f0f00)) >> 4) | ((men & UINT32_C(0xe0e0e0e0)) >> 5)) & enemy;
            if (((((ul & UINT32_C(0x0f0f0f00)) >> 4) | ((ul & UINT32_C(0xe0e0e0e0)) >> 5)) & empty) != 0U) return true;
            uint32_t ur = (((men & UINT32_C(0x07070700)) >> 3) | ((men & UINT32_C(0xf0f0f0f0)) >> 4)) & enemy;
            if (((((ur & UINT32_C(0x07070700)) >> 3) | ((ur & UINT32_C(0xf0f0f0f0)) >> 4)) & empty) != 0U) return true;
        }
    }
    uint32_t kings = own & position->kings;
    while (kings != 0U) {
        int sq = pop_lsb(&kings);
        uint32_t caps =
            v3b_king_cap_tbl[v3b_king_main_idx(sq, occ)] |
            v3b_king_cap_tbl[v3b_king_anti_idx(sq, occ)];
        if ((caps & enemy) != 0U) return true;
    }
    return false;
}

static inline bool fast_has_quiet_move_bitboard_ptr(const Position *position) {
    uint8_t player = position->turn;
    uint32_t own = player == RED ? position->red : position->black;
    uint32_t empty = ~(position->red | position->black);
    uint32_t kings = own & position->kings;
    uint32_t red_movers = player == RED ? own : kings;
    uint32_t black_movers = player == BLACK ? own : kings;
    uint32_t targets = 0U;
    if (red_movers != 0U) {
        targets |= ((red_movers & UINT32_C(0x0f0f0f0f)) << 4) |
                   ((red_movers & UINT32_C(0x00e0e0e0)) << 3) |
                   ((red_movers & UINT32_C(0x07070707)) << 5) |
                   ((red_movers & UINT32_C(0x00f0f0f0)) << 4);
    }
    if (black_movers != 0U) {
        targets |= ((black_movers & UINT32_C(0x0f0f0f00)) >> 4) |
                   ((black_movers & UINT32_C(0xe0e0e0e0)) >> 5) |
                   ((black_movers & UINT32_C(0x07070700)) >> 3) |
                   ((black_movers & UINT32_C(0xf0f0f0f0)) >> 4);
    }
    return (targets & empty) != 0U;
}

static inline bool fast_has_capture_bitboard(Position position) {
    return fast_has_capture_bitboard_ptr(&position);
}

static inline bool fast_has_quiet_move_bitboard(Position position) {
    return fast_has_quiet_move_bitboard_ptr(&position);
}

static inline bool v3b_append_capture_move(
    Move *MAKHOS_RESTRICT out_moves,
    uint32_t *MAKHOS_RESTRICT out_count,
    uint32_t out_cap,
    const Move *MAKHOS_RESTRICT partial,
    const Position *MAKHOS_RESTRICT terminal_position
) {
    uint32_t idx = *out_count;
    if (MAKHOS_UNLIKELY(idx >= out_cap)) {
        return false;
    }
    Move *dst = &out_moves[idx];
    *dst = *partial;
    dst->next = *terminal_position;
    dst->next.turn = other(terminal_position->turn);
    *out_count = idx + 1U;
    return true;
}

static void v3b_capture_recursive(
    const Position *position,
    int square,
    bool king,
    Move *MAKHOS_RESTRICT partial,
    Move *MAKHOS_RESTRICT out_moves,
    uint32_t *MAKHOS_RESTRICT out_count,
    uint32_t out_cap,
    bool *MAKHOS_RESTRICT overflow
) {
    bool continued = false;
    uint8_t player = position->turn;
    uint32_t enemy = player == RED ? position->black : position->red;
    uint32_t occ = position->red | position->black;

    if (!king) {
        int begin = player == RED ? 2 : 0;
        int end = player == RED ? 4 : 2;
        for (int d = begin; d < end; ++d) {
            int captured = (int)v3b_king_step1[d][square];
            int landing = (int)v3b_man_land_step[d][square];
            if (
                captured < 0 || landing < 0 ||
                (enemy & bit_at(captured)) == 0U ||
                (occ & bit_at(landing)) != 0U
            ) {
                continue;
            }
            continued = true;
            bool promotes = player == RED ? landing >= 28 : landing < 4;
            Position next = move_and_capture(
                *position, player, square, landing, captured, false, promotes
            );
            if (MAKHOS_UNLIKELY(
                partial->path_len >= MAKHOS_MAX_PATH ||
                partial->capture_count >= MAKHOS_MAX_PATH - 1
            )) {
                *overflow = true;
                return;
            }
            uint8_t saved_promotes = partial->promotes;
            partial->path[partial->path_len++] = (uint8_t)landing;
            partial->captured[partial->capture_count++] = (uint8_t)captured;
            partial->promotes = promotes ? 1 : 0;
            if (promotes) {
                if (MAKHOS_UNLIKELY(!v3b_append_capture_move(
                    out_moves, out_count, out_cap, partial, &next
                ))) {
                    *overflow = true;
                }
            } else {
                v3b_capture_recursive(
                    &next, landing, false, partial, out_moves, out_count, out_cap, overflow
                );
            }
            --partial->path_len;
            --partial->capture_count;
            partial->path[partial->path_len] = 0;
            partial->captured[partial->capture_count] = 0;
            partial->promotes = saved_promotes;
            if (MAKHOS_UNLIKELY(*overflow)) return;
        }
    } else {
        uint32_t tm = v3b_king_cap_tbl[v3b_king_main_idx(square, occ)] & enemy;
        uint32_t ta = v3b_king_cap_tbl[v3b_king_anti_idx(square, occ)] & enemy;
        if ((tm | ta) != 0U) {
            uint32_t lt_mask = (UINT32_C(1) << square) - 1U;
            uint32_t gt_mask = ~(lt_mask | (UINT32_C(1) << square));
            uint32_t dir_bits[4] = {
                tm & lt_mask,
                ta & lt_mask,
                ta & gt_mask,
                tm & gt_mask
            };
            for (int d = 0; d < 4; ++d) {
                if (dir_bits[d] == 0U) continue;
                int captured = ctz_u32(dir_bits[d]);
                int landing = (int)v3b_king_step1[d][captured];
                continued = true;
                Position next = move_and_capture(
                    *position, player, square, landing, captured, true, false
                );
                if (MAKHOS_UNLIKELY(
                    partial->path_len >= MAKHOS_MAX_PATH ||
                    partial->capture_count >= MAKHOS_MAX_PATH - 1
                )) {
                    *overflow = true;
                    return;
                }
                uint8_t saved_promotes = partial->promotes;
                partial->path[partial->path_len++] = (uint8_t)landing;
                partial->captured[partial->capture_count++] = (uint8_t)captured;
                partial->promotes = 0;
                v3b_capture_recursive(
                    &next, landing, true, partial, out_moves, out_count, out_cap, overflow
                );
                --partial->path_len;
                --partial->capture_count;
                partial->path[partial->path_len] = 0;
                partial->captured[partial->capture_count] = 0;
                partial->promotes = saved_promotes;
                if (MAKHOS_UNLIKELY(*overflow)) return;
            }
        }
    }

    if (!continued && partial->capture_count > 0) {
        if (MAKHOS_UNLIKELY(!v3b_append_capture_move(
            out_moves, out_count, out_cap, partial, position
        ))) {
            *overflow = true;
        }
    }
}

static bool v3b_generate_captures_buf(
    const Position *position,
    Move *MAKHOS_RESTRICT out_moves,
    uint32_t *MAKHOS_RESTRICT out_count,
    uint32_t out_cap
) {
    *out_count = 0U;
    uint32_t remaining = v3b_fast_capturers_bitboard_ptr(position);
    if (remaining == 0U) return true;
    Move partial;
    memset(&partial, 0, sizeof(partial));
    partial.path_len = 1;
    bool overflow = false;
    while (remaining != 0U) {
        int square = pop_lsb(&remaining);
        partial.path[0] = (uint8_t)square;
        bool king = (position->kings & bit_at(square)) != 0U;
        v3b_capture_recursive(
            position, square, king, &partial, out_moves, out_count, out_cap, &overflow
        );
        if (MAKHOS_UNLIKELY(overflow)) return false;
    }
    return true;
}

static inline bool v3b_emit_quiet_move(
    const Position *position,
    uint8_t player,
    int square,
    int landing,
    bool king,
    uint32_t skip_from_to,
    Move *MAKHOS_RESTRICT out_moves,
    uint32_t *MAKHOS_RESTRICT out_count,
    uint32_t out_cap
) {
    if (MAKHOS_UNLIKELY((((uint32_t)square << 5) | (uint32_t)landing) == skip_from_to)) {
        return true;
    }
    uint32_t idx = *out_count;
    if (MAKHOS_UNLIKELY(idx >= out_cap)) {
        return false;
    }
    bool promotes = !king && (player == RED ? landing >= 28 : landing < 4);
    Move *m = &out_moves[idx];
    m->path[0] = (uint8_t)square;
    m->path[1] = (uint8_t)landing;
    m->path_len = 2;
    m->capture_count = 0;
    m->promotes = promotes ? 1 : 0;
    m->next = quiet_move(*position, player, square, landing, king, promotes);
    *out_count = idx + 1U;
    return true;
}

static bool v3b_generate_quiet_buf(
    const Position *position,
    Move *MAKHOS_RESTRICT out_moves,
    uint32_t *MAKHOS_RESTRICT out_count,
    uint32_t out_cap,
    uint32_t skip_from_to
) {
    uint8_t player = position->turn;
    uint32_t occ = position->red | position->black;
    uint32_t empty = ~occ;
    uint32_t remaining = player == RED ? position->red : position->black;
    const uint32_t *man_targets = player == RED ? v3b_man_quiet_red : v3b_man_quiet_black;
    while (remaining != 0U) {
        int square = pop_lsb(&remaining);
        if ((position->kings & bit_at(square)) == 0U) {
            uint32_t targets = man_targets[square] & empty;
            while (targets != 0U) {
                int landing = pop_lsb(&targets);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(
                    position, player, square, landing, false,
                    skip_from_to, out_moves, out_count, out_cap
                ))) {
                    return false;
                }
            }
        } else {
            uint32_t mq = v3b_king_quiet_tbl[v3b_king_main_idx(square, occ)];
            uint32_t aq = v3b_king_quiet_tbl[v3b_king_anti_idx(square, occ)];
            uint32_t lt_mask = (UINT32_C(1) << square) - 1U;
            uint32_t gt_mask = ~(lt_mask | (UINT32_C(1) << square));
            uint32_t r0 = mq & lt_mask;
            while (r0 != 0U) {
                int landing = pop_msb(&r0);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(
                    position, player, square, landing, true,
                    skip_from_to, out_moves, out_count, out_cap
                ))) return false;
            }
            uint32_t r1 = aq & lt_mask;
            while (r1 != 0U) {
                int landing = pop_msb(&r1);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(
                    position, player, square, landing, true,
                    skip_from_to, out_moves, out_count, out_cap
                ))) return false;
            }
            uint32_t r2 = aq & gt_mask;
            while (r2 != 0U) {
                int landing = pop_lsb(&r2);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(
                    position, player, square, landing, true,
                    skip_from_to, out_moves, out_count, out_cap
                ))) return false;
            }
            uint32_t r3 = mq & gt_mask;
            while (r3 != 0U) {
                int landing = pop_lsb(&r3);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(
                    position, player, square, landing, true,
                    skip_from_to, out_moves, out_count, out_cap
                ))) return false;
            }
        }
    }
    return true;
}

static inline bool v3b_decode_quiet_tt_move(
    const Position *position,
    uint16_t sig,
    Move *out_move
) {
    if (sig == 0U || ((sig >> 10) & 7U) != 0U) return false;
    uint32_t h = (uint32_t)(sig >> 13);
    if (h > 1U) return false;
    int from = (int)(sig & 31U);
    int to = (int)((sig >> 5) & 31U);
    if (from == to) return false;
    uint8_t player = position->turn;
    uint32_t from_bit = bit_at(from);
    uint32_t to_bit = bit_at(to);
    uint32_t own = player == RED ? position->red : position->black;
    uint32_t occ = position->red | position->black;
    if ((own & from_bit) == 0U || (occ & to_bit) != 0U) return false;
    bool king = (position->kings & from_bit) != 0U;
    bool promotes = (h == 1U);
    if (!king) {
        uint32_t legal = player == RED ? v3b_man_quiet_red[from] : v3b_man_quiet_black[from];
        if ((legal & to_bit) == 0U) return false;
        bool exp_promo = player == RED ? to >= 28 : to < 4;
        if (promotes != exp_promo) return false;
    } else {
        if (promotes) return false;
        uint32_t legal =
            v3b_king_quiet_tbl[v3b_king_main_idx(from, occ)] |
            v3b_king_quiet_tbl[v3b_king_anti_idx(from, occ)];
        if ((legal & to_bit) == 0U) return false;
    }
    out_move->path[0] = (uint8_t)from;
    out_move->path[1] = (uint8_t)to;
    out_move->path_len = 2;
    out_move->capture_count = 0;
    out_move->promotes = promotes ? 1 : 0;
    out_move->next = quiet_move(*position, player, from, to, king, promotes);
    return true;
}

static inline bool v3b_ensure_move_arena(NativeSearchContext *context) {
    if (MAKHOS_LIKELY(context->move_arena != NULL)) return true;
    context->move_arena = makhos_aligned_calloc64(MAX_MOVES, sizeof(Move));
    if (MAKHOS_UNLIKELY(context->move_arena == NULL)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    ++context->workspace_count;
    return true;
}

static bool v3b_generate_moves_arena(
    NativeSearchContext *context,
    const Position *position,
    int ply,
    bool has_cap,
    const Move *prefilled_first,
    uint32_t skip_from_to,
    Move **out_moves,
    uint32_t *out_count
) {
    if (!v3b_ensure_move_arena(context)) return false;
    if (MAKHOS_LIKELY(context->move_arena_top <= MAX_MOVES - 256U)) {
        Move *buf = &context->move_arena[context->move_arena_top];
        uint32_t cap = MAX_MOVES - context->move_arena_top;
        uint32_t count = 0U;
        bool ok;
        if (has_cap) {
            ok = v3b_generate_captures_buf(position, buf, &count, cap);
        } else {
            if (prefilled_first != NULL) {
                buf[0] = *prefilled_first;
                count = 1U;
            }
            ok = v3b_generate_quiet_buf(position, buf, &count, cap, skip_from_to);
        }
        if (MAKHOS_LIKELY(ok)) {
            context->move_arena_top += count;
            *out_moves = buf;
            *out_count = count;
            return true;
        }
    }
    if (context->workspace[ply] == NULL) {
        context->workspace[ply] = malloc(sizeof(*context->workspace[ply]));
        if (context->workspace[ply] == NULL) {
            context->allocation_failed = true;
            context->stopped = true;
            return false;
        }
        ++context->workspace_count;
    }
    Move *buf = context->workspace[ply]->moves;
    uint32_t count = 0U;
    bool ok;
    if (has_cap) {
        ok = v3b_generate_captures_buf(position, buf, &count, MAX_MOVES);
    } else {
        if (prefilled_first != NULL) {
            buf[0] = *prefilled_first;
            count = 1U;
        }
        ok = v3b_generate_quiet_buf(position, buf, &count, MAX_MOVES, skip_from_to);
    }
    if (MAKHOS_UNLIKELY(!ok)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    context->workspace[ply]->count = count;
    *out_moves = buf;
    *out_count = count;
    return true;
}
#else
static inline bool fast_has_capture_bitboard(Position position) {
    uint32_t own = pieces_for(position, position.turn);
    uint32_t enemy = pieces_for(position, other(position.turn));
    uint32_t occ = position.red | position.black;
    uint32_t empty = ~occ;
    uint32_t men = own & ~position.kings;
    if (men != 0U) {
        if (position.turn == RED) {
            uint32_t dl = (((men & UINT32_C(0x0f0f0f0f)) << 4) | ((men & UINT32_C(0x00e0e0e0)) << 3)) & enemy;
            if (((((dl & UINT32_C(0x0f0f0f0f)) << 4) | ((dl & UINT32_C(0x00e0e0e0)) << 3)) & empty) != 0U) return true;
            uint32_t dr = (((men & UINT32_C(0x07070707)) << 5) | ((men & UINT32_C(0x00f0f0f0)) << 4)) & enemy;
            if (((((dr & UINT32_C(0x07070707)) << 5) | ((dr & UINT32_C(0x00f0f0f0)) << 4)) & empty) != 0U) return true;
        } else {
            uint32_t ul = (((men & UINT32_C(0x0f0f0f00)) >> 4) | ((men & UINT32_C(0xe0e0e0e0)) >> 5)) & enemy;
            if (((((ul & UINT32_C(0x0f0f0f00)) >> 4) | ((ul & UINT32_C(0xe0e0e0e0)) >> 5)) & empty) != 0U) return true;
            uint32_t ur = (((men & UINT32_C(0x07070700)) >> 3) | ((men & UINT32_C(0xf0f0f0f0)) >> 4)) & enemy;
            if (((((ur & UINT32_C(0x07070700)) >> 3) | ((ur & UINT32_C(0xf0f0f0f0)) >> 4)) & empty) != 0U) return true;
        }
    }
    uint32_t kings = own & position.kings;
    while (kings != 0U) {
        int square = pop_lsb(&kings);
        for (int d = 0; d < 4; ++d) {
            for (int step = 0; step < 7; ++step) {
                int target = fast_search_king_rays[d][square][step];
                if (target < 0) break;
                uint32_t tbit = bit_at(target);
                if ((occ & tbit) == 0U) continue;
                if ((enemy & tbit) != 0U && step < 6) {
                    int landing = fast_search_king_rays[d][square][step + 1];
                    if (landing >= 0 && (occ & bit_at(landing)) == 0U) return true;
                }
                break;
            }
        }
    }
    return false;
}

static inline bool fast_has_quiet_move_bitboard(Position position) {
    uint32_t own = pieces_for(position, position.turn);
    uint32_t empty = ~(position.red | position.black);
    uint32_t kings = own & position.kings;
    uint32_t red_movers = position.turn == RED ? own : kings;
    uint32_t black_movers = position.turn == BLACK ? own : kings;
    uint32_t targets = 0U;
    if (red_movers != 0U) {
        targets |= ((red_movers & UINT32_C(0x0f0f0f0f)) << 4) |
                   ((red_movers & UINT32_C(0x00e0e0e0)) << 3) |
                   ((red_movers & UINT32_C(0x07070707)) << 5) |
                   ((red_movers & UINT32_C(0x00f0f0f0)) << 4);
    }
    if (black_movers != 0U) {
        targets |= ((black_movers & UINT32_C(0x0f0f0f00)) >> 4) |
                   ((black_movers & UINT32_C(0xe0e0e0e0)) >> 5) |
                   ((black_movers & UINT32_C(0x07070700)) >> 3) |
                   ((black_movers & UINT32_C(0xf0f0f0f0)) >> 4);
    }
    return (targets & empty) != 0U;
}
#endif
#endif

#if MAKHOS_FAST_SEARCH_MOVEGEN
static bool generate_moves_fast(Position position, MoveList *MAKHOS_RESTRICT output) {
#if MAKHOS_SPEEDPACK_V3B
    if (fast_has_capture_bitboard_ptr(&position)) {
        return v3b_generate_captures_buf(&position, output->moves, &output->count, MAX_MOVES);
    }
    output->count = 0;
    return v3b_generate_quiet_buf(&position, output->moves, &output->count, MAX_MOVES, UINT32_MAX);
#else
    if (fast_has_capture_bitboard(position)) {
        return generate_capture_moves(position, output);
    }
    output->count = 0;
    uint32_t occ = position.red | position.black;
    uint32_t remaining = pieces_for(position, position.turn);
    uint8_t player = position.turn;
    while (remaining != 0U) {
        int square = pop_lsb(&remaining);
        bool king = (position.kings & bit_at(square)) != 0U;
        int begin = king ? 0 : (player == RED ? 2 : 0);
        int end = king ? 4 : (player == RED ? 4 : 2);
        for (int d = begin; d < end; ++d) {
            if (!king) {
                int landing = fast_search_king_rays[d][square][0];
                if (landing < 0 || (occ & bit_at(landing)) != 0U) continue;
                bool promotes = player == RED ? landing >= 28 : landing < 4;
                if (MAKHOS_UNLIKELY(output->count >= MAX_MOVES)) {
                    return false;
                }
                Move *m = &output->moves[output->count++];
                memset(m, 0, sizeof(*m));
                m->path[0] = (uint8_t)square;
                m->path[1] = (uint8_t)landing;
                m->path_len = 2;
                m->promotes = promotes ? 1 : 0;
                m->next = quiet_move(position, player, square, landing, false, promotes);
            } else {
                for (int step = 0; step < 7; ++step) {
                    int landing = fast_search_king_rays[d][square][step];
                    if (landing < 0 || (occ & bit_at(landing)) != 0U) break;
                    if (MAKHOS_UNLIKELY(output->count >= MAX_MOVES)) {
                        return false;
                    }
                    Move *m = &output->moves[output->count++];
                    memset(m, 0, sizeof(*m));
                    m->path[0] = (uint8_t)square;
                    m->path[1] = (uint8_t)landing;
                    m->path_len = 2;
                    m->next = quiet_move(position, player, square, landing, true, false);
                }
            }
        }
    }
    return true;
#endif
}
#endif

static bool generate_search_moves(
    NativeSearchContext *context,
    Position position,
    int ply,
    MoveList **moves
) {
    if (context->workspace[ply] == NULL) {
        context->workspace[ply] = malloc(sizeof(*context->workspace[ply]));
        if (context->workspace[ply] == NULL) {
            context->allocation_failed = true;
            context->stopped = true;
            return false;
        }
        ++context->workspace_count;
    }
#if MAKHOS_FAST_SEARCH_MOVEGEN
    bool generated_ok = generate_moves_fast(position, context->workspace[ply]);
#else
    bool generated_ok = generate_moves_checked(position, context->workspace[ply]);
#endif
    if (MAKHOS_UNLIKELY(!generated_ok)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    SEARCH_TELEMETRY_INC(context, movegen_calls);
    SEARCH_TELEMETRY_ADD(
        context, moves_generated, context->workspace[ply]->count
    );
    *moves = context->workspace[ply];
    return true;
}

#if MAKHOS_EARLY_TT_CUTOFF
/*
 * Determine terminality without materializing every legal move.  A first
 * capture is enough: every capture removes a piece, so its mandatory sequence
 * must eventually end in a complete legal move.  For a flying king, one empty
 * adjacent square is likewise enough to prove that a quiet landing exists.
 * Keep this logic beside the search-only optimization; generate_moves remains
 * the authoritative move generator.
 */
static bool native_has_capture(Position position) {
    static const int directions[4][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1}
    };
    uint32_t own = pieces_for(position, position.turn);
    uint32_t enemy = pieces_for(position, other(position.turn));
    uint32_t occupancy = occupied(position);
    uint32_t remaining = own;

    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        bool king = (position.kings & bit_at(square)) != 0;
        int row;
        int col;
        index_to_coord(square, &row, &col);
        int begin = king ? 0 : (position.turn == RED ? 2 : 0);
        int end = king ? 4 : (position.turn == RED ? 4 : 2);

        for (int direction_index = begin; direction_index < end; ++direction_index) {
            int dr = directions[direction_index][0];
            int dc = directions[direction_index][1];
            if (!king) {
                int captured = coord_to_index(row + dr, col + dc);
                int landing = coord_to_index(row + 2 * dr, col + 2 * dc);
                if (
                    captured >= 0 && landing >= 0 &&
                    (enemy & bit_at(captured)) != 0 &&
                    (occupancy & bit_at(landing)) == 0
                ) {
                    return true;
                }
                continue;
            }

            int scan_row = row + dr;
            int scan_col = col + dc;
            while (true) {
                int target = coord_to_index(scan_row, scan_col);
                if (target < 0) break;
                uint32_t target_bit = bit_at(target);
                if ((occupancy & target_bit) == 0) {
                    scan_row += dr;
                    scan_col += dc;
                    continue;
                }
                if ((enemy & target_bit) != 0) {
                    int landing = coord_to_index(scan_row + dr, scan_col + dc);
                    if (
                        landing >= 0 &&
                        (occupancy & bit_at(landing)) == 0
                    ) {
                        return true;
                    }
                }
                break;
            }
        }
    }

    return false;
}

#if MAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY && MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY
/* Qsearch calls capture existence at every captureless leaf.  Preserve the
 * coordinate reference helper above for normal-search terminality; this
 * scoped version replaces only the man coordinate conversion with the same
 * precomputed jump geometry already used by qsearch capture generation.
 * Kings deliberately retain the coordinate scan here until a separately
 * measured, directly differential-tested king-existence implementation exists. */
static bool qsearch_has_capture_fast_man_geometry(Position position) {
    static const int8_t captured_steps[4][32] = {
        {-1, -1, -1, -1, -1, 0, 1, 2, 4, 5, 6, 7, -1, 8, 9, 10, 12, 13, 14, 15, -1, 16, 17, 18, 20, 21, 22, 23, -1, 24, 25, 26},
        {-1, -1, -1, -1, 0, 1, 2, 3, 5, 6, 7, -1, 8, 9, 10, 11, 13, 14, 15, -1, 16, 17, 18, 19, 21, 22, 23, -1, 24, 25, 26, 27},
        {4, 5, 6, 7, -1, 8, 9, 10, 12, 13, 14, 15, -1, 16, 17, 18, 20, 21, 22, 23, -1, 24, 25, 26, 28, 29, 30, 31, -1, -1, -1, -1},
        {5, 6, 7, -1, 8, 9, 10, 11, 13, 14, 15, -1, 16, 17, 18, 19, 21, 22, 23, -1, 24, 25, 26, 27, 29, 30, 31, -1, -1, -1, -1, -1}
    };
    static const int8_t landing_steps[4][32] = {
        {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, -1, 4, 5, 6, -1, 8, 9, 10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22},
        {-1, -1, -1, -1, -1, -1, -1, -1, 1, 2, 3, -1, 5, 6, 7, -1, 9, 10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1},
        {-1, 8, 9, 10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22, -1, 24, 25, 26, -1, 28, 29, 30, -1, -1, -1, -1, -1, -1, -1, -1},
        {9, 10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1, 25, 26, 27, -1, 29, 30, 31, -1, -1, -1, -1, -1, -1, -1, -1, -1}
    };
    static const int directions[4][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1}
    };
    uint32_t own = pieces_for(position, position.turn);
    uint32_t enemy = pieces_for(position, other(position.turn));
    uint32_t occupancy = occupied(position);
    uint32_t remaining = own & ~position.kings;
    int begin = position.turn == RED ? 2 : 0;
    int end = position.turn == RED ? 4 : 2;

    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        for (int direction_index = begin; direction_index < end; ++direction_index) {
            int captured = captured_steps[direction_index][square];
            int landing = landing_steps[direction_index][square];
            if (
                captured >= 0 && landing >= 0 &&
                (enemy & bit_at(captured)) != 0 &&
                (occupancy & bit_at(landing)) == 0
            ) {
                return true;
            }
        }
    }

    remaining = own & position.kings;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        int row;
        int col;
        index_to_coord(square, &row, &col);
        for (int direction_index = 0; direction_index < 4; ++direction_index) {
            int dr = directions[direction_index][0];
            int dc = directions[direction_index][1];
            int scan_row = row + dr;
            int scan_col = col + dc;
            while (true) {
                int target = coord_to_index(scan_row, scan_col);
                if (target < 0) break;
                uint32_t target_bit = bit_at(target);
                if ((occupancy & target_bit) == 0) {
                    scan_row += dr;
                    scan_col += dc;
                    continue;
                }
                if ((enemy & target_bit) != 0) {
                    int landing = coord_to_index(scan_row + dr, scan_col + dc);
                    if (
                        landing >= 0 &&
                        (occupancy & bit_at(landing)) == 0
                    ) {
                        return true;
                    }
                }
                break;
            }
        }
    }

    return false;
}
#endif

static bool native_has_legal_move(Position position) {
#if MAKHOS_FAST_SEARCH_MOVEGEN
    return fast_has_quiet_move_bitboard(position) || fast_has_capture_bitboard(position);
#else
    if (native_has_capture(position)) return true;
    static const int directions[4][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1}
    };
    uint32_t own = pieces_for(position, position.turn);
    uint32_t occupancy = occupied(position);
    uint32_t remaining = own;

    remaining = own;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        bool king = (position.kings & bit_at(square)) != 0;
        int row;
        int col;
        index_to_coord(square, &row, &col);
        int begin = king ? 0 : (position.turn == RED ? 2 : 0);
        int end = king ? 4 : (position.turn == RED ? 4 : 2);
        for (int direction_index = begin; direction_index < end; ++direction_index) {
            int landing = coord_to_index(
                row + directions[direction_index][0],
                col + directions[direction_index][1]
            );
            if (landing >= 0 && (occupancy & bit_at(landing)) == 0) {
                return true;
            }
        }
    }
    return false;
#endif
}

/* Qsearch's capture-only path has already proved that no capture exists.
 * Check only quiet mobility before declaring a terminal loss; rescanning all
 * capture rays here would duplicate the work just performed by the capture
 * generator.  This helper is intentionally search-only and does not replace
 * the authoritative full move generator. */
static bool native_has_quiet_move(Position position) {
#if MAKHOS_FAST_SEARCH_MOVEGEN
    return fast_has_quiet_move_bitboard(position);
#elif MAKHOS_FAST_QUIET_MOBILITY
    static const uint32_t red_targets[32] = {
        UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000c0), UINT32_C(0x00000080),
        UINT32_C(0x00000100), UINT32_C(0x00000300), UINT32_C(0x00000600), UINT32_C(0x00000c00),
        UINT32_C(0x00003000), UINT32_C(0x00006000), UINT32_C(0x0000c000), UINT32_C(0x00008000),
        UINT32_C(0x00010000), UINT32_C(0x00030000), UINT32_C(0x00060000), UINT32_C(0x000c0000),
        UINT32_C(0x00300000), UINT32_C(0x00600000), UINT32_C(0x00c00000), UINT32_C(0x00800000),
        UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0c000000),
        UINT32_C(0x30000000), UINT32_C(0x60000000), UINT32_C(0xc0000000), UINT32_C(0x80000000),
        UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000)
    };
    static const uint32_t black_targets[32] = {
        UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000),
        UINT32_C(0x00000001), UINT32_C(0x00000003), UINT32_C(0x00000006), UINT32_C(0x0000000c),
        UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000c0), UINT32_C(0x00000080),
        UINT32_C(0x00000100), UINT32_C(0x00000300), UINT32_C(0x00000600), UINT32_C(0x00000c00),
        UINT32_C(0x00003000), UINT32_C(0x00006000), UINT32_C(0x0000c000), UINT32_C(0x00008000),
        UINT32_C(0x00010000), UINT32_C(0x00030000), UINT32_C(0x00060000), UINT32_C(0x000c0000),
        UINT32_C(0x00300000), UINT32_C(0x00600000), UINT32_C(0x00c00000), UINT32_C(0x00800000),
        UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0c000000)
    };
    static const uint32_t king_targets[32] = {
        UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000c0), UINT32_C(0x00000080),
        UINT32_C(0x00000101), UINT32_C(0x00000303), UINT32_C(0x00000606), UINT32_C(0x00000c0c),
        UINT32_C(0x00003030), UINT32_C(0x00006060), UINT32_C(0x0000c0c0), UINT32_C(0x00008080),
        UINT32_C(0x00010100), UINT32_C(0x00030300), UINT32_C(0x00060600), UINT32_C(0x000c0c00),
        UINT32_C(0x00303000), UINT32_C(0x00606000), UINT32_C(0x00c0c000), UINT32_C(0x00808000),
        UINT32_C(0x01010000), UINT32_C(0x03030000), UINT32_C(0x06060000), UINT32_C(0x0c0c0000),
        UINT32_C(0x30300000), UINT32_C(0x60600000), UINT32_C(0xc0c00000), UINT32_C(0x80800000),
        UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0c000000)
    };
    uint32_t own = pieces_for(position, position.turn);
    uint32_t occupancy = occupied(position);
    uint32_t remaining = own & ~position.kings;
    const uint32_t *man_targets = position.turn == RED
        ? red_targets
        : black_targets;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        if ((man_targets[square] & ~occupancy) != 0) return true;
    }
    remaining = own & position.kings;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        if ((king_targets[square] & ~occupancy) != 0) return true;
    }
    return false;
#else
    static const int directions[4][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1}
    };
    uint32_t own = pieces_for(position, position.turn);
    uint32_t occupancy = occupied(position);
    uint32_t remaining = own;

    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        bool king = (position.kings & bit_at(square)) != 0;
        int row;
        int col;
        index_to_coord(square, &row, &col);
        int begin = king ? 0 : (position.turn == RED ? 2 : 0);
        int end = king ? 4 : (position.turn == RED ? 4 : 2);
        for (int direction_index = begin; direction_index < end; ++direction_index) {
            int landing = coord_to_index(
                row + directions[direction_index][0],
                col + directions[direction_index][1]
            );
            if (landing >= 0 && (occupancy & bit_at(landing)) == 0) {
                return true;
            }
        }
    }
    return false;
#endif
}
#endif

static void pack_move(MakhosPackedMove *output, const Move *move) {
    memset(output, 0, sizeof(*output));
    output->path_len = move->path_len;
    output->capture_count = move->capture_count;
    output->promotes = move->promotes;
    memcpy(output->path, move->path, move->path_len);
    memcpy(output->captured, move->captured, move->capture_count);
}

static void store_native_pv_move(NativePVMove *output, const Move *move) {
#if MAKHOS_COMPACT_PV
#if MAKHOS_SPEEDPACK_V3B
    pack_move(output, move);
#else
    memcpy(output, &move->path[0], sizeof(*output));
#endif
#else
    *output = *move;
#endif
}

static void pack_native_pv_move(
    MakhosPackedMove *output,
    const NativePVMove *move
) {
#if MAKHOS_COMPACT_PV
    *output = *move;
#else
    pack_move(output, move);
#endif
}

static uint64_t search_mix64(uint64_t value) {
    value ^= value >> 30;
    value *= UINT64_C(0xbf58476d1ce4e5b9);
    value ^= value >> 27;
    value *= UINT64_C(0x94d049bb133111eb);
    return value ^ (value >> 31);
}

static uint64_t search_position_board_component(Position position) {
    return search_mix64(((uint64_t)position.black << 32) | position.red);
}

static uint64_t search_position_state_component(Position position) {
    return
        ((uint64_t)position.kings << 17) |
        ((uint64_t)position.turn << 9) |
        position.reversible_plies;
}

static uint64_t search_position_key_from_components(
    uint64_t board_component,
    uint64_t state_component
) {
    uint64_t key = board_component ^ search_mix64(state_component);
    return key == 0 ? UINT64_C(1) : key;
}

static uint64_t search_position_state_input(uint64_t state) {
    const uint64_t state_salt = UINT64_C(0x9e3779b97f4a7c15);
#if MAKHOS_STRICT_SEARCH_POSITION_KEY
#if MAKHOS_STRICT_SEARCH_POSITION_KEY_COMPAT
    /* This matches strict XOR on the king/clock fields, but preserves the
     * redundant BLACK turn bit.  RED=1 and BLACK=2 remain injective through
     * turn bit 9, while common Black roots retain their legacy key. */
    return (state | state_salt) ^
        (state & (state_salt &
            ((UINT64_C(0xffffffff) << 17) | UINT64_C(0xff))));
#else
    /* The packed fields must be salted bijectively.  OR would erase every
     * state bit that is also set in the salt, creating deterministic TT
     * aliases between different king masks and reversible clocks. */
    return state ^ state_salt;
#endif
#else
    return state | state_salt;
#endif
}

static uint64_t search_position_key(Position position) {
    return search_position_key_from_components(
        search_position_board_component(position),
        search_position_state_input(search_position_state_component(position))
    );
}

#if MAKHOS_TT_CLOCKLESS_KEY
/* Clock-off state: the line clock is reduced to "zero or not" (the NNUE clock
 * bucket 0 differs from 1; a reversible clock only matters below the 79-ply
 * line horizon and for the repetition scan bound, neither of which is stored
 * as a score).  The flag sits at bit 8 and a marker at bit 56: the clocked
 * state never sets either (clock bits 0-7, turn bit 9, kings bits 17-48), so
 * a clockless key never equals a clocked key of another rule set that shares
 * the table, and the salt of every key mode (OR, XOR, compat) leaves both
 * bits intact, unlike bit 0, which the legacy OR salt erases. */
static uint64_t search_position_state_component_clockless(Position position) {
    return
        ((uint64_t)position.kings << 17) |
        ((uint64_t)position.turn << 9) |
        (UINT64_C(1) << 56) |
        (position.reversible_plies != 0 ? UINT64_C(1) << 8 : UINT64_C(0));
}

static uint64_t search_position_state_component_for(
    bool clock_off,
    Position position
) {
    return clock_off
        ? search_position_state_component_clockless(position)
        : search_position_state_component(position);
}

static uint64_t search_position_key_for(bool clock_off, Position position) {
    if (!clock_off) return search_position_key(position);
    return search_position_key_from_components(
        search_position_board_component(position),
        search_position_state_input(
            search_position_state_component_clockless(position))
    );
}
#define SEARCH_KEY_FOR(clock_off, position)     search_position_key_for((clock_off), (position))
#define SEARCH_STATE_FOR(clock_off, position)     search_position_state_component_for((clock_off), (position))
#else
#define SEARCH_KEY_FOR(clock_off, position) search_position_key(position)
#define SEARCH_STATE_FOR(clock_off, position)     search_position_state_component(position)
#endif

#if MAKHOS_QSEARCH_TT_CENSUS
/* The census is deliberately keyed with the injective state encoding even
 * when the production main TT is still using its legacy OR-salt key.  This
 * prevents the measurement table from turning a correctness defect into a
 * false transposition signal. */
static uint64_t search_qtt_census_key(Position position) {
    return search_position_key_from_components(
        search_position_board_component(position),
        search_position_state_component(position) ^
            UINT64_C(0x9e3779b97f4a7c15)
    );
}

static void record_qtt_census(
    NativeSearchContext *context,
    Position position
) {
    if (
        context->qtt_census == NULL ||
        context->qtt_census_count == 0 ||
        context->repetition_limit != 0
    ) {
        return;
    }
    uint64_t key = search_qtt_census_key(position);
    size_t index = (size_t)(key & (context->qtt_census_count - 1));
    NativeQttCensusEntry *entry = &context->qtt_census[index];
    ++context->qtt_census_telemetry.capture_nodes;
    ++context->qtt_census_telemetry.probes;
    if (entry->generation == context->generation) {
        if (entry->key == key) {
            ++context->qtt_census_telemetry.same_key_hits;
        } else if (entry->key != 0) {
            ++context->qtt_census_telemetry.collisions;
        }
    }
    entry->key = key;
    entry->generation = context->generation;
    ++context->qtt_census_telemetry.stores;
}
#endif

#if MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX
static void search_position_key_with_legacy_tt_index(
    bool clock_off,
    Position position,
    uint64_t *key,
    uint64_t *legacy_index_key
) {
    const uint64_t state_salt = UINT64_C(0x9e3779b97f4a7c15);
    uint64_t board_component = search_position_board_component(position);
    uint64_t state = SEARCH_STATE_FOR(clock_off, position);
    (void)clock_off;
    *key = search_position_key_from_components(
        board_component, search_position_state_input(state)
    );
    *legacy_index_key = search_position_key_from_components(
        board_component, state | state_salt
    );
}
#endif

static uint64_t search_repetition_key(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    uint8_t turn
) {
    uint64_t key = search_mix64(((uint64_t)black << 32) | red);
    key ^= search_mix64(
        ((uint64_t)kings << 17) |
        ((uint64_t)turn << 9) |
        UINT64_C(0xd1b54a32d192ed03)
    );
    return key == 0 ? UINT64_C(1) : key;
}

static bool same_history_entry(
    const MakhosHistoryEntry *entry,
    Position position
) {
    return
        entry->red == position.red &&
        entry->black == position.black &&
        entry->kings == position.kings &&
        entry->turn == position.turn;
}

static void prepare_history_lookup(NativeSearchContext *context) {
    context->history_lookup_ready = false;
    if (
        context->repetition_limit == 0 ||
        context->initial_history == NULL ||
        context->initial_history_count < 32
    ) {
        return;
    }
#if SIZE_MAX / 2 < UINT32_MAX
    if ((size_t)context->initial_history_count > SIZE_MAX / 2) return;
#endif
    size_t wanted = 16;
    while (wanted < (size_t)context->initial_history_count * 2) {
        if (wanted > SIZE_MAX / 2) return;
        wanted *= 2;
    }
    if (wanted > SIZE_MAX / sizeof(*context->history_lookup)) return;
    if (context->history_lookup_capacity < wanted) {
        NativeHistoryLookupEntry *resized = realloc(
            context->history_lookup,
            wanted * sizeof(*resized)
        );
        if (resized == NULL) return;
        context->history_lookup = resized;
        context->history_lookup_capacity = wanted;
    }
    memset(
        context->history_lookup,
        0,
        context->history_lookup_capacity * sizeof(*context->history_lookup)
    );
    size_t mask = context->history_lookup_capacity - 1;
    for (uint32_t index = 0; index < context->initial_history_count; ++index) {
        MakhosHistoryEntry entry = context->initial_history[index];
        uint64_t key = search_repetition_key(
            entry.red, entry.black, entry.kings, entry.turn
        );
        size_t slot = (size_t)key & mask;
        while (context->history_lookup[slot].key != 0) {
            const MakhosHistoryEntry *stored =
                &context->history_lookup[slot].entry;
            if (
                stored->red == entry.red && stored->black == entry.black &&
                stored->kings == entry.kings && stored->turn == entry.turn
            ) {
                /* Preserve the original first-match behavior for duplicates. */
                key = 0;
                break;
            }
            slot = (slot + 1) & mask;
        }
        if (key != 0) {
            context->history_lookup[slot].key = key;
            context->history_lookup[slot].entry = entry;
        }
    }
    context->history_lookup_ready = true;
}

static int search_repetition_count(
    const NativeSearchContext *context,
    Position position,
    int ply
#if MAKHOS_REPETITION_CENSUS
    ,
    bool qsearch
#endif
) {
    int count = 0;
#if MAKHOS_REPETITION_CENSUS
    NativeSearchContext *mutable_context = (NativeSearchContext *)context;
    MakhosRepetitionCensusTelemetry *census =
        &mutable_context->repetition_census_telemetry;
    ++census->calls;
    if (qsearch) {
        ++census->qsearch_calls;
    } else {
        ++census->normal_calls;
    }
#endif
    if (context->history_lookup_ready) {
#if MAKHOS_REPETITION_CENSUS
        ++census->initial_hash_calls;
#endif
        uint64_t key = search_repetition_key(
            position.red, position.black, position.kings, position.turn
        );
        size_t mask = context->history_lookup_capacity - 1;
        size_t slot = (size_t)key & mask;
        while (context->history_lookup[slot].key != 0) {
#if MAKHOS_REPETITION_CENSUS
            ++census->initial_hash_probes;
#endif
            const MakhosHistoryEntry *entry =
                &context->history_lookup[slot].entry;
            if (same_history_entry(entry, position)) {
                count += entry->count;
#if MAKHOS_REPETITION_CENSUS
                ++census->initial_hits;
#endif
                break;
            }
            slot = (slot + 1) & mask;
        }
    } else if (context->initial_history != NULL) {
#if MAKHOS_REPETITION_CENSUS
        ++census->initial_linear_calls;
#endif
        for (uint32_t index = 0; index < context->initial_history_count; ++index) {
#if MAKHOS_REPETITION_CENSUS
            ++census->initial_linear_entries;
#endif
            const MakhosHistoryEntry *entry = &context->initial_history[index];
            if (same_history_entry(entry, position)) {
                count += entry->count;
#if MAKHOS_REPETITION_CENSUS
                ++census->initial_hits;
#endif
                break;
            }
        }
    }
    int line_begin = context->initial_history != NULL ? 1 : 0;
    int earliest = ply - (int)position.reversible_plies;
    if (earliest < line_begin) earliest = line_begin;
#if MAKHOS_REPETITION_CENSUS
    uint64_t line_entries = 0;
#endif
    for (int index = ply; index >= earliest; index -= 2) {
#if MAKHOS_REPETITION_CENSUS
        ++line_entries;
#endif
        if (same_search_position(context->line[index], position)) {
            ++count;
#if MAKHOS_REPETITION_CENSUS
            ++census->line_matches;
#endif
        }
    }
#if MAKHOS_REPETITION_CENSUS
    census->line_entries += line_entries;
    if (line_entries == 0) {
        ++census->span_zero;
    } else if (line_entries <= 4) {
        ++census->span_1_4;
    } else if (line_entries <= 16) {
        ++census->span_5_16;
    } else {
        ++census->span_17_plus;
    }
    if (count >= context->repetition_limit) {
        ++census->draw_hits;
    }
#endif
    return count;
}

#if MAKHOS_SPEEDPACK_V3B
static void prepare_history_lookup_from(
    NativeSearchContext *context,
    const MakhosHistoryEntry *entries,
    uint32_t entry_count
) {
    context->history_lookup_ready = false;
    if (context->repetition_limit == 0 || entries == NULL || entry_count < 32U) {
        return;
    }
#if SIZE_MAX / 2 < UINT32_MAX
    if ((size_t)entry_count > SIZE_MAX / 2U) return;
#endif
    size_t wanted = 16U;
    while (wanted < (size_t)entry_count * 2U) {
        if (wanted > SIZE_MAX / 2U) return;
        wanted *= 2U;
    }
    if (wanted > SIZE_MAX / sizeof(*context->history_lookup)) return;
    if (context->history_lookup_capacity < wanted) {
        NativeHistoryLookupEntry *resized = realloc(
            context->history_lookup,
            wanted * sizeof(*resized)
        );
        if (resized == NULL) return;
        context->history_lookup = resized;
        context->history_lookup_capacity = wanted;
    }
    memset(
        context->history_lookup,
        0,
        context->history_lookup_capacity * sizeof(*context->history_lookup)
    );
    size_t mask = context->history_lookup_capacity - 1U;
    for (uint32_t index = 0U; index < entry_count; ++index) {
        MakhosHistoryEntry entry = entries[index];
        uint64_t key = search_repetition_key(
            entry.red, entry.black, entry.kings, entry.turn
        );
        size_t slot = (size_t)key & mask;
        while (context->history_lookup[slot].key != 0U) {
            const MakhosHistoryEntry *stored = &context->history_lookup[slot].entry;
            if (
                stored->red == entry.red && stored->black == entry.black &&
                stored->kings == entry.kings && stored->turn == entry.turn
            ) {
                key = 0U;
                break;
            }
            slot = (slot + 1U) & mask;
        }
        if (key != 0U) {
            context->history_lookup[slot].key = key;
            context->history_lookup[slot].entry = entry;
        }
    }
    context->history_lookup_ready = true;
}

static void prepare_root_history_filter(
    NativeSearchContext *context,
    const Position *root
) {
    context->filtered_history_count = 0U;
    context->has_sub_root_history = false;
    context->filtered_history_ready = false;
    if (context->repetition_limit == 0U) return;
    if (context->initial_history == NULL || context->initial_history_count == 0U) {
        context->history_lookup_ready = false;
        context->filtered_history_ready = true;
        return;
    }
    if ((size_t)context->initial_history_count > context->filtered_history_capacity) {
#if SIZE_MAX <= UINT32_MAX
        if ((size_t)context->initial_history_count > SIZE_MAX / sizeof(*context->filtered_history)) {
            return;
        }
#endif
        MakhosHistoryEntry *resized = realloc(
            context->filtered_history,
            (size_t)context->initial_history_count * sizeof(*resized)
        );
        if (resized == NULL) return;
        context->filtered_history = resized;
        context->filtered_history_capacity = (size_t)context->initial_history_count;
    }
    int r_red = native_count_bits(root->red);
    int r_black = native_count_bits(root->black);
    int r_rmen = native_count_bits(root->red & ~root->kings);
    int r_bmen = native_count_bits(root->black & ~root->kings);
    uint32_t kept = 0U;
    bool sub_root = false;
    for (uint32_t index = 0U; index < context->initial_history_count; ++index) {
        const MakhosHistoryEntry *h = &context->initial_history[index];
        int h_red = native_count_bits(h->red);
        int h_black = native_count_bits(h->black);
        int h_rmen = native_count_bits(h->red & ~h->kings);
        int h_bmen = native_count_bits(h->black & ~h->kings);
        if (h_red <= r_red && h_black <= r_black && h_rmen <= r_rmen && h_bmen <= r_bmen) {
            context->filtered_history[kept++] = *h;
            if (h_red < r_red || h_black < r_black || h_rmen < r_rmen || h_bmen < r_bmen) {
                sub_root = true;
            }
        }
    }
    context->filtered_history_count = kept;
    context->has_sub_root_history = sub_root;
    prepare_history_lookup_from(context, context->filtered_history, kept);
    context->filtered_history_ready = true;
}

static inline int search_repetition_count_ptr(
    const NativeSearchContext *context,
    const Position *position,
    int ply
#if MAKHOS_REPETITION_CENSUS
    ,
    bool qsearch
#endif
) {
#if MAKHOS_REPETITION_CENSUS
    return search_repetition_count(context, *position, ply, qsearch);
#else
    if (MAKHOS_LIKELY(context->filtered_history_ready)) {
        /* Catch #1 safe: reversible_plies < ply strictly proves a post-root
         * capture or promotion even under MAKHOS_NO_PROGRESS_OFF (clock-off). */
        if (
            ply >= 1 &&
            !context->has_sub_root_history &&
            (int)position->reversible_plies < ply
        ) {
            if (position->reversible_plies < 2) return 1;
            int count = 1;
            int earliest = ply - (int)position->reversible_plies;
            for (int index = ply - 2; index >= earliest; index -= 2) {
                if (same_search_position_ptr(&context->line[index], position)) {
                    ++count;
                }
            }
            return count;
        }
        int count = 0;
        if (context->filtered_history_count > 0U) {
            if (context->history_lookup_ready) {
                uint64_t key = search_repetition_key(
                    position->red, position->black, position->kings, position->turn
                );
                size_t mask = context->history_lookup_capacity - 1U;
                size_t slot = (size_t)key & mask;
                while (context->history_lookup[slot].key != 0U) {
                    const MakhosHistoryEntry *entry = &context->history_lookup[slot].entry;
                    if (same_history_entry_ptr(entry, position)) {
                        count += entry->count;
                        break;
                    }
                    slot = (slot + 1U) & mask;
                }
            } else {
                for (uint32_t index = 0U; index < context->filtered_history_count; ++index) {
                    const MakhosHistoryEntry *entry = &context->filtered_history[index];
                    if (same_history_entry_ptr(entry, position)) {
                        count += entry->count;
                        break;
                    }
                }
            }
        }
        int line_begin = context->initial_history != NULL ? 1 : 0;
        int earliest = ply - (int)position->reversible_plies;
        if (earliest < line_begin) earliest = line_begin;
        if (ply >= earliest) {
            ++count;
            for (int index = ply - 2; index >= earliest; index -= 2) {
                if (same_search_position_ptr(&context->line[index], position)) {
                    ++count;
                }
            }
        }
        return count;
    }
    return search_repetition_count(context, *position, ply);
#endif
}
#endif

#if MAKHOS_SPEEDPACK_V3B
static inline void makhos_ensure_qpc_freq(void) {
    makhos_os_monotonic_init();
}

static inline int64_t search_now_ticks(void) {
    return makhos_os_monotonic_ticks();
}

static inline int64_t search_deadline_ticks_from_now(int64_t now_ticks, int time_ms) {
    return makhos_os_deadline_ticks(now_ticks, time_ms);
}
#endif

static double search_now_seconds(void) {
    return makhos_os_monotonic_seconds();
}

#if MAKHOS_SPEEDPACK_V3B || MAKHOS_PERSISTENT_SMP_POOL
static inline bool search_deadline_reached(const NativeSearchContext *context) {
#if MAKHOS_SPEEDPACK_V3B
    if (MAKHOS_LIKELY(makhos_os_monotonic_freq() > 0)) {
        return search_now_ticks() >= context->deadline_ticks;
    }
#endif
    return search_now_seconds() >= context->deadline;
}
#endif

static bool search_time_expired(NativeSearchContext *context) {
#if MAKHOS_PERSISTENT_SMP_POOL
    if (MAKHOS_UNLIKELY(context->stopped)) return true;
#if MAKHOS_NATIVE_ROOT_PVS_SMP
    if (
        context->root_pvs_control != NULL &&
        atomic_load_explicit(
            &context->root_pvs_control->stop,
            memory_order_acquire
        )
    ) {
        context->stopped = true;
        return true;
    }
#endif
    if (MAKHOS_UNLIKELY((context->nodes & UINT64_C(1023)) == 0)) {
#if MAKHOS_NATIVE_LAZY_SMP
        if (context->lazy_smp_control != NULL) {
            if (atomic_load_explicit(
                &context->lazy_smp_control->stop,
                memory_order_relaxed
            )) {
                context->stopped = true;
                return true;
            }
            if (
                context->lazy_worker_index == 0U &&
                context->has_deadline &&
                search_deadline_reached(context)
            ) {
                context->stopped = true;
                atomic_store_explicit(
                    &context->lazy_smp_control->stop,
                    true,
                    memory_order_release
                );
                return true;
            }
            return false;
        }
#endif
        if (context->has_deadline && search_deadline_reached(context)) {
            context->stopped = true;
            return true;
        }
    }
    return false;
#else
    if (context->stopped) return true;
#if MAKHOS_NATIVE_LAZY_SMP
    if (
        context->lazy_smp_control != NULL &&
        atomic_load_explicit(
            &context->lazy_smp_control->stop,
            memory_order_acquire
        )
    ) {
        context->stopped = true;
        return true;
    }
#endif
#if MAKHOS_NATIVE_ROOT_PVS_SMP
    if (
        context->root_pvs_control != NULL &&
        atomic_load_explicit(
            &context->root_pvs_control->stop,
            memory_order_acquire
        )
    ) {
        context->stopped = true;
        return true;
    }
#endif
    if (
        context->has_deadline &&
        (context->nodes & UINT64_C(1023)) == 0 &&
#if MAKHOS_SPEEDPACK_V3B
        search_deadline_reached(context)
#else
        search_now_seconds() >= context->deadline
#endif
    ) {
        context->stopped = true;
#if MAKHOS_NATIVE_LAZY_SMP
        if (context->lazy_smp_control != NULL) {
            atomic_store_explicit(
                &context->lazy_smp_control->stop,
                true,
                memory_order_release
            );
        }
#endif
    }
    return context->stopped;
#endif
}

static const int16_t search_red_man_score[32] = {
    111, 111, 111, 111, 101, 107, 107, 107,
    114, 118, 118, 108, 118, 128, 128, 124,
    137, 141, 141, 131, 151, 161, 161, 157,
    182, 182, 182, 176, 96, 96, 96, 96
};
static const int16_t search_black_man_score[32] = {
    96, 96, 96, 96, 176, 182, 182, 182,
    157, 161, 161, 151, 131, 141, 141, 137,
    124, 128, 128, 118, 108, 118, 118, 114,
    107, 107, 107, 101, 111, 111, 111, 111
};
/* Includes the PST edge penalty and the king-activity edge penalty. */
static const int16_t search_king_score[32] = {
    310, 310, 310, 322, 310, 330, 330, 342,
    330, 350, 362, 310, 310, 350, 362, 330,
    330, 362, 350, 310, 310, 362, 350, 330,
    342, 330, 330, 310, 322, 310, 310, 310
};
static const uint32_t search_red_support[32] = {
    0, 0, 0, 0,
    UINT32_C(0x00000001), UINT32_C(0x00000003), UINT32_C(0x00000006), UINT32_C(0x0000000c),
    UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000c0), UINT32_C(0x00000080),
    UINT32_C(0x00000100), UINT32_C(0x00000300), UINT32_C(0x00000600), UINT32_C(0x00000c00),
    UINT32_C(0x00003000), UINT32_C(0x00006000), UINT32_C(0x0000c000), UINT32_C(0x00008000),
    UINT32_C(0x00010000), UINT32_C(0x00030000), UINT32_C(0x00060000), UINT32_C(0x000c0000),
    UINT32_C(0x00300000), UINT32_C(0x00600000), UINT32_C(0x00c00000), UINT32_C(0x00800000),
    UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0c000000)
};
static const uint32_t search_black_support[32] = {
    UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000c0), UINT32_C(0x00000080),
    UINT32_C(0x00000100), UINT32_C(0x00000300), UINT32_C(0x00000600), UINT32_C(0x00000c00),
    UINT32_C(0x00003000), UINT32_C(0x00006000), UINT32_C(0x0000c000), UINT32_C(0x00008000),
    UINT32_C(0x00010000), UINT32_C(0x00030000), UINT32_C(0x00060000), UINT32_C(0x000c0000),
    UINT32_C(0x00300000), UINT32_C(0x00600000), UINT32_C(0x00c00000), UINT32_C(0x00800000),
    UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0c000000),
    UINT32_C(0x30000000), UINT32_C(0x60000000), UINT32_C(0xc0000000), UINT32_C(0x80000000),
    0, 0, 0, 0
};
static const uint32_t search_red_passed_cone[32] = {
    UINT32_C(0x08844230), UINT32_C(0x00089560), UINT32_C(0x00112ac0), UINT32_C(0x11224480),
    UINT32_C(0x84422100), UINT32_C(0x08845300), UINT32_C(0x0019a600), UINT32_C(0x11224c00),
    UINT32_C(0x84423000), UINT32_C(0x08956000), UINT32_C(0x112ac000), UINT32_C(0x22448000),
    UINT32_C(0x42210000), UINT32_C(0x84530000), UINT32_C(0x19a60000), UINT32_C(0x224c0000),
    UINT32_C(0x42300000), UINT32_C(0x95600000), UINT32_C(0x2ac00000), UINT32_C(0x44800000),
    UINT32_C(0x21000000), UINT32_C(0x53000000), UINT32_C(0xa6000000), UINT32_C(0x4c000000),
    UINT32_C(0x30000000), UINT32_C(0x60000000), UINT32_C(0xc0000000), UINT32_C(0x80000000),
    0, 0, 0, 0
};
static const uint32_t search_black_passed_cone[32] = {
    0, 0, 0, 0,
    UINT32_C(0x00000001), UINT32_C(0x00000003), UINT32_C(0x00000006), UINT32_C(0x0000000c),
    UINT32_C(0x00000032), UINT32_C(0x00000065), UINT32_C(0x000000ca), UINT32_C(0x00000084),
    UINT32_C(0x00000122), UINT32_C(0x00000354), UINT32_C(0x000006a9), UINT32_C(0x00000c42),
    UINT32_C(0x00003244), UINT32_C(0x00006598), UINT32_C(0x0000ca21), UINT32_C(0x00008442),
    UINT32_C(0x00012244), UINT32_C(0x00035488), UINT32_C(0x0006a910), UINT32_C(0x000c4221),
    UINT32_C(0x00324488), UINT32_C(0x00659800), UINT32_C(0x00ca2110), UINT32_C(0x00844221),
    UINT32_C(0x01224488), UINT32_C(0x03548800), UINT32_C(0x06a91000), UINT32_C(0x0c422110)
};
static const uint32_t search_diagonal_neighbors[32] = {
    UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000c0), UINT32_C(0x00000080),
    UINT32_C(0x00000101), UINT32_C(0x00000303), UINT32_C(0x00000606), UINT32_C(0x00000c0c),
    UINT32_C(0x00003030), UINT32_C(0x00006060), UINT32_C(0x0000c0c0), UINT32_C(0x00008080),
    UINT32_C(0x00010100), UINT32_C(0x00030300), UINT32_C(0x00060600), UINT32_C(0x000c0c00),
    UINT32_C(0x00303000), UINT32_C(0x00606000), UINT32_C(0x00c0c000), UINT32_C(0x00808000),
    UINT32_C(0x01010000), UINT32_C(0x03030000), UINT32_C(0x06060000), UINT32_C(0x0c0c0000),
    UINT32_C(0x30300000), UINT32_C(0x60600000), UINT32_C(0xc0c00000), UINT32_C(0x80800000),
    UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0c000000)
};
static const int16_t search_red_passed_bonus[32] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    30, 30, 30, 30, 50, 50, 50, 50, 70, 70, 70, 70, 90, 90, 90, 90
};
static const int16_t search_black_passed_bonus[32] = {
    90, 90, 90, 90, 70, 70, 70, 70, 50, 50, 50, 50, 30, 30, 30, 30,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

static int native_evaluate(Position position, uint8_t perspective) {
    uint32_t red_men = position.red & ~position.kings;
    uint32_t black_men = position.black & ~position.kings;
    uint32_t red_kings = position.red & position.kings;
    uint32_t black_kings = position.black & position.kings;
    int red_man_count = native_count_bits(red_men);
    int black_man_count = native_count_bits(black_men);
    int red_king_count = native_count_bits(red_kings);
    int black_king_count = native_count_bits(black_kings);
    int red_total = red_man_count + red_king_count;
    int black_total = black_man_count + black_king_count;
    if (red_total == 0) return perspective == RED ? -999999 : 999999;
    if (black_total == 0) return perspective == RED ? 999999 : -999999;

    int red_score = 0;
    int black_score = 0;
    uint32_t remaining = red_men;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        red_score += search_red_man_score[square];
        if ((position.red & search_red_support[square]) != 0) {
            red_score += 8;
        }
        if (
            search_red_passed_bonus[square] != 0 &&
            (position.black & search_red_passed_cone[square]) == 0
        ) {
            red_score += search_red_passed_bonus[square];
        }
    }
    remaining = black_men;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        black_score += search_black_man_score[square];
        if ((position.black & search_black_support[square]) != 0) {
            black_score += 8;
        }
        if (
            search_black_passed_bonus[square] != 0 &&
            (position.red & search_black_passed_cone[square]) == 0
        ) {
            black_score += search_black_passed_bonus[square];
        }
    }

    if (black_man_count > 0) {
        int back_count = native_count_bits(red_men & UINT32_C(0x0000000f));
        if (back_count >= 2) red_score += 15;
    }
    if (red_man_count > 0) {
        int back_count = native_count_bits(black_men & UINT32_C(0xf0000000));
        if (back_count >= 2) black_score += 15;
    }

    int material_difference =
        red_man_count * 100 + red_king_count * 330 -
        black_man_count * 100 - black_king_count * 330;
    int total_pieces = red_total + black_total;
    if (total_pieces <= 8 && material_difference != 0) {
        int simplification = (16 - total_pieces) * 6;
        if (material_difference > 0) red_score += simplification;
        else black_score += simplification;
    }

    uint32_t empty = ~occupied(position);
    remaining = red_kings;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        red_score += search_king_score[square];
        red_score += native_count_bits(
            search_diagonal_neighbors[square] & empty
        ) * 4;
    }
    remaining = black_kings;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        black_score += search_king_score[square];
        black_score += native_count_bits(
            search_diagonal_neighbors[square] & empty
        ) * 4;
    }

#if MAKHOS_ENDGAME_KING_VALUE != 330 || MAKHOS_ENDGAME_KING_EDGE != -12
    /*
     * Exact 4/5/6-piece WDL labels support different Thai-king endgame terms.
     * Apply them fully through seven pieces and taper back to the accepted
     * middlegame values by thirteen pieces.  Compile-time switches keep each
     * strength experiment isolated from the production-default evaluator.
     */
    if (total_pieces <= 12) {
        int blend = total_pieces <= 7 ? 6 : 13 - total_pieces;
#if MAKHOS_ENDGAME_KING_VALUE != 330
        int correction = (MAKHOS_ENDGAME_KING_VALUE - 330) * blend / 6;
        red_score += red_king_count * correction;
        black_score += black_king_count * correction;
#endif
#if MAKHOS_ENDGAME_KING_EDGE != -12
        int edge_correction = (MAKHOS_ENDGAME_KING_EDGE + 12) * blend / 6;
        red_score += native_count_bits(red_kings & UINT32_C(0xf818181f))
            * edge_correction;
        black_score += native_count_bits(black_kings & UINT32_C(0xf818181f))
            * edge_correction;
#endif
    }
#endif

#if MAKHOS_FITTED_ENDGAME_EVAL
    /*
     * Exact-WDL fit, restricted to the sampled 4/5/6-piece region.  The
     * fixed-point weights are rounded from build/exact_wdl_eval_fit_v1.json
     * and deliberately replace the complete handcrafted feature vector only
     * in this endgame gate; the accepted middlegame evaluator is untouched.
     */
    if (total_pieces <= 6) {
        enum {
            FIT_SCALE = 1000,
            FIT_KINGS = 204300,
            FIT_MAN_PST = 1116,
            FIT_KING_PST = -219,
            FIT_SUPPORT = 835,
            FIT_BACK_RANK = 1283,
            FIT_PASSED = 610,
            FIT_SIMPLIFICATION = 1211,
            FIT_KING_EDGE = 30700,
            FIT_KING_MOBILITY = 10455
        };
        int red_man_pst = 0;
        int black_man_pst = 0;
        int red_support = 0;
        int black_support = 0;
        int red_passed = 0;
        int black_passed = 0;
        uint32_t fit_remaining = red_men;
        while (fit_remaining != 0) {
            int square = pop_lsb(&fit_remaining);
            red_man_pst += search_red_man_score[square] - 100;
            if ((position.red & search_red_support[square]) != 0) {
                ++red_support;
            }
            if (search_red_passed_bonus[square] != 0 &&
                (position.black & search_red_passed_cone[square]) == 0) {
                red_passed += search_red_passed_bonus[square];
            }
        }
        fit_remaining = black_men;
        while (fit_remaining != 0) {
            int square = pop_lsb(&fit_remaining);
            black_man_pst += search_black_man_score[square] - 100;
            if ((position.black & search_black_support[square]) != 0) {
                ++black_support;
            }
            if (search_black_passed_bonus[square] != 0 &&
                (position.red & search_black_passed_cone[square]) == 0) {
                black_passed += search_black_passed_bonus[square];
            }
        }
        int red_back_rank = black_man_count > 0 &&
            native_count_bits(red_men & UINT32_C(0x0000000f)) >= 2;
        int black_back_rank = red_man_count > 0 &&
            native_count_bits(black_men & UINT32_C(0xf0000000)) >= 2;
        int red_simplification = 0;
        int black_simplification = 0;
        if (material_difference != 0) {
            int simplification = 16 - total_pieces;
            if (material_difference > 0) red_simplification = simplification;
            else black_simplification = simplification;
        }
        int red_king_pst = 0;
        int black_king_pst = 0;
        int red_edge_count = 0;
        int black_edge_count = 0;
        int red_mobility = 0;
        int black_mobility = 0;
        fit_remaining = red_kings;
        while (fit_remaining != 0) {
            int square = pop_lsb(&fit_remaining);
            bool edge = (UINT32_C(0xf818181f) & bit_at(square)) != 0;
            int king_pst = search_king_score[square] - 330 + (edge ? 12 : 0);
            red_king_pst += king_pst;
            red_edge_count += edge;
            red_mobility += native_count_bits(
                search_diagonal_neighbors[square] & empty
            );
        }
        fit_remaining = black_kings;
        while (fit_remaining != 0) {
            int square = pop_lsb(&fit_remaining);
            bool edge = (UINT32_C(0xf818181f) & bit_at(square)) != 0;
            int king_pst = search_king_score[square] - 330 + (edge ? 12 : 0);
            black_king_pst += king_pst;
            black_edge_count += edge;
            black_mobility += native_count_bits(
                search_diagonal_neighbors[square] & empty
            );
        }
        int direction = perspective == RED ? 1 : -1;
        int men_feature = direction * (red_man_count - black_man_count);
        int kings_feature = direction * (red_king_count - black_king_count);
        int man_pst_feature = direction * (red_man_pst - black_man_pst);
        int king_pst_feature = direction * (red_king_pst - black_king_pst);
        int support_feature = direction * (red_support - black_support);
        int back_rank_feature = direction * (red_back_rank - black_back_rank);
        int passed_feature = direction * (red_passed - black_passed);
        int simplification_feature = direction *
            (red_simplification - black_simplification);
        int edge_score = direction *
            (-12 * red_edge_count + 12 * black_edge_count);
        int edge_feature = edge_score / -12;
        int mobility_feature = direction * (red_mobility - black_mobility);
        int64_t fitted_scaled =
            (int64_t)men_feature * 100 * FIT_SCALE +
            (int64_t)kings_feature * FIT_KINGS +
            (int64_t)man_pst_feature * FIT_MAN_PST +
            (int64_t)king_pst_feature * FIT_KING_PST +
            (int64_t)support_feature * FIT_SUPPORT +
            (int64_t)back_rank_feature * FIT_BACK_RANK +
            (int64_t)passed_feature * FIT_PASSED +
            (int64_t)simplification_feature * FIT_SIMPLIFICATION +
            (int64_t)edge_feature * FIT_KING_EDGE +
            (int64_t)mobility_feature * FIT_KING_MOBILITY;
        return (int)(fitted_scaled / FIT_SCALE);
    }
#endif

    int score = red_score - black_score;
    return perspective == RED ? score : -score;
}

#if MAKHOS_CORR_HIST
static inline uint32_t corr_men_index(Position position) {
    uint32_t red_men = position.red & ~position.kings;
    uint32_t black_men = position.black & ~position.kings;
    return (uint32_t)(search_mix64(((uint64_t)black_men << 32) | (uint64_t)red_men) & 4095U);
}

static inline uint32_t corr_mat_index(Position position) {
    uint32_t rm = (uint32_t)native_count_bits(position.red & ~position.kings);
    uint32_t rk = (uint32_t)native_count_bits(position.red & position.kings);
    uint32_t bm = (uint32_t)native_count_bits(position.black & ~position.kings);
    uint32_t bk = (uint32_t)native_count_bits(position.black & position.kings);
    uint64_t sig = (uint64_t)(bm | (bk << 4) | (rm << 8) | (rk << 12));
    return (uint32_t)(search_mix64(sig) & 1023U);
}

static inline int apply_corr_hist(
    const NativeSearchContext *context,
    Position position,
    uint8_t perspective,
    int raw
) {
    if (
        perspective != position.turn ||
        raw <= -1900 || raw >= 1900 ||
        native_count_bits(occupied(position)) < 7
    ) {
        return raw;
    }
    int side = perspective == RED ? 0 : 1;
    uint32_t imen = corr_men_index(position);
    uint32_t imat = corr_mat_index(position);
    int32_t num =
        (int32_t)context->corr_men[side][imen] * MAKHOS_CORR_HIST_MEN_W +
        (int32_t)context->corr_mat[side][imat] * MAKHOS_CORR_HIST_MAT_W;
    int32_t denom = (MAKHOS_CORR_HIST_MEN_W + MAKHOS_CORR_HIST_MAT_W) * 64;
    int32_t corr = num / denom;
    if (corr > MAKHOS_CORR_HIST_LIMIT) corr = MAKHOS_CORR_HIST_LIMIT;
    else if (corr < -MAKHOS_CORR_HIST_LIMIT) corr = -MAKHOS_CORR_HIST_LIMIT;
    int adjusted = raw + (int)corr;
    if (adjusted > 2000) adjusted = 2000;
    else if (adjusted < -2000) adjusted = -2000;
    return adjusted;
}

static inline void update_corr_hist(
    NativeSearchContext *context,
    Position position,
    int depth,
    int diff
) {
    if (native_count_bits(occupied(position)) < 7) return;
    int side = position.turn == RED ? 0 : 1;
    int w = depth + 1;
    if (w > 16) w = 16;
    int32_t scaled = (int32_t)diff * 64;
    if (scaled > 16384) scaled = 16384;
    else if (scaled < -16384) scaled = -16384;
    uint32_t imen = corr_men_index(position);
    uint32_t imat = corr_mat_index(position);
    int32_t old_men = context->corr_men[side][imen];
    int32_t new_men = (old_men * (256 - w) + scaled * w) / 256;
    if (new_men > 16384) new_men = 16384;
    else if (new_men < -16384) new_men = -16384;
    context->corr_men[side][imen] = (int16_t)new_men;
    int32_t old_mat = context->corr_mat[side][imat];
    int32_t new_mat = (old_mat * (256 - w) + scaled * w) / 256;
    if (new_mat > 16384) new_mat = 16384;
    else if (new_mat < -16384) new_mat = -16384;
    context->corr_mat[side][imat] = (int16_t)new_mat;
}
#endif

static int native_search_evaluate(
    NativeSearchContext *context,
    Position position,
    uint8_t perspective,
    int ply
) {
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    int raw = native_nnue_evaluate(context, position, perspective, ply);
#if MAKHOS_CORR_HIST
    return apply_corr_hist(context, position, perspective, raw);
#else
    return raw;
#endif
#else
    (void)context;
    (void)ply;
    return native_evaluate(position, perspective);
#endif
}

#if MAKHOS_SPEEDPACK_V3B
static inline int native_search_evaluate_ptr(
    NativeSearchContext *context,
    const Position *position,
    uint8_t perspective,
    int ply
) {
    return native_search_evaluate(context, *position, perspective, ply);
}

static inline int native_search_evaluate_leaf_ptr(
    NativeSearchContext *context,
    const Position *position,
    uint8_t perspective,
    int ply
) {
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    int raw = native_nnue_evaluate_leaf_ptr(context, position, perspective, ply);
#if MAKHOS_CORR_HIST
    return apply_corr_hist(context, *position, perspective, raw);
#else
    return raw;
#endif
#else
    (void)context;
    (void)ply;
    return native_evaluate(*position, perspective);
#endif
}
#endif

static bool native_search_prepare_child(
    NativeSearchContext *context,
    Position child,
    int child_ply
) {
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    return native_nnue_prepare_child(context, child, child_ply);
#else
    (void)context;
    (void)child;
    (void)child_ply;
    return true;
#endif
}

static bool native_search_refresh_root(
    NativeSearchContext *context,
    Position root
) {
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    return native_nnue_refresh_root(context, root);
#else
    (void)context;
    (void)root;
    return true;
#endif
}

static int move_order_weight(
    NativeSearchContext *context,
    Position position,
    const Move *move,
    const Move *tt_move,
    int ply
) {
    if (tt_move != NULL && same_move(move, tt_move)) return 10000000;
    if (move->capture_count > 0) {
        int king_captures = 0;
        for (uint8_t index = 0; index < move->capture_count; ++index) {
            if ((position.kings & bit_at(move->captured[index])) != 0) {
                ++king_captures;
            }
        }
        return 1000000 + move->capture_count * 10000 + king_captures * 100;
    }
    if (move->promotes) return 500000;
    if (ply < MAKHOS_SEARCH_MAX_PLY) {
        for (uint8_t index = 0; index < context->killer_count[ply]; ++index) {
#if MAKHOS_COMPACT_KILLERS
            if (same_packed_killer(move, &context->killers[ply][index])) {
#else
            if (same_move(move, &context->killers[ply][index])) {
#endif
                return index == 0 ? 100000 : 50000;
            }
        }
    }
    int32_t score = context->history[position.turn][move->path[0]][move->path[move->path_len - 1]];
#if MAKHOS_CONT_HIST
    if (ply > 0 && ply < MAKHOS_SEARCH_MAX_PLY) {
        uint8_t pto = context->prev_move_to[ply];
        if (pto < 32U) {
            int side = position.turn == RED ? 0 : 1;
            int is_king = (position.kings & bit_at(move->path[0])) != 0 ? 1 : 0;
            score += (int32_t)context->cont_hist[side][pto][is_king][move->path[move->path_len - 1]];
        }
    }
#endif
    return score;
}

static void order_search_moves(
    NativeSearchContext *context,
    Position position,
    Move *moves,
    uint32_t move_count,
    const Move *tt_move,
    int ply
) {
    SEARCH_TELEMETRY_INC(context, ordering_calls);
    SEARCH_TELEMETRY_ADD(context, moves_ordered, move_count);
#if MAKHOS_PRECOMPUTED_ORDERING
    for (uint32_t index = 0; index < move_count; ++index) {
        context->order_scores[index] = move_order_weight(
            context, position, &moves[index], tt_move, ply
        );
    }
    for (uint32_t index = 1; index < move_count; ++index) {
        Move candidate = moves[index];
        int32_t candidate_weight = context->order_scores[index];
        uint32_t cursor = index;
        while (
            cursor > 0 &&
            context->order_scores[cursor - 1] < candidate_weight
        ) {
            moves[cursor] = moves[cursor - 1];
            context->order_scores[cursor] =
                context->order_scores[cursor - 1];
            --cursor;
        }
        moves[cursor] = candidate;
        context->order_scores[cursor] = candidate_weight;
    }
#else
    for (uint32_t index = 1; index < move_count; ++index) {
        Move candidate = moves[index];
        int candidate_weight = move_order_weight(
            context, position, &candidate, tt_move, ply
        );
        uint32_t cursor = index;
        while (cursor > 0) {
            int previous_weight = move_order_weight(
                context, position, &moves[cursor - 1], tt_move, ply
            );
            if (previous_weight >= candidate_weight) break;
            moves[cursor] = moves[cursor - 1];
            --cursor;
        }
        moves[cursor] = candidate;
    }
#endif
}

static void record_search_cutoff(
    NativeSearchContext *context,
    Position position,
    const Move *move,
    int depth,
    int ply
) {
    if (move->capture_count > 0 || ply >= MAKHOS_SEARCH_MAX_PLY) return;
    if (
        context->killer_count[ply] == 0 ||
#if MAKHOS_COMPACT_KILLERS
        !same_packed_killer(move, &context->killers[ply][0])
#else
        !same_move(move, &context->killers[ply][0])
#endif
    ) {
        if (context->killer_count[ply] > 0) {
            context->killers[ply][1] = context->killers[ply][0];
        }
#if MAKHOS_COMPACT_KILLERS
        pack_move(&context->killers[ply][0], move);
#else
        context->killers[ply][0] = *move;
#endif
        if (context->killer_count[ply] < 2) ++context->killer_count[ply];
    }
    int32_t *history = &context->history[
        position.turn
    ][move->path[0]][move->path[move->path_len - 1]];
#if MAKHOS_HISTORY_GRAVITY
    int bonus = depth * depth * HISTORY_BONUS_SCALE;
    if (bonus > MAKHOS_HISTORY_GRAVITY_MAX) {
        bonus = MAKHOS_HISTORY_GRAVITY_MAX;
    }
    *history += bonus - (*history * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
#if MAKHOS_CONT_HIST
    if (ply > 0 && ply < MAKHOS_SEARCH_MAX_PLY) {
        uint8_t pto = context->prev_move_to[ply];
        if (pto < 32U) {
            int side = position.turn == RED ? 0 : 1;
            int is_king = (position.kings & bit_at(move->path[0])) != 0 ? 1 : 0;
            int16_t *ch = &context->cont_hist[side][pto][is_king][move->path[move->path_len - 1]];
            int32_t chv = (int32_t)*ch;
            chv += bonus - (chv * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
            if (chv > MAKHOS_HISTORY_GRAVITY_MAX) chv = MAKHOS_HISTORY_GRAVITY_MAX;
            else if (chv < -MAKHOS_HISTORY_GRAVITY_MAX) chv = -MAKHOS_HISTORY_GRAVITY_MAX;
            *ch = (int16_t)chv;
        }
    }
#endif
#else
    int bonus = depth * depth;
    *history = *history > 1000000 - bonus ? 1000000 : *history + bonus;
#endif
}

#if MAKHOS_HISTORY_MALUS
/*
 * After a quiet cutoff, lower the history of the quiet moves searched before
 * it by the same bounded gravity step, so history tracks how often a move
 * cuts off when tried rather than how often it ever did.
 */
static void apply_history_malus(
    NativeSearchContext *context,
    Position position,
    const Move *moves,
    uint32_t tried,
    int depth
#if MAKHOS_CONT_HIST
    ,
    int ply
#endif
) {
    int bonus = depth * depth * HISTORY_BONUS_SCALE;
    if (bonus > MAKHOS_HISTORY_GRAVITY_MAX) {
        bonus = MAKHOS_HISTORY_GRAVITY_MAX;
    }
#if MAKHOS_CONT_HIST
    uint8_t pto = (ply > 0 && ply < MAKHOS_SEARCH_MAX_PLY) ? context->prev_move_to[ply] : 32U;
    int side = position.turn == RED ? 0 : 1;
#endif
    for (uint32_t index = 0; index < tried; ++index) {
        const Move *move = &moves[index];
        if (move->capture_count > 0 || move->promotes) continue;
        int32_t *history = &context->history[
            position.turn
        ][move->path[0]][move->path[move->path_len - 1]];
        *history += -bonus - (*history * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
#if MAKHOS_CONT_HIST
        if (pto < 32U) {
            int is_king = (position.kings & bit_at(move->path[0])) != 0 ? 1 : 0;
            int16_t *ch = &context->cont_hist[side][pto][is_king][move->path[move->path_len - 1]];
            int32_t chv = (int32_t)*ch;
            chv += -bonus - (chv * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
            if (chv > MAKHOS_HISTORY_GRAVITY_MAX) chv = MAKHOS_HISTORY_GRAVITY_MAX;
            else if (chv < -MAKHOS_HISTORY_GRAVITY_MAX) chv = -MAKHOS_HISTORY_GRAVITY_MAX;
            *ch = (int16_t)chv;
        }
#endif
    }
}
#endif

#if MAKHOS_SPEEDPACK_V3B
static inline uint64_t v3b_pack_order_key(int32_t weight, uint32_t orig_idx) {
    /* Catch #3a: bias weight into unsigned range before left shift (zero UB). */
    return (((uint64_t)(uint32_t)(weight + 0x40000000)) << 12) |
           (uint64_t)(4095U - orig_idx);
}

static inline uint32_t v3b_unpack_order_idx(uint64_t key) {
    return 4095U - (uint32_t)(key & UINT64_C(4095));
}

static inline int32_t move_order_weight_no_tt_ptr(
    const NativeSearchContext *context,
    const Position *position,
    const Move *move,
    int ply
) {
    if (move->capture_count > 0) {
        int king_captures = 0;
        for (uint8_t index = 0; index < move->capture_count; ++index) {
            if ((position->kings & bit_at(move->captured[index])) != 0U) {
                ++king_captures;
            }
        }
        return 1000000 + move->capture_count * 10000 + king_captures * 100;
    }
    if (move->promotes) return 500000;
    if (ply < MAKHOS_SEARCH_MAX_PLY) {
        for (uint8_t index = 0; index < context->killer_count[ply]; ++index) {
#if MAKHOS_COMPACT_KILLERS
            if (same_packed_killer(move, &context->killers[ply][index])) {
#else
            if (same_move(move, &context->killers[ply][index])) {
#endif
                return index == 0 ? 100000 : 50000;
            }
        }
    }
    int32_t score = context->history[position->turn][move->path[0]][move->path[move->path_len - 1]];
#if MAKHOS_CONT_HIST
    if (ply > 0 && ply < MAKHOS_SEARCH_MAX_PLY) {
        uint8_t pto = context->prev_move_to[ply];
        if (pto < 32U) {
            int side = position->turn == RED ? 0 : 1;
            int is_king = (position->kings & bit_at(move->path[0])) != 0U ? 1 : 0;
            score += (int32_t)context->cont_hist[side][pto][is_king][move->path[move->path_len - 1]];
        }
    }
#endif
    return score;
}

static inline uint64_t *v3b_order_keys_buf(
    NativeSearchContext *context,
    uint32_t move_count,
    uint64_t local_keys[64]
) {
    if (MAKHOS_LIKELY(move_count <= 64U)) return local_keys;
    if (context->order_keys_overflow == NULL) {
        context->order_keys_overflow = malloc(MAX_MOVES * sizeof(uint64_t));
        if (context->order_keys_overflow == NULL) {
            context->allocation_failed = true;
            context->stopped = true;
            return NULL;
        }
    }
    return context->order_keys_overflow;
}

static inline uint32_t v3b_pick_best_move_idx(
    uint64_t *keys,
    uint32_t index,
    uint32_t move_count
) {
    uint32_t best = index;
    uint64_t best_key = keys[index];
    for (uint32_t j = index + 1U; j < move_count; ++j) {
        uint64_t k = keys[j];
        if (k > best_key) {
            best_key = k;
            best = j;
        }
    }
    if (best != index) {
        keys[best] = keys[index];
        keys[index] = best_key;
    }
    return v3b_unpack_order_idx(best_key);
}

static inline void record_search_cutoff_ptr(
    NativeSearchContext *context,
    const Position *position,
    const Move *move,
    int depth,
    int ply
) {
    if (move->capture_count > 0 || ply >= MAKHOS_SEARCH_MAX_PLY) return;
    if (
        context->killer_count[ply] == 0 ||
#if MAKHOS_COMPACT_KILLERS
        !same_packed_killer(move, &context->killers[ply][0])
#else
        !same_move(move, &context->killers[ply][0])
#endif
    ) {
        if (context->killer_count[ply] > 0) {
            context->killers[ply][1] = context->killers[ply][0];
        }
#if MAKHOS_COMPACT_KILLERS
        pack_move(&context->killers[ply][0], move);
#else
        context->killers[ply][0] = *move;
#endif
        if (context->killer_count[ply] < 2) ++context->killer_count[ply];
    }
    int32_t *history = &context->history[
        position->turn
    ][move->path[0]][move->path[move->path_len - 1]];
#if MAKHOS_HISTORY_GRAVITY
    int bonus = depth * depth * HISTORY_BONUS_SCALE;
    if (bonus > MAKHOS_HISTORY_GRAVITY_MAX) {
        bonus = MAKHOS_HISTORY_GRAVITY_MAX;
    }
    *history += bonus - (*history * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
#if MAKHOS_CONT_HIST
    if (ply > 0 && ply < MAKHOS_SEARCH_MAX_PLY) {
        uint8_t pto = context->prev_move_to[ply];
        if (pto < 32U) {
            int side = position->turn == RED ? 0 : 1;
            int is_king = (position->kings & bit_at(move->path[0])) != 0U ? 1 : 0;
            int16_t *ch = &context->cont_hist[side][pto][is_king][move->path[move->path_len - 1]];
            int32_t chv = (int32_t)*ch;
            chv += bonus - (chv * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
            if (chv > MAKHOS_HISTORY_GRAVITY_MAX) chv = MAKHOS_HISTORY_GRAVITY_MAX;
            else if (chv < -MAKHOS_HISTORY_GRAVITY_MAX) chv = -MAKHOS_HISTORY_GRAVITY_MAX;
            *ch = (int16_t)chv;
        }
    }
#endif
#else
    int bonus = depth * depth;
    *history = *history > 1000000 - bonus ? 1000000 : *history + bonus;
#endif
}

#if MAKHOS_HISTORY_MALUS
static inline void apply_history_malus_keys_ptr(
    NativeSearchContext *context,
    const Position *position,
    const Move *moves,
    const uint64_t *keys,
    uint32_t tried,
    int depth
#if MAKHOS_CONT_HIST
    ,
    int ply
#endif
) {
    int bonus = depth * depth * HISTORY_BONUS_SCALE;
    if (bonus > MAKHOS_HISTORY_GRAVITY_MAX) {
        bonus = MAKHOS_HISTORY_GRAVITY_MAX;
    }
#if MAKHOS_CONT_HIST
    uint8_t pto = (ply > 0 && ply < MAKHOS_SEARCH_MAX_PLY) ? context->prev_move_to[ply] : 32U;
    int side = position->turn == RED ? 0 : 1;
#endif
    for (uint32_t index = 0U; index < tried; ++index) {
        const Move *move = &moves[v3b_unpack_order_idx(keys[index])];
        if (move->capture_count > 0 || move->promotes) continue;
        int32_t *history = &context->history[
            position->turn
        ][move->path[0]][move->path[move->path_len - 1]];
        *history += -bonus - (*history * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
#if MAKHOS_CONT_HIST
        if (pto < 32U) {
            int is_king = (position->kings & bit_at(move->path[0])) != 0U ? 1 : 0;
            int16_t *ch = &context->cont_hist[side][pto][is_king][move->path[move->path_len - 1]];
            int32_t chv = (int32_t)*ch;
            chv += -bonus - (chv * bonus) / MAKHOS_HISTORY_GRAVITY_MAX;
            if (chv > MAKHOS_HISTORY_GRAVITY_MAX) chv = MAKHOS_HISTORY_GRAVITY_MAX;
            else if (chv < -MAKHOS_HISTORY_GRAVITY_MAX) chv = -MAKHOS_HISTORY_GRAVITY_MAX;
            *ch = (int16_t)chv;
        }
#endif
    }
}
#endif
#endif

/* Clockless tablebase scores count plies from the root (see
 * MAKHOS_SEARCH_TB_CLOCKLESS); false whenever those tables are not attached,
 * so every other search stores scores exactly as before. */
static inline bool search_tb_ply_scores(const NativeSearchContext *context) {
#if MAKHOS_SEARCH_TB_CLOCKLESS
    return
        context->tb_probe != NULL &&
        context->tb_no_progress_plies == MAKHOS_NO_PROGRESS_OFF;
#else
    (void)context;
    return false;
#endif
}

static inline bool score_in_tb_band(int score) {
    return
        score <= MAKHOS_SEARCH_TB_BAND &&
        score >= MAKHOS_SEARCH_TB_BAND - MAKHOS_SEARCH_TB_PLY_WINDOW;
}

static int score_from_tt_band(int score, int ply, bool tb_plies) {
    if (score >= MAKHOS_SEARCH_MATE - 1000) return score - ply;
    if (score <= -MAKHOS_SEARCH_MATE + 1000) return score + ply;
    if (tb_plies) {
        if (score_in_tb_band(score)) return score - ply;
        if (score_in_tb_band(-score)) return score + ply;
    }
    return score;
}

static int score_to_tt_band(int score, int ply, bool tb_plies) {
    if (score >= MAKHOS_SEARCH_MATE - 1000) return score + ply;
    if (score <= -MAKHOS_SEARCH_MATE + 1000) return score - ply;
    if (tb_plies) {
        if (score_in_tb_band(score)) return score + ply;
        if (score_in_tb_band(-score)) return score - ply;
    }
    return score;
}

#define score_from_tt(score, ply)     score_from_tt_band((score), (ply), search_tb_ply_scores(context))
#define score_to_tt(score, ply)     score_to_tt_band((score), (ply), search_tb_ply_scores(context))

#if MAKHOS_LOCKLESS_TT && MAKHOS_TT_CLUSTER16
static int store_native_tt_entry(
    NativeSearchContext *context,
    size_t tt_base,
    uint64_t key,
    int score,
    int depth,
    uint8_t flag,
    const Move *best_move,
    int ply
#if MAKHOS_NMP_TAINT_VERIFY
    ,
    bool tainted
#endif
) {
#if MAKHOS_NMP_TAINT_VERIFY
    uint8_t cur_gen = context->generation & 31U;
#else
    uint8_t cur_gen = context->generation & 63U;
#endif
#if MAKHOS_SPEEDPACK_V3 && !MAKHOS_SEARCH_TELEMETRY
    int clamped_depth = depth < -128 ? -128 : (depth > 127 ? 127 : depth);
    int32_t out_score = score_to_tt(score, ply);
#if MAKHOS_NMP_TAINT_VERIFY
    uint8_t out_flag_gen = (uint8_t)((cur_gen << 3) | (tainted ? 4U : 0U) | (flag & 3U));
#else
    uint8_t out_flag_gen = (uint8_t)((cur_gen << 2) | (flag & 3U));
#endif
#endif
    uint16_t sig = encode_tt16_move(best_move);
    size_t replace_way = 0;
    int worst_val = 1000000;
    bool collision = false;
    for (size_t way = 0; way < 4; ++way) {
        NativeTTEntry slot;
        load_native_tt_entry(context, tt_base + way, &slot);
        uint8_t sflag = slot.flag_gen & 3U;
        if (sflag == SEARCH_TT_EMPTY) {
            replace_way = way;
            collision = false;
            break;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        uint8_t sgen = slot.flag_gen >> 3;
        bool slot_tainted = (slot.flag_gen & 4U) != 0U;
#else
        uint8_t sgen = slot.flag_gen >> 2;
#endif
        if (slot.key == key) {
#if MAKHOS_NMP_TAINT_VERIFY
            bool cure_tainted =
                context->verify_nmp_draw &&
                !tainted && slot_tainted &&
                (score < -MAKHOS_TAINT_DRAW_BAND || score > MAKHOS_TAINT_DRAW_BAND);
            if (!cure_tainted && flag != SEARCH_TT_EXACT && sgen == cur_gen && depth < (int)slot.depth - 2) {
                return 0;
            }
#else
            if (flag != SEARCH_TT_EXACT && sgen == cur_gen && depth < (int)slot.depth - 2) {
                return 0;
            }
#endif
            if (sig == 0U) sig = slot.move_sig;
#if MAKHOS_SPEEDPACK_V3 && !MAKHOS_SEARCH_TELEMETRY
            /* Skip byte-identical overwrites to avoid MESI RFO cache-line ping-pong on 12T. */
            if (
                slot.score == out_score &&
                slot.move_sig == sig &&
                slot.depth == (int8_t)clamped_depth &&
                slot.flag_gen == out_flag_gen
            ) {
                return 0;
            }
#endif
            replace_way = way;
            collision = false;
            break;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        int age = (int)((cur_gen - sgen) & 31U);
#else
        int age = (int)((cur_gen - sgen) & 63U);
#endif
        int val = (int)slot.depth - 8 * age;
        if (val < worst_val) {
            worst_val = val;
            replace_way = way;
            collision = true;
        }
    }
#if !(MAKHOS_SPEEDPACK_V3 && !MAKHOS_SEARCH_TELEMETRY)
    int clamped_depth = depth < -128 ? -128 : (depth > 127 ? 127 : depth);
#endif
    NativeTTEntry out;
    out.key = key;
#if MAKHOS_SPEEDPACK_V3 && !MAKHOS_SEARCH_TELEMETRY
    out.score = out_score;
    out.move_sig = sig;
    out.depth = (int8_t)clamped_depth;
    out.flag_gen = out_flag_gen;
#else
    out.score = score_to_tt(score, ply);
    out.move_sig = sig;
    out.depth = (int8_t)clamped_depth;
#if MAKHOS_NMP_TAINT_VERIFY
    out.flag_gen = (uint8_t)((cur_gen << 3) | (tainted ? 4U : 0U) | (flag & 3U));
#else
    out.flag_gen = (uint8_t)((cur_gen << 2) | (flag & 3U));
#endif
#endif
    publish_native_tt_entry(context, tt_base + replace_way, &out);
    return collision ? 2 : 1;
}
#elif MAKHOS_LOCKLESS_TT
/* Same replacement rule as the private TT, applied to a fresh snapshot, so one
 * thread replays the private-TT search node for node. */
static int store_native_tt_entry(
    NativeSearchContext *context,
    size_t index,
    uint64_t key,
    int score,
    int depth,
    uint8_t flag,
    const Move *best_move,
    int ply
) {
    NativeTTEntry entry;
    load_native_tt_entry(context, index, &entry);
    bool replace =
        entry.key != key ||
#if !MAKHOS_TT_KEEP_DEEP_STALE_SAME_KEY
        entry.generation != context->generation ||
#endif
        depth >= entry.depth;
    if (!replace) return 0;
    bool collision = entry.flag != SEARCH_TT_EMPTY && entry.key != key;
    entry.key = key;
    entry.score = score_to_tt(score, ply);
    entry.depth = (int16_t)depth;
    entry.flag = flag;
    entry.generation = context->generation;
    compact_tt_move(&entry.best_move, best_move);
    publish_native_tt_entry(context, index, &entry);
    return collision ? 2 : 1;
}
#elif MAKHOS_SHARED_TT
static int store_native_tt_entry(
    NativeSearchContext *context,
    size_t index,
    uint64_t key,
    int score,
    int depth,
    uint8_t flag,
    const Move *best_move,
    int ply
) {
    lock_native_tt(context, index);
    NativeTTEntry *entry = &context->tt[index];
    bool replace =
        entry->key != key ||
        depth >= entry->depth;
    if (!replace) {
        unlock_native_tt(context, index);
        return 0;
    }
    bool collision = entry->flag != SEARCH_TT_EMPTY && entry->key != key;
    entry->key = key;
    entry->score = score_to_tt(score, ply);
    entry->depth = (int16_t)depth;
    entry->flag = flag;
    entry->generation = context->generation;
#if MAKHOS_COMPACT_TT
    compact_tt_move(&entry->best_move, best_move);
#else
    entry->best_move = *best_move;
#endif
    unlock_native_tt(context, index);
    return collision ? 2 : 1;
}
#endif

static int native_quiescence(
    NativeSearchContext *context,
    Position position,
    int alpha,
    int beta,
    int ply
);
#if MAKHOS_SPEEDPACK_V3B
static int native_quiescence_ptr(
    NativeSearchContext *context,
    const Position *position,
    int alpha,
    int beta,
    int ply
);
#endif

#if MAKHOS_SEARCH_TB_DRAW
/*
 * An exact history-free tablebase DRAW stays a draw under threefold
 * repetition, which can only add draws.  WIN and LOSS are only bounds once
 * repetition applies, so they keep the ordinary search.  The root is never
 * probed because it must still return a move.
 */
#if MAKHOS_SPEEDPACK_V3B
static MAKHOS_NOINLINE bool search_tablebase_draw_slow(
    NativeSearchContext *context,
    const Position *position,
    int ply,
    int *score
) {
    *score = 0;
    const bool clock_off = search_clock_off(context);
    MakhosEndgamePosition query = {
        position->red,
        position->black,
        position->kings,
        position->turn,
        clock_off ? 0U : position->reversible_plies
    };
    MakhosTBProbe probe = {sizeof(probe), MAKHOS_ENDGAME_API_V1, 0, 0, 0, 0};
    ++context->tb_probes;
    int32_t status = context->tb_probe(context->tb_set, &query, &probe);
    if (status == MK_EG_MISS) return false;
    if (status != MK_EG_OK) {
        ++context->tb_errors;
        return false;
    }
    if (probe.outcome != 0) {
#if MAKHOS_SEARCH_TB_WDL
        if (!clock_off && position->reversible_plies != 0) return false;
#if MAKHOS_SEARCH_TB_CLOCKLESS
        if (context->tb_no_progress_plies == MAKHOS_NO_PROGRESS_OFF) {
            if (probe.distance < 0 || probe.distance > 1000) {
                ++context->tb_errors;
                return false;
            }
            ++context->tb_decisive_cutoffs;
            *score = probe.outcome * (
                MAKHOS_SEARCH_TB_BAND - ply - (int)probe.distance
            );
            return true;
        }
#endif
        ++context->tb_decisive_cutoffs;
        *score = probe.outcome * (
            MAKHOS_SEARCH_TB_BAND - 100 * (int)probe.material_count - ply
        );
        return true;
#else
        return false;
#endif
    }
    ++context->tb_draw_cutoffs;
    return true;
}

static inline bool search_tablebase_draw_fast(
    NativeSearchContext *context,
    const Position *position,
    int ply,
    int *score
) {
    if (MAKHOS_LIKELY(
        context->tb_probe == NULL ||
        ply == 0 ||
        (uint32_t)native_count_bits(position->red | position->black) > context->tb_max_pieces ||
        (!search_clock_off(context) && context->no_progress_plies != context->tb_no_progress_plies)
    )) {
        return false;
    }
    return search_tablebase_draw_slow(context, position, ply, score);
}
#endif

static bool search_tablebase_draw(
    NativeSearchContext *context,
    Position position,
    int ply,
    int *score
) {
    *score = 0;
    /* Clock off: the tables are read as if the clock were 0 whatever the line
     * clock is, and a WIN/LOSS is exact at every line clock. */
    const bool clock_off = search_clock_off(context);
    if (
        context->tb_probe == NULL ||
        ply == 0 ||
        (!clock_off && context->no_progress_plies != context->tb_no_progress_plies) ||
        (uint32_t)native_count_bits(occupied(position)) > context->tb_max_pieces
    ) {
        return false;
    }
    MakhosEndgamePosition query = {
        position.red,
        position.black,
        position.kings,
        position.turn,
        clock_off ? 0U : position.reversible_plies
    };
    MakhosTBProbe probe = {sizeof(probe), MAKHOS_ENDGAME_API_V1, 0, 0, 0, 0};
    ++context->tb_probes;
    int32_t status = context->tb_probe(context->tb_set, &query, &probe);
    if (status == MK_EG_MISS) return false;
    if (status != MK_EG_OK) {
        ++context->tb_errors;
        return false;
    }
    if (probe.outcome != 0) {
#if MAKHOS_SEARCH_TB_WDL
        if (!clock_off && position.reversible_plies != 0) return false;
#if MAKHOS_SEARCH_TB_CLOCKLESS
        if (context->tb_no_progress_plies == MAKHOS_NO_PROGRESS_OFF) {
            if (probe.distance < 0 || probe.distance > 1000) {
                ++context->tb_errors;
                return false;
            }
            ++context->tb_decisive_cutoffs;
            *score = probe.outcome * (
                MAKHOS_SEARCH_TB_BAND - ply - (int)probe.distance
            );
            return true;
        }
#endif
        ++context->tb_decisive_cutoffs;
        *score = probe.outcome * (
            MAKHOS_SEARCH_TB_BAND - 100 * (int)probe.material_count - ply
        );
        return true;
#else
        return false;
#endif
    }
    ++context->tb_draw_cutoffs;
    return true;
}
#endif

#if MAKHOS_REVERSE_FUTILITY || MAKHOS_RFP_CENSUS
enum {
    RFP_ELIGIBLE = 0,
    RFP_REJECT_MATE_WINDOW = 1,
    RFP_REJECT_CAPTURE = 2,
    RFP_REJECT_PIECES = 3,
    RFP_REJECT_REPETITION = 4,
    RFP_REJECT_NO_PROGRESS = 5,
    RFP_REJECT_THREAT_CAPTURE = 6,
    RFP_REJECT_THREAT_PROMOTION = 7
};

/* A man of the side not to move that could promote with a quiet step. */
static bool opponent_can_promote_quietly(Position position) {
    uint8_t opponent = other(position.turn);
    uint32_t men = pieces_for(position, opponent) & ~position.kings;
    uint32_t occupancy = occupied(position);
    int from_row = opponent == RED ? 6 : 1;
    int to_row = opponent == RED ? 7 : 0;
    while (men != 0) {
        int square = pop_lsb(&men);
        int row;
        int col;
        index_to_coord(square, &row, &col);
        if (row != from_row) continue;
        for (int dc = -1; dc <= 1; dc += 2) {
            int landing = coord_to_index(to_row, col + dc);
            if (landing >= 0 && (occupancy & bit_at(landing)) == 0) {
                return true;
            }
        }
    }
    return false;
}

/*
 * Guards for a shallow null-window node whose static evaluation may stand in
 * for its search: no mate-range bound, a quiet position for both sides with
 * no promotion threat, a middlegame piece count, no earlier occurrence of the
 * position, and a no-progress clock well short of the draw limit.
 */
static int reverse_futility_guard(
    const NativeSearchContext *context,
    Position position,
    const MoveList *moves,
    int beta,
    int repetition_count
) {
    if (
        beta <= -MAKHOS_SEARCH_MATE + MAKHOS_SEARCH_MAX_PLY ||
        beta >= MAKHOS_SEARCH_MATE - MAKHOS_SEARCH_MAX_PLY
    ) {
        return RFP_REJECT_MATE_WINDOW;
    }
    if (moves->moves[0].capture_count != 0) return RFP_REJECT_CAPTURE;
    if (native_count_bits(occupied(position)) < MAKHOS_RFP_MIN_PIECES) {
        return RFP_REJECT_PIECES;
    }
    if (repetition_count > 1) return RFP_REJECT_REPETITION;
    if (
        (int)position.reversible_plies + MAKHOS_RFP_NO_PROGRESS_MARGIN >=
        (int)context->no_progress_plies
    ) {
        return RFP_REJECT_NO_PROGRESS;
    }
    Position opponent_to_move = position;
    opponent_to_move.turn = other(position.turn);
    if (native_has_capture(opponent_to_move)) return RFP_REJECT_THREAT_CAPTURE;
    if (opponent_can_promote_quietly(position)) {
        return RFP_REJECT_THREAT_PROMOTION;
    }
    return RFP_ELIGIBLE;
}
#endif

#if MAKHOS_RFP_CENSUS
/* Returns the census slot (depth) of a guarded node, or 0. */
static int record_rfp_census_node(
    NativeSearchContext *context,
    Position position,
    const MoveList *moves,
    int depth,
    int alpha,
    int beta,
    int ply,
    int repetition_count,
    int *delta
) {
    if (ply <= 0 || beta - alpha != 1 || depth > MAKHOS_RFP_CENSUS_DEPTHS) {
        return 0;
    }
    MakhosRfpCensusTelemetry *telemetry = &context->rfp_census_telemetry;
    int reason = reverse_futility_guard(
        context, position, moves, beta, repetition_count
    );
    ++telemetry->rejected[depth - 1][reason];
    if (reason != RFP_ELIGIBLE) return 0;
    *delta = native_search_evaluate(context, position, position.turn, ply) - beta;
    return depth;
}

static void record_rfp_census_outcome(
    NativeSearchContext *context,
    int slot,
    int delta,
    bool fail_high
) {
    if (slot <= 0 || context->stopped) return;
    MakhosRfpCensusTelemetry *telemetry = &context->rfp_census_telemetry;
    if (delta < 0) {
        ++telemetry->below_beta[slot - 1][fail_high ? 1 : 0];
        return;
    }
    int bin = delta / MAKHOS_RFP_CENSUS_BIN_WIDTH;
    if (bin >= MAKHOS_RFP_CENSUS_BINS) bin = MAKHOS_RFP_CENSUS_BINS - 1;
    if (fail_high) {
        ++telemetry->fail_high[slot - 1][bin];
    } else {
        ++telemetry->fail_low[slot - 1][bin];
    }
}
#endif

#if MAKHOS_SPEEDPACK_V3B && MAKHOS_EARLY_TT_CUTOFF && !MAKHOS_SEARCH_TELEMETRY && !MAKHOS_IIR_CENSUS && !MAKHOS_RFP_CENSUS && !MAKHOS_REVERSE_FUTILITY
static inline void v3b_prefetch_child_tt(
    const NativeSearchContext *context,
    const Position *child,
    int child_depth,
    uint64_t *out_key,
    size_t *out_tt_index,
    bool *out_has_key
) {
#if MAKHOS_TT_PREFETCH && !MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX
    if (child_depth > 0) {
        uint64_t k = SEARCH_KEY_FOR(search_clock_off(context), *child);
        size_t idx = native_tt_index(context, k);
        __builtin_prefetch(&context->tt[idx], 0, 3);
        *out_key = k;
        *out_tt_index = idx;
        *out_has_key = true;
        return;
    }
#else
    (void)context;
    (void)child;
    (void)child_depth;
#endif
    *out_key = 0U;
    *out_tt_index = 0U;
    *out_has_key = false;
}

static int native_negamax_ptr(
    NativeSearchContext *context,
    const Position *position,
    int depth,
    int alpha,
    int beta,
    int ply,
    bool allow_null,
#if MAKHOS_CUT_NODE_LMR
    bool cut_node,
#endif
    uint64_t pre_key,
    size_t pre_tt_index,
    bool has_pre_key
) {
    if (MAKHOS_UNLIKELY(
        ply >= MAKHOS_SEARCH_MAX_PLY - 1 ||
        search_clock_horizon_ptr(context, position)
    )) {
#if MAKHOS_NMP_TAINT_VERIFY
        context->nmp_tainted[ply] = 0;
#endif
        return native_search_evaluate_leaf_ptr(context, position, position->turn, ply);
    }
    context->repetition_dependent[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    context->nmp_tainted[ply] = 0;
#endif
    if (depth <= 0) {
        return native_quiescence_ptr(context, position, alpha, beta, ply);
    }
    uint64_t key;
    size_t tt_index;
#if MAKHOS_TT_PREFETCH && !MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX
    if (MAKHOS_LIKELY(has_pre_key)) {
        key = pre_key;
        tt_index = pre_tt_index;
    } else {
        key = SEARCH_KEY_FOR(search_clock_off(context), *position);
        tt_index = native_tt_index(context, key);
        __builtin_prefetch(&context->tt[tt_index], 0, 3);
    }
#else
    (void)pre_key;
    (void)pre_tt_index;
    (void)has_pre_key;
#if MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX
    uint64_t legacy_index_key;
    search_position_key_with_legacy_tt_index(
        search_clock_off(context), *position, &key, &legacy_index_key
    );
    tt_index = native_tt_index(context, legacy_index_key);
#else
    key = SEARCH_KEY_FOR(search_clock_off(context), *position);
    tt_index = native_tt_index(context, key);
#endif
#endif
    context->pv_length[ply] = 0;
    ++context->nodes;
    if (MAKHOS_UNLIKELY(search_time_expired(context))) return 0;
    int repetition_count = context->repetition_limit > 0
        ? search_repetition_count_ptr(
            context,
            position,
            ply
#if MAKHOS_REPETITION_CENSUS
            ,
            false
#endif
        )
        : 1;
    if (MAKHOS_UNLIKELY(
        context->repetition_limit > 0 &&
        repetition_count >= context->repetition_limit
    )) {
        context->repetition_dependent[ply] = 1;
        context->pv_length[ply] = 0;
        return 0;
    }
    if (MAKHOS_UNLIKELY(search_rules_draw_ptr(context, position))) {
        context->pv_length[ply] = 0;
        return 0;
    }
#if MAKHOS_SEARCH_TB_DRAW
    {
        int tb_score;
        if (MAKHOS_UNLIKELY(search_tablebase_draw_fast(context, position, ply, &tb_score))) {
            context->pv_length[ply] = 0;
            return tb_score;
        }
    }
#endif

#if MAKHOS_TT_CLUSTER16
    NativeTTEntry entry_snapshot;
    bool tt_found = false;
    uint16_t tt_move_sig = 0U;
    for (size_t way = 0; way < 4; ++way) {
        NativeTTEntry slot;
        load_native_tt_entry(context, tt_index + way, &slot);
        if ((slot.flag_gen & 3U) != SEARCH_TT_EMPTY && slot.key == key) {
            entry_snapshot = slot;
            tt_found = true;
            break;
        }
    }
#if MAKHOS_SINGULAR
    int singular_tt_score = 0;
    int singular_tt_depth = -1;
    uint8_t singular_tt_flag = SEARCH_TT_EMPTY;
#endif
    if (tt_found) {
        uint8_t entry_flag = entry_snapshot.flag_gen & 3U;
#if MAKHOS_NMP_TAINT_VERIFY
        bool entry_tainted = (entry_snapshot.flag_gen & 4U) != 0U;
#endif
        int entry_depth = (int)entry_snapshot.depth;
#if MAKHOS_SINGULAR
        singular_tt_score = score_from_tt(entry_snapshot.score, ply);
        singular_tt_depth = entry_depth;
        singular_tt_flag = entry_flag;
#endif
        tt_move_sig = entry_snapshot.move_sig;
        if (
            entry_depth >= depth &&
            repetition_count <= 1 &&
            position->reversible_plies + depth < context->no_progress_plies
        ) {
            int tt_score = score_from_tt(entry_snapshot.score, ply);
            bool tt_cutoff =
                entry_flag == SEARCH_TT_EXACT ||
                (entry_flag == SEARCH_TT_LOWER && tt_score >= beta) ||
                (entry_flag == SEARCH_TT_UPPER && tt_score <= alpha);
#if MAKHOS_NMP_TAINT_VERIFY
            bool draw_tainted = entry_tainted &&
                tt_score >= -MAKHOS_TAINT_DRAW_BAND &&
                tt_score <= MAKHOS_TAINT_DRAW_BAND;
            if (tt_cutoff && draw_tainted && context->verify_nmp_draw) {
                tt_cutoff = false;
            }
#endif
            if (tt_cutoff) {
                if (MAKHOS_UNLIKELY(
                    !fast_has_quiet_move_bitboard_ptr(position) &&
                    !fast_has_capture_bitboard_ptr(position)
                )) {
                    context->pv_length[ply] = 0;
                    return -MAKHOS_SEARCH_MATE + ply;
                }
#if MAKHOS_NMP_TAINT_VERIFY
                context->nmp_tainted[ply] = draw_tainted ? 1 : 0;
#endif
                context->pv_length[ply] = 0;
                return tt_score;
            }
        }
    }
#else
#if MAKHOS_SHARED_TT
    NativeTTEntry entry_snapshot;
    load_native_tt_entry(context, tt_index, &entry_snapshot);
    NativeTTEntry *entry = &entry_snapshot;
#else
    NativeTTEntry *entry = &context->tt[tt_index];
#endif
    Move *tt_move = NULL;
#if MAKHOS_COMPACT_TT
    Move tt_move_storage;
    NativeCompactMove tt_compact_snapshot;
#if !MAKHOS_STABLE_TT_MOVE
    bool has_tt_compact_snapshot = false;
#endif
#endif
#if MAKHOS_SINGULAR
    int singular_tt_score = 0;
    int singular_tt_depth = -1;
    uint8_t singular_tt_flag = SEARCH_TT_EMPTY;
#endif
    if (entry->key == key && entry->flag != SEARCH_TT_EMPTY) {
#if MAKHOS_SINGULAR
        singular_tt_score = score_from_tt(entry->score, ply);
        singular_tt_depth = entry->depth;
        singular_tt_flag = entry->flag;
#endif
#if MAKHOS_COMPACT_TT
        tt_compact_snapshot = entry->best_move;
#if !MAKHOS_STABLE_TT_MOVE
        has_tt_compact_snapshot = true;
#endif
        expand_compact_tt_move(&tt_move_storage, &tt_compact_snapshot);
        tt_move = &tt_move_storage;
#else
        tt_move = &entry->best_move;
#endif
        if (tt_move != NULL) {
            store_native_pv_move(&context->pv[ply][0], tt_move);
            context->pv_length[ply] = 1;
        }
        if (
            entry->depth >= depth &&
            repetition_count <= 1 &&
            position->reversible_plies + depth < context->no_progress_plies
        ) {
            int tt_score = score_from_tt(entry->score, ply);
            bool tt_cutoff =
                entry->flag == SEARCH_TT_EXACT ||
                (entry->flag == SEARCH_TT_LOWER && tt_score >= beta) ||
                (entry->flag == SEARCH_TT_UPPER && tt_score <= alpha);
            if (tt_cutoff) {
                if (MAKHOS_UNLIKELY(
                    !fast_has_quiet_move_bitboard_ptr(position) &&
                    !fast_has_capture_bitboard_ptr(position)
                )) {
                    context->pv_length[ply] = 0;
                    return -MAKHOS_SEARCH_MATE + ply;
                }
                return tt_score;
            }
        }
    }
#endif

    /* T1.6: Defer full move generation until AFTER Null Move Pruning! */
    const bool has_cap = fast_has_capture_bitboard_ptr(position);
    if (MAKHOS_UNLIKELY(!has_cap && !fast_has_quiet_move_bitboard_ptr(position))) {
        context->pv_length[ply] = 0;
        return -MAKHOS_SEARCH_MATE + ply;
    }

#if MAKHOS_CORR_HIST
    bool has_static_eval = false;
    int static_eval = 0;
#if MAKHOS_CORR_HIST_RAW
    int raw_eval = 0;
#endif
    bool can_eval_quiet =
        !has_cap &&
        native_count_bits(position->red | position->black) > 6 &&
        repetition_count <= 1;
    if (can_eval_quiet && beta - alpha > 1 && depth >= 2) {
#if MAKHOS_CORR_HIST_RAW && MAKHOS_NNUE_SEARCH_CANDIDATE
        raw_eval = native_nnue_evaluate(context, *position, position->turn, ply);
        static_eval = apply_corr_hist(context, *position, position->turn, raw_eval);
#else
        static_eval = native_search_evaluate_ptr(context, position, position->turn, ply);
#endif
        has_static_eval = true;
    }
#endif
    if (
        MAKHOS_NULL_MOVE && allow_null && depth >= 3 && ply > 0 &&
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
        (ply >= context->nmp_min_ply || position->turn != context->nmp_side) &&
#endif
#if MAKHOS_NMP_TAINT_VERIFY
        (ply >= context->verify_nmp_min_ply || position->turn != context->verify_nmp_side) &&
        !(context->verify_nmp_draw && beta >= -MAKHOS_TAINT_DRAW_BAND && beta <= MAKHOS_TAINT_DRAW_BAND) &&
#endif
        !has_cap &&
        native_count_bits(position->red | position->black) > 6 &&
        repetition_count <= 1
#if MAKHOS_NULL_EVAL_GUARD
        && beta - alpha == 1 &&
        beta > -MAKHOS_SEARCH_MATE + 1000 &&
        beta < MAKHOS_SEARCH_MATE - 1000 &&
#if MAKHOS_CORR_HIST
#if MAKHOS_CORR_HIST_RAW && MAKHOS_NNUE_SEARCH_CANDIDATE
        ((raw_eval = native_nnue_evaluate(context, *position, position->turn, ply)),
         (static_eval = apply_corr_hist(context, *position, position->turn, raw_eval)),
         (has_static_eval = true),
         static_eval >= beta)
#else
        ((static_eval = native_search_evaluate_ptr(context, position, position->turn, ply)),
         (has_static_eval = true),
         static_eval >= beta)
#endif
#else
        /* Catch #6a: NMP static eval MUST materialize accumulator, NEVER leaf eval! */
        native_search_evaluate_ptr(context, position, position->turn, ply) >= beta
#endif
#endif
    ) {
#if MAKHOS_ADAPTIVE_NMP
        int reduction = 2 + (depth >= 6 ? 1 : 0) + (depth >= 12 ? 1 : 0) + (depth >= 18 ? 1 : 0);
        if (reduction > depth - 2) reduction = depth - 2;
#else
        int reduction = depth >= NULL_DEEP_DEPTH ? NULL_DEEP_REDUCTION : 2;
#endif
        Position null_position = *position;
        null_position.turn = other(position->turn);
        ++null_position.reversible_plies;
        int null_depth = depth - 1 - reduction;
        uint64_t null_key;
        size_t null_tt_index;
        bool null_has_key;
        v3b_prefetch_child_tt(
            context, &null_position, null_depth, &null_key, &null_tt_index, &null_has_key
        );
        context->line[ply + 1] = null_position;
#if MAKHOS_CONT_HIST
        context->prev_move_to[ply + 1] = 32U;
#endif
        if (!native_search_prepare_child(context, null_position, ply + 1)) {
            return 0;
        }
        int null_score = -native_negamax_ptr(
            context,
            &null_position,
            null_depth,
            -beta,
            -beta + 1,
            ply + 1,
            false,
#if MAKHOS_CUT_NODE_LMR
            !cut_node,
#endif
            null_key,
            null_tt_index,
            null_has_key
        );
        if (context->repetition_dependent[ply + 1]) {
            context->repetition_dependent[ply] = 1;
        }
        if (context->stopped) {
            return 0;
        }
#if MAKHOS_NULL_VERIFY
        if (null_score >= beta && depth >= MAKHOS_NULL_VERIFY_MIN_DEPTH) {
            uint8_t dependent = context->repetition_dependent[ply];
            int vdepth = depth - 1 - reduction;
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
            int saved_min_ply = context->nmp_min_ply;
            uint8_t saved_side = context->nmp_side;
            bool set_lockout = (depth >= MAKHOS_NMP_MIN_PLY_DEPTH && ply <= 12 && saved_min_ply == 0);
            if (set_lockout) {
                context->nmp_min_ply = ply + 8;
                context->nmp_side = position->turn;
            }
#endif
            int verified = native_negamax_ptr(
                context,
                position,
                vdepth,
                beta - 1,
                beta,
                ply,
                false,
#if MAKHOS_CUT_NODE_LMR
                cut_node,
#endif
                key,
                tt_index,
                true
            );
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
            if (set_lockout) {
                context->nmp_min_ply = saved_min_ply;
                context->nmp_side = saved_side;
            }
#endif
            context->repetition_dependent[ply] |= dependent;
            if (context->stopped) {
                return 0;
            }
            if (verified < beta) null_score = verified;
        }
#endif
        if (null_score >= beta) {
#if MAKHOS_NMP_TAINT_VERIFY
            if (beta >= -MAKHOS_TAINT_DRAW_BAND && beta <= MAKHOS_TAINT_DRAW_BAND) {
                context->nmp_tainted[ply] = 1;
            }
#endif
            return beta;
        }
    }

    int original_alpha = alpha;
    int best_score = -MAKHOS_SEARCH_INFINITY;
    Move best_move;
    memset(&best_move, 0, sizeof(best_move));
    context->pv_length[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    bool best_tainted = false;
    bool any_tainted = false;
#endif
#if MAKHOS_SINGULAR
    int singular_extension = 0;
    const bool may_singular =
        ply > 0 && depth >= MAKHOS_SINGULAR_MIN_DEPTH &&
        (singular_tt_flag == SEARCH_TT_LOWER ||
         singular_tt_flag == SEARCH_TT_EXACT) &&
        singular_tt_depth >= depth - 3 && repetition_count <= 1 &&
        singular_tt_score > -MAKHOS_SEARCH_MATE + 1000 &&
        singular_tt_score < MAKHOS_SEARCH_MATE - 1000;
#endif

    Move *moves = NULL;
    uint32_t move_count = 0U;
    uint64_t local_keys[64];
    uint64_t *keys = NULL;
    uint32_t start_index = 0U;
    uint32_t sorted_upto = 0U;
    uint32_t saved_arena_top = context->move_arena_top;

#if MAKHOS_TT_CLUSTER16
    /* Staged quiet TT-move fast-path is bounded to depth <= 2 to preserve 100%
     * bit-exact search trees vs unstaged move ordering: searching the TT move
     * at depth >= 3 can update context->history[turn] inside its subtree before
     * sibling weights are evaluated here, altering sibling tie-breaking/order.
     * At depth <= 2 the child subtree searches at depth <= 1 / qsearch and
     * never mutates history before remaining siblings are scored. Lifting this
     * bound to depth >= 3 is a future non-bit-exact SPRT candidate. */
    bool staged_tt_hit = false;
    Move staged_tt_move;
    if (
        depth <= 2 &&
        !has_cap &&
#if MAKHOS_SINGULAR
        !may_singular &&
#endif
        tt_move_sig != 0U
    ) {
        staged_tt_hit = v3b_decode_quiet_tt_move(position, tt_move_sig, &staged_tt_move);
    }
    if (staged_tt_hit) {
        uint64_t child_key;
        size_t child_tt_index;
        bool child_has_key;
        v3b_prefetch_child_tt(
            context, &staged_tt_move.next, depth - 1,
            &child_key, &child_tt_index, &child_has_key
        );
        context->line[ply + 1] = staged_tt_move.next;
#if MAKHOS_CONT_HIST
        context->prev_move_to[ply + 1] = staged_tt_move.path[1];
#endif
        if (!native_search_prepare_child(context, staged_tt_move.next, ply + 1)) {
            return 0;
        }
        int score = -native_negamax_ptr(
            context,
            &staged_tt_move.next,
            depth - 1,
            -beta,
            -alpha,
            ply + 1,
            true,
#if MAKHOS_CUT_NODE_LMR
            (beta - alpha > 1) ? false : !cut_node,
#endif
            child_key,
            child_tt_index,
            child_has_key
        );
        if (context->repetition_dependent[ply + 1]) {
            context->repetition_dependent[ply] = 1;
        }
        if (context->stopped) {
            return 0;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        bool child_tainted = (context->nmp_tainted[ply + 1] != 0);
        if (child_tainted) any_tainted = true;
#endif
        if (score > best_score) {
            best_score = score;
            best_move = staged_tt_move;
#if MAKHOS_NMP_TAINT_VERIFY
            best_tainted = child_tainted;
#endif
            store_native_pv_move(&context->pv[ply][0], &staged_tt_move);
            uint8_t child_length = context->pv_length[ply + 1];
            if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
            }
            if (child_length > 0) {
                memcpy(
                    &context->pv[ply][1],
                    &context->pv[ply + 1][0],
                    (size_t)child_length * sizeof(NativePVMove)
                );
            }
            context->pv_length[ply] = (uint8_t)(child_length + 1);
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            record_search_cutoff_ptr(context, position, &staged_tt_move, depth, ply);
            goto v3b_store_tt;
        }
        /* Staged quiet TT move did not cut off: generate remaining quiet moves
         * with staged_tt_move placed at moves[0] so malus covers index 0. */
        saved_arena_top = context->move_arena_top;
        uint32_t skip_ft = ((uint32_t)staged_tt_move.path[0] << 5) | (uint32_t)staged_tt_move.path[1];
        if (!v3b_generate_moves_arena(
            context, position, ply, false, &staged_tt_move, skip_ft, &moves, &move_count
        )) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        if (move_count <= 1U) {
            context->move_arena_top = saved_arena_top;
            goto v3b_store_tt;
        }
        keys = v3b_order_keys_buf(context, move_count, local_keys);
        if (MAKHOS_UNLIKELY(keys == NULL)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        keys[0] = v3b_pack_order_key(10000000, 0U);
        for (uint32_t i = 1U; i < move_count; ++i) {
            int32_t w = move_order_weight_no_tt_ptr(context, position, &moves[i], ply);
            keys[i] = v3b_pack_order_key(w, i);
        }
        start_index = 1U;
        sorted_upto = 1U;
    } else
#endif
    {
        saved_arena_top = context->move_arena_top;
        if (!v3b_generate_moves_arena(
            context, position, ply, has_cap, NULL, UINT32_MAX, &moves, &move_count
        )) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        if (MAKHOS_UNLIKELY(move_count == 0U)) {
            context->move_arena_top = saved_arena_top;
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
        keys = v3b_order_keys_buf(context, move_count, local_keys);
        if (MAKHOS_UNLIKELY(keys == NULL)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
#if MAKHOS_TT_CLUSTER16
        int32_t tt_move_idx = -1;
        for (uint32_t i = 0U; i < move_count; ++i) {
            int32_t w;
            if (tt_move_sig != 0U && tt_move_idx < 0 && encode_tt16_move(&moves[i]) == tt_move_sig) {
                tt_move_idx = (int32_t)i;
                w = 10000000;
            } else {
                w = move_order_weight_no_tt_ptr(context, position, &moves[i], ply);
            }
            keys[i] = v3b_pack_order_key(w, i);
        }
#if MAKHOS_SINGULAR
        if (may_singular && tt_move_idx >= 0 && move_count > 1U) {
            (void)v3b_pick_best_move_idx(keys, 0U, move_count);
            sorted_upto = 1U;
            int singular_beta = singular_tt_score - MAKHOS_SINGULAR_MARGIN * depth;
            int singular_depth = (depth - 1) / 2;
            bool singular = true;
            for (uint32_t sidx = 1U; sidx < move_count; ++sidx) {
                uint32_t mi = v3b_pick_best_move_idx(keys, sidx, move_count);
                sorted_upto = sidx + 1U;
                Move *move = &moves[mi];
                uint64_t child_key;
                size_t child_tt_index;
                bool child_has_key;
                v3b_prefetch_child_tt(
                    context, &move->next, singular_depth,
                    &child_key, &child_tt_index, &child_has_key
                );
                context->line[ply + 1] = move->next;
#if MAKHOS_CONT_HIST
                context->prev_move_to[ply + 1] = (uint8_t)move->path[move->path_len - 1];
#endif
                if (!native_search_prepare_child(context, move->next, ply + 1)) {
                    context->move_arena_top = saved_arena_top;
                    return 0;
                }
                int score = -native_negamax_ptr(
                    context, &move->next, singular_depth,
                    -singular_beta, -singular_beta + 1, ply + 1, true,
#if MAKHOS_CUT_NODE_LMR
                    cut_node,
#endif
                    child_key, child_tt_index, child_has_key
                );
                if (context->repetition_dependent[ply + 1]) {
                    context->repetition_dependent[ply] = 1;
                }
                if (context->stopped) {
                    context->move_arena_top = saved_arena_top;
                    return 0;
                }
                if (score >= singular_beta) {
                    singular = false;
                    break;
                }
            }
            singular_extension = singular ? 1 : 0;
        }
#endif
#else
#if MAKHOS_COMPACT_TT && !MAKHOS_STABLE_TT_MOVE
        NativeCompactMove current_tt_move;
#if MAKHOS_SHARED_TT
        NativeTTEntry refreshed_entry;
        load_native_tt_entry(context, tt_index, &refreshed_entry);
        current_tt_move = refreshed_entry.best_move;
#else
        current_tt_move = entry->best_move;
#endif
        if (
            has_tt_compact_snapshot &&
            memcmp(
                &tt_compact_snapshot,
                &current_tt_move,
                sizeof(tt_compact_snapshot)
            ) != 0
        ) {
            tt_compact_snapshot = current_tt_move;
            expand_compact_tt_move(&tt_move_storage, &tt_compact_snapshot);
            tt_move = &tt_move_storage;
        }
#endif
        int32_t tt_move_idx = -1;
        for (uint32_t i = 0U; i < move_count; ++i) {
            int32_t w;
            if (tt_move != NULL && tt_move_idx < 0 && same_move(&moves[i], tt_move)) {
                tt_move_idx = (int32_t)i;
                w = 10000000;
            } else {
                w = move_order_weight_no_tt_ptr(context, position, &moves[i], ply);
            }
            keys[i] = v3b_pack_order_key(w, i);
        }
#if MAKHOS_SINGULAR
        if (may_singular && tt_move != NULL && tt_move_idx >= 0 && move_count > 1U) {
            (void)v3b_pick_best_move_idx(keys, 0U, move_count);
            sorted_upto = 1U;
            int singular_beta = singular_tt_score - MAKHOS_SINGULAR_MARGIN * depth;
            int singular_depth = (depth - 1) / 2;
            bool singular = true;
            for (uint32_t sidx = 1U; sidx < move_count; ++sidx) {
                uint32_t mi = v3b_pick_best_move_idx(keys, sidx, move_count);
                sorted_upto = sidx + 1U;
                Move *move = &moves[mi];
                uint64_t child_key;
                size_t child_tt_index;
                bool child_has_key;
                v3b_prefetch_child_tt(
                    context, &move->next, singular_depth,
                    &child_key, &child_tt_index, &child_has_key
                );
                context->line[ply + 1] = move->next;
#if MAKHOS_CONT_HIST
                context->prev_move_to[ply + 1] = (uint8_t)move->path[move->path_len - 1];
#endif
                if (!native_search_prepare_child(context, move->next, ply + 1)) {
                    context->move_arena_top = saved_arena_top;
                    return 0;
                }
                int score = -native_negamax_ptr(
                    context, &move->next, singular_depth,
                    -singular_beta, -singular_beta + 1, ply + 1, true,
#if MAKHOS_CUT_NODE_LMR
                    cut_node,
#endif
                    child_key, child_tt_index, child_has_key
                );
                if (context->repetition_dependent[ply + 1]) {
                    context->repetition_dependent[ply] = 1;
                }
                if (context->stopped) {
                    context->move_arena_top = saved_arena_top;
                    return 0;
                }
                if (score >= singular_beta) {
                    singular = false;
                    break;
                }
            }
            singular_extension = singular ? 1 : 0;
        }
#endif
#endif
    }

    for (uint32_t index = start_index; index < move_count; ++index) {
        uint32_t mi = (index < sorted_upto)
            ? v3b_unpack_order_idx(keys[index])
            : v3b_pick_best_move_idx(keys, index, move_count);
        Move *move = &moves[mi];
        int score;
        if (index == 0U) {
#if MAKHOS_SINGULAR
            int first_depth = depth - 1 + singular_extension;
#else
            int first_depth = depth - 1;
#endif
            uint64_t child_key;
            size_t child_tt_index;
            bool child_has_key;
            v3b_prefetch_child_tt(
                context, &move->next, first_depth,
                &child_key, &child_tt_index, &child_has_key
            );
            context->line[ply + 1] = move->next;
#if MAKHOS_CONT_HIST
            context->prev_move_to[ply + 1] = (uint8_t)move->path[move->path_len - 1];
#endif
            if (!native_search_prepare_child(context, move->next, ply + 1)) {
                context->move_arena_top = saved_arena_top;
                return 0;
            }
            score = -native_negamax_ptr(
                context, &move->next, first_depth, -beta, -alpha, ply + 1, true,
#if MAKHOS_CUT_NODE_LMR
                (beta - alpha > 1) ? false : !cut_node,
#endif
                child_key, child_tt_index, child_has_key
            );
        } else {
            bool quiet = move->capture_count == 0 && !move->promotes;
#if MAKHOS_LMR_LOG
            int reduction = 0;
            if (quiet && index >= 2U && depth >= 3) {
                reduction = LMR_TABLE[depth < 64 ? depth : 63][
                    index + 1U < 32U ? index + 1U : 31U
                ];
                if (beta - alpha > 1 && reduction > 0) --reduction;
#if MAKHOS_CUT_NODE_LMR
                if (cut_node && beta - alpha == 1) ++reduction;
#endif
#if MAKHOS_HIST_LMR
                {
                    int32_t h = context->history[position->turn][move->path[0]][move->path[move->path_len - 1]];
                    int adj = (h - MAKHOS_HIST_LMR_BIAS) / MAKHOS_HIST_LMR_DIV;
                    if (adj > MAKHOS_HIST_LMR_MAX) adj = MAKHOS_HIST_LMR_MAX;
                    else if (adj < -MAKHOS_HIST_LMR_MAX) adj = -MAKHOS_HIST_LMR_MAX;
                    reduction -= adj;
                    if (reduction < 0) reduction = 0;
                }
#endif
                if (reduction > depth - 2) reduction = depth - 2;
            }
#else
            int reduction = quiet && index >= 3U && depth >= 3
                ? 1 + (MAKHOS_LMR_SECOND_REDUCTION && index >= 6U ? 1 : 0)
                : 0;
#endif
            int child_depth = depth - 1 - reduction;
            uint64_t child_key;
            size_t child_tt_index;
            bool child_has_key;
            v3b_prefetch_child_tt(
                context, &move->next, child_depth,
                &child_key, &child_tt_index, &child_has_key
            );
            context->line[ply + 1] = move->next;
#if MAKHOS_CONT_HIST
            context->prev_move_to[ply + 1] = (uint8_t)move->path[move->path_len - 1];
#endif
            if (!native_search_prepare_child(context, move->next, ply + 1)) {
                context->move_arena_top = saved_arena_top;
                return 0;
            }
            score = -native_negamax_ptr(
                context,
                &move->next,
                child_depth,
                -alpha - 1,
                -alpha,
                ply + 1,
                true,
#if MAKHOS_CUT_NODE_LMR
                true,
#endif
                child_key,
                child_tt_index,
                child_has_key
            );
            if (!context->stopped && score > alpha) {
                if (!child_has_key) {
                    v3b_prefetch_child_tt(
                        context, &move->next, depth - 1,
                        &child_key, &child_tt_index, &child_has_key
                    );
                }
#if MAKHOS_TT_PREFETCH && !MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX
                else if (depth - 1 > 0) {
                    __builtin_prefetch(&context->tt[child_tt_index], 0, 3);
                }
#endif
                score = -native_negamax_ptr(
                    context,
                    &move->next,
                    depth - 1,
                    -beta,
                    -alpha,
                    ply + 1,
                    true,
#if MAKHOS_CUT_NODE_LMR
                    (beta - alpha > 1) ? false : !cut_node,
#endif
                    child_key,
                    child_tt_index,
                    child_has_key
                );
            }
        }
        if (context->repetition_dependent[ply + 1]) {
            context->repetition_dependent[ply] = 1;
        }
        if (context->stopped) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        bool child_tainted = (context->nmp_tainted[ply + 1] != 0);
        if (child_tainted) any_tainted = true;
#endif
        if (score > best_score) {
            best_score = score;
            best_move = *move;
#if MAKHOS_NMP_TAINT_VERIFY
            best_tainted = child_tainted;
#endif
            store_native_pv_move(&context->pv[ply][0], move);
            uint8_t child_length = context->pv_length[ply + 1];
            if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
            }
            if (child_length > 0) {
                memcpy(
                    &context->pv[ply][1],
                    &context->pv[ply + 1][0],
                    (size_t)child_length * sizeof(NativePVMove)
                );
            }
            context->pv_length[ply] = (uint8_t)(child_length + 1);
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            record_search_cutoff_ptr(context, position, move, depth, ply);
#if MAKHOS_HISTORY_MALUS
            if (move->capture_count == 0 && ply < MAKHOS_SEARCH_MAX_PLY) {
                apply_history_malus_keys_ptr(
                    context, position, moves, keys, index, depth
#if MAKHOS_CONT_HIST
                    ,
                    ply
#endif
                );
            }
#endif
            break;
        }
    }
    context->move_arena_top = saved_arena_top;

#if MAKHOS_TT_CLUSTER16
v3b_store_tt:
#endif
    {
        uint8_t flag = best_score >= beta
            ? SEARCH_TT_LOWER
            : (best_score > original_alpha ? SEARCH_TT_EXACT : SEARCH_TT_UPPER);
#if MAKHOS_NMP_TAINT_VERIFY
        bool node_tainted =
            best_score >= -MAKHOS_TAINT_DRAW_BAND &&
            best_score <= MAKHOS_TAINT_DRAW_BAND &&
            (flag == SEARCH_TT_LOWER ? best_tainted : any_tainted);
        context->nmp_tainted[ply] = node_tainted ? 1 : 0;
#endif
#if MAKHOS_CORR_HIST
        if (
            !context->stopped &&
            !context->repetition_dependent[ply] &&
            has_static_eval &&
            !has_cap &&
            best_move.capture_count == 0 &&
            !best_move.promotes &&
            best_score > -300000 && best_score < 300000 &&
            (
                flag == SEARCH_TT_EXACT ||
                (flag == SEARCH_TT_LOWER && best_score > static_eval) ||
                (flag == SEARCH_TT_UPPER && best_score < static_eval)
            )
        ) {
#if MAKHOS_CORR_HIST_RAW && MAKHOS_NNUE_SEARCH_CANDIDATE
            update_corr_hist(context, *position, depth, best_score - raw_eval);
#else
            update_corr_hist(context, *position, depth, best_score - static_eval);
#endif
        }
#endif
        if (!context->repetition_dependent[ply]) {
#if MAKHOS_SHARED_TT
            (void)store_native_tt_entry(
                context,
                tt_index,
                key,
                best_score,
                depth,
                flag,
                &best_move,
                ply
#if MAKHOS_NMP_TAINT_VERIFY
                ,
                node_tainted
#endif
            );
#else
            if (
                entry->key != key ||
#if !MAKHOS_TT_KEEP_DEEP_STALE_SAME_KEY
                entry->generation != context->generation ||
#endif
                depth >= entry->depth
            ) {
                entry->key = key;
                entry->score = score_to_tt(best_score, ply);
                entry->depth = (int16_t)depth;
                entry->flag = flag;
                entry->generation = context->generation;
#if MAKHOS_COMPACT_TT
                compact_tt_move(&entry->best_move, &best_move);
#else
                entry->best_move = best_move;
#endif
            }
#endif
        }
    }
    return best_score;
}

static int native_negamax(
    NativeSearchContext *context,
    Position position,
    int depth,
    int alpha,
    int beta,
    int ply,
    bool allow_null
#if MAKHOS_CUT_NODE_LMR
    ,
    bool cut_node
#endif
) {
    uint64_t k = 0U;
    size_t idx = 0U;
    bool has_k = false;
    v3b_prefetch_child_tt(context, &position, depth, &k, &idx, &has_k);
    return native_negamax_ptr(
        context, &position, depth, alpha, beta, ply, allow_null,
#if MAKHOS_CUT_NODE_LMR
        cut_node,
#endif
        k, idx, has_k
    );
}
#else
static int native_negamax(
    NativeSearchContext *context,
    Position position,
    int depth,
    int alpha,
    int beta,
    int ply,
    bool allow_null
#if MAKHOS_CUT_NODE_LMR
    ,
    bool cut_node
#endif
) {
    if (
        ply >= MAKHOS_SEARCH_MAX_PLY - 1 ||
        search_clock_horizon(context, position)
    ) {
#if MAKHOS_NMP_TAINT_VERIFY
        context->nmp_tainted[ply] = 0;
#endif
        return native_search_evaluate(context, position, position.turn, ply);
    }
    context->repetition_dependent[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    context->nmp_tainted[ply] = 0;
#endif
    if (depth <= 0) {
        return native_quiescence(context, position, alpha, beta, ply);
    }
#if MAKHOS_TT_PREFETCH && !MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX
    uint64_t key = SEARCH_KEY_FOR(search_clock_off(context), position);
    size_t tt_index = native_tt_index(context, key);
    __builtin_prefetch(&context->tt[tt_index], 0, 3);
#endif
    context->pv_length[ply] = 0;
    ++context->nodes;
    if (search_time_expired(context)) return 0;
    int repetition_count = context->repetition_limit > 0
        ? search_repetition_count(
            context,
            position,
            ply
#if MAKHOS_REPETITION_CENSUS
            ,
            false
#endif
        )
        : 1;
    if (
        context->repetition_limit > 0 &&
        repetition_count >= context->repetition_limit
    ) {
        context->repetition_dependent[ply] = 1;
        context->pv_length[ply] = 0;
        return 0;
    }
    if (search_rules_draw(context, position)) {
        context->pv_length[ply] = 0;
        return 0;
    }
#if MAKHOS_SEARCH_TB_DRAW
    {
        int tb_score;
        if (search_tablebase_draw(context, position, ply, &tb_score)) {
            context->pv_length[ply] = 0;
            return tb_score;
        }
    }
#endif

    MoveList *moves;
#if !MAKHOS_EARLY_TT_CUTOFF
    if (!generate_search_moves(context, position, ply, &moves)) {
        return 0;
    }
    if (moves->count == 0) {
        context->pv_length[ply] = 0;
        return -MAKHOS_SEARCH_MATE + ply;
    }
#endif

#if !(MAKHOS_TT_PREFETCH && !MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX)
    uint64_t key;
#if MAKHOS_STRICT_SEARCH_POSITION_KEY_LEGACY_TT_INDEX
    uint64_t legacy_index_key;
    search_position_key_with_legacy_tt_index(
        search_clock_off(context), position, &key, &legacy_index_key
    );
    size_t tt_index = native_tt_index(context, legacy_index_key);
#else
    key = SEARCH_KEY_FOR(search_clock_off(context), position);
    size_t tt_index = native_tt_index(context, key);
#endif
#endif
#if MAKHOS_TT_CLUSTER16
    NativeTTEntry entry_snapshot;
    bool tt_found = false;
    uint16_t tt_move_sig = 0U;
    for (size_t way = 0; way < 4; ++way) {
        NativeTTEntry slot;
        load_native_tt_entry(context, tt_index + way, &slot);
        if ((slot.flag_gen & 3U) != SEARCH_TT_EMPTY && slot.key == key) {
            entry_snapshot = slot;
            tt_found = true;
            break;
        }
    }
    SEARCH_TELEMETRY_INC(context, tt_probes);
    Move *tt_move = NULL;
    Move tt_move_storage;
#if MAKHOS_SINGULAR
    int singular_tt_score = 0;
    int singular_tt_depth = -1;
    uint8_t singular_tt_flag = SEARCH_TT_EMPTY;
#endif
    if (tt_found) {
        uint8_t entry_flag = entry_snapshot.flag_gen & 3U;
#if MAKHOS_NMP_TAINT_VERIFY
        bool entry_tainted = (entry_snapshot.flag_gen & 4U) != 0U;
#endif
        int entry_depth = (int)entry_snapshot.depth;
        SEARCH_TELEMETRY_INC(context, tt_hits);
#if MAKHOS_SINGULAR
        singular_tt_score = score_from_tt(entry_snapshot.score, ply);
        singular_tt_depth = entry_depth;
        singular_tt_flag = entry_flag;
#endif
        tt_move_sig = entry_snapshot.move_sig;
        if (
            entry_depth >= depth &&
            repetition_count <= 1 &&
            position.reversible_plies + depth < context->no_progress_plies
        ) {
            int tt_score = score_from_tt(entry_snapshot.score, ply);
            bool tt_cutoff =
                entry_flag == SEARCH_TT_EXACT ||
                (entry_flag == SEARCH_TT_LOWER && tt_score >= beta) ||
                (entry_flag == SEARCH_TT_UPPER && tt_score <= alpha);
#if MAKHOS_NMP_TAINT_VERIFY
            bool draw_tainted = entry_tainted &&
                tt_score >= -MAKHOS_TAINT_DRAW_BAND &&
                tt_score <= MAKHOS_TAINT_DRAW_BAND;
            if (tt_cutoff && draw_tainted && context->verify_nmp_draw) {
                tt_cutoff = false;
            }
#endif
            if (tt_cutoff) {
#if MAKHOS_EARLY_TT_CUTOFF
                if (!native_has_legal_move(position)) {
                    context->pv_length[ply] = 0;
                    return -MAKHOS_SEARCH_MATE + ply;
                }
#endif
#if MAKHOS_NMP_TAINT_VERIFY
                context->nmp_tainted[ply] = draw_tainted ? 1 : 0;
#endif
                context->pv_length[ply] = 0;
                SEARCH_TELEMETRY_INC(context, tt_cutoffs);
                return tt_score;
            }
        }
    }
#else
#if MAKHOS_SHARED_TT
    NativeTTEntry entry_snapshot;
    load_native_tt_entry(context, tt_index, &entry_snapshot);
    NativeTTEntry *entry = &entry_snapshot;
#else
    NativeTTEntry *entry = &context->tt[tt_index];
#endif
    SEARCH_TELEMETRY_INC(context, tt_probes);
    if (entry->flag != SEARCH_TT_EMPTY && entry->key != key) {
        SEARCH_TELEMETRY_INC(context, tt_collisions);
    }
    Move *tt_move = NULL;
#if MAKHOS_COMPACT_TT
    Move tt_move_storage;
    NativeCompactMove tt_compact_snapshot;
#if !MAKHOS_STABLE_TT_MOVE
    bool has_tt_compact_snapshot = false;
#endif
#endif
#if MAKHOS_SINGULAR
    int singular_tt_score = 0;
    int singular_tt_depth = -1;
    uint8_t singular_tt_flag = SEARCH_TT_EMPTY;
#endif
    if (entry->key == key && entry->flag != SEARCH_TT_EMPTY) {
        SEARCH_TELEMETRY_INC(context, tt_hits);
#if MAKHOS_SINGULAR
        singular_tt_score = score_from_tt(entry->score, ply);
        singular_tt_depth = entry->depth;
        singular_tt_flag = entry->flag;
#endif
#if MAKHOS_COMPACT_TT
        tt_compact_snapshot = entry->best_move;
#if !MAKHOS_STABLE_TT_MOVE
        has_tt_compact_snapshot = true;
#endif
        expand_compact_tt_move(&tt_move_storage, &tt_compact_snapshot);
        tt_move = &tt_move_storage;
#else
        tt_move = &entry->best_move;
#endif
        if (tt_move != NULL) {
            store_native_pv_move(&context->pv[ply][0], tt_move);
            context->pv_length[ply] = 1;
        }
        if (
            entry->depth >= depth &&
            repetition_count <= 1 &&
            position.reversible_plies + depth < context->no_progress_plies
        ) {
            int tt_score = score_from_tt(entry->score, ply);
            bool tt_cutoff =
                entry->flag == SEARCH_TT_EXACT ||
                (entry->flag == SEARCH_TT_LOWER && tt_score >= beta) ||
                (entry->flag == SEARCH_TT_UPPER && tt_score <= alpha);
            if (tt_cutoff) {
#if MAKHOS_EARLY_TT_CUTOFF
                /*
                 * The accepted ordering checks terminality before trusting a
                 * 64-bit TT key.  Preserve that collision-safe precedence,
                 * but pay for the lightweight check only on an actual cutoff.
                 */
                if (!native_has_legal_move(position)) {
                    context->pv_length[ply] = 0;
                    return -MAKHOS_SEARCH_MATE + ply;
                }
#endif
                SEARCH_TELEMETRY_INC(context, tt_cutoffs);
                return tt_score;
            }
        }
    }
#endif

#if MAKHOS_EARLY_TT_CUTOFF
    if (!generate_search_moves(context, position, ply, &moves)) {
        return 0;
    }
    if (moves->count == 0) {
        /* Defensive agreement check with native_has_legal_move(). */
        context->pv_length[ply] = 0;
        return -MAKHOS_SEARCH_MATE + ply;
    }
#endif

#if MAKHOS_IIR_CENSUS
    record_iir_census(
        context,
        depth,
        alpha,
        beta,
        ply,
        tt_move,
        moves->moves[0].capture_count != 0
    );
#endif

#if MAKHOS_RFP_CENSUS
    int rfp_census_delta = 0;
    int rfp_census_slot = record_rfp_census_node(
        context,
        position,
        moves,
        depth,
        alpha,
        beta,
        ply,
        repetition_count,
        &rfp_census_delta
    );
#endif

#if MAKHOS_REVERSE_FUTILITY
    /*
     * Reverse futility: at a guarded shallow null-window node, a static
     * evaluation this far above beta stands in for the search.  Return the
     * bound only, and store nothing in the TT.
     */
    if (
        ply > 0 && beta - alpha == 1 && depth <= MAKHOS_RFP_MAX_DEPTH &&
        reverse_futility_guard(
            context, position, moves, beta, repetition_count
        ) == RFP_ELIGIBLE &&
        native_search_evaluate(context, position, position.turn, ply) -
            MAKHOS_RFP_MARGIN * depth >= beta
    ) {
        if (context->stopped) return 0;
        context->pv_length[ply] = 0;
        return beta;
    }
#endif

#if MAKHOS_CORR_HIST
    bool has_static_eval = false;
    int static_eval = 0;
#if MAKHOS_CORR_HIST_RAW
    int raw_eval = 0;
#endif
    bool can_eval_quiet =
        moves->moves[0].capture_count == 0 &&
        native_count_bits(occupied(position)) > 6 &&
        repetition_count <= 1;
    if (can_eval_quiet && beta - alpha > 1 && depth >= 2) {
#if MAKHOS_CORR_HIST_RAW && MAKHOS_NNUE_SEARCH_CANDIDATE
        raw_eval = native_nnue_evaluate(context, position, position.turn, ply);
        static_eval = apply_corr_hist(context, position, position.turn, raw_eval);
#else
        static_eval = native_search_evaluate(context, position, position.turn, ply);
#endif
        has_static_eval = true;
    }
#endif
    if (
        MAKHOS_NULL_MOVE && allow_null && depth >= 3 && ply > 0 &&
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
        (ply >= context->nmp_min_ply || position.turn != context->nmp_side) &&
#endif
#if MAKHOS_NMP_TAINT_VERIFY
        (ply >= context->verify_nmp_min_ply || position.turn != context->verify_nmp_side) &&
        !(context->verify_nmp_draw && beta >= -MAKHOS_TAINT_DRAW_BAND && beta <= MAKHOS_TAINT_DRAW_BAND) &&
#endif
        moves->moves[0].capture_count == 0 &&
        native_count_bits(occupied(position)) > 6 &&
        repetition_count <= 1
#if MAKHOS_NULL_EVAL_GUARD
        /*
         * Try null move only where a fail high is expected: a null-window
         * node, away from mate bounds, whose static evaluation already
         * reaches beta.  The evaluation comes last so the cheap guards
         * short-circuit it.
         */
        && beta - alpha == 1 &&
        beta > -MAKHOS_SEARCH_MATE + 1000 &&
        beta < MAKHOS_SEARCH_MATE - 1000 &&
#if MAKHOS_CORR_HIST
#if MAKHOS_CORR_HIST_RAW && MAKHOS_NNUE_SEARCH_CANDIDATE
        ((raw_eval = native_nnue_evaluate(context, position, position.turn, ply)),
         (static_eval = apply_corr_hist(context, position, position.turn, raw_eval)),
         (has_static_eval = true),
         static_eval >= beta)
#else
        ((static_eval = native_search_evaluate(context, position, position.turn, ply)),
         (has_static_eval = true),
         static_eval >= beta)
#endif
#else
        native_search_evaluate(context, position, position.turn, ply) >= beta
#endif
#endif
    ) {
        SEARCH_TELEMETRY_INC(context, null_attempts);
#if MAKHOS_ADAPTIVE_NMP
        int reduction = 2 + (depth >= 6 ? 1 : 0) + (depth >= 12 ? 1 : 0) + (depth >= 18 ? 1 : 0);
        if (reduction > depth - 2) reduction = depth - 2;
#else
        int reduction = depth >= NULL_DEEP_DEPTH ? NULL_DEEP_REDUCTION : 2;
#endif
        Position null_position = position;
        null_position.turn = other(position.turn);
        ++null_position.reversible_plies;
        context->line[ply + 1] = null_position;
#if MAKHOS_CONT_HIST
        context->prev_move_to[ply + 1] = 32U;
#endif
        if (!native_search_prepare_child(context, null_position, ply + 1)) {
            return 0;
        }
        int null_score = -native_negamax(
            context,
            null_position,
            depth - 1 - reduction,
            -beta,
            -beta + 1,
            ply + 1,
            false
#if MAKHOS_CUT_NODE_LMR
            ,
            !cut_node
#endif
        );
        if (context->repetition_dependent[ply + 1]) {
            context->repetition_dependent[ply] = 1;
        }
        if (context->stopped) {
            return 0;
        }
#if MAKHOS_NULL_VERIFY
        if (null_score >= beta && depth >= MAKHOS_NULL_VERIFY_MIN_DEPTH) {
            /*
             * Re-enter this node with the same position and ply: the move
             * workspace is regenerated identically (ordering comes later) and
             * the entry resets repetition_dependent[ply], so the flags set so
             * far are saved and OR-ed back.  When MAKHOS_NMP_MIN_PLY_DEPTH > 0,
             * deep verifications also apply Stockfish-style same-side nmp_min_ply
             * lockout so chained null moves cannot hide deep zugzwangs.
             */
            uint8_t dependent = context->repetition_dependent[ply];
            int vdepth = depth - 1 - reduction;
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
            int saved_min_ply = context->nmp_min_ply;
            uint8_t saved_side = context->nmp_side;
            bool set_lockout = (depth >= MAKHOS_NMP_MIN_PLY_DEPTH && ply <= 12 && saved_min_ply == 0);
            if (set_lockout) {
                context->nmp_min_ply = ply + 8;
                context->nmp_side = position.turn;
            }
#endif
            int verified = native_negamax(
                context,
                position,
                vdepth,
                beta - 1,
                beta,
                ply,
                false
#if MAKHOS_CUT_NODE_LMR
                ,
                cut_node
#endif
            );
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
            if (set_lockout) {
                context->nmp_min_ply = saved_min_ply;
                context->nmp_side = saved_side;
            }
#endif
            context->repetition_dependent[ply] |= dependent;
            if (context->stopped) {
                return 0;
            }
            if (verified < beta) null_score = verified;
        }
#endif
        if (null_score >= beta) {
            SEARCH_TELEMETRY_INC(context, null_cutoffs);
#if MAKHOS_RFP_CENSUS
            record_rfp_census_outcome(
                context, rfp_census_slot, rfp_census_delta, true
            );
#endif
#if MAKHOS_NMP_TAINT_VERIFY
            if (beta >= -MAKHOS_TAINT_DRAW_BAND && beta <= MAKHOS_TAINT_DRAW_BAND) {
                context->nmp_tainted[ply] = 1;
            }
#endif
            return beta;
        }
    }

#if MAKHOS_TT_CLUSTER16
    if (tt_move_sig != 0U) {
        for (uint32_t index = 0; index < moves->count; ++index) {
            if (encode_tt16_move(&moves->moves[index]) == tt_move_sig) {
                tt_move_storage = moves->moves[index];
                tt_move = &tt_move_storage;
                break;
            }
        }
    }
#elif MAKHOS_COMPACT_TT && !MAKHOS_STABLE_TT_MOVE
    /*
     * The accepted full-Move TT keeps tt_move as a pointer into the direct-map
     * entry. A null search can replace that entry before ordering, so refresh
     * only when the compact payload changed to preserve node-for-node behavior.
     * Stabilizing this pointer is a separate search experiment, not part of the
     * representation refactor.
     */
    NativeCompactMove current_tt_move;
#if MAKHOS_SHARED_TT
    NativeTTEntry refreshed_entry;
    load_native_tt_entry(context, tt_index, &refreshed_entry);
    current_tt_move = refreshed_entry.best_move;
#else
    current_tt_move = entry->best_move;
#endif
    if (
        has_tt_compact_snapshot &&
        memcmp(
            &tt_compact_snapshot,
            &current_tt_move,
            sizeof(tt_compact_snapshot)
        ) != 0
    ) {
        tt_compact_snapshot = current_tt_move;
        expand_compact_tt_move(&tt_move_storage, &tt_compact_snapshot);
        tt_move = &tt_move_storage;
    }
#endif

    order_search_moves(
        context,
        position,
        moves->moves,
        moves->count,
        tt_move,
        ply
    );
    int original_alpha = alpha;
#if MAKHOS_SINGULAR
    /*
     * Singular verification: the ordered TT move sits first.  Search every
     * other move at half depth against a null window just below the TT lower
     * bound; if none reaches it, the TT move is singular and gets one ply more.
     * Children have their own keys, so no excluded-move TT slot is needed.
     */
    int singular_extension = 0;
    if (
        ply > 0 && depth >= MAKHOS_SINGULAR_MIN_DEPTH && tt_move != NULL &&
        moves->count > 1 && same_move(&moves->moves[0], tt_move) &&
        (singular_tt_flag == SEARCH_TT_LOWER ||
         singular_tt_flag == SEARCH_TT_EXACT) &&
        singular_tt_depth >= depth - 3 && repetition_count <= 1 &&
        singular_tt_score > -MAKHOS_SEARCH_MATE + 1000 &&
        singular_tt_score < MAKHOS_SEARCH_MATE - 1000
    ) {
        int singular_beta = singular_tt_score - MAKHOS_SINGULAR_MARGIN * depth;
        int singular_depth = (depth - 1) / 2;
        bool singular = true;
        for (uint32_t index = 1; index < moves->count; ++index) {
            Move *move = &moves->moves[index];
            context->line[ply + 1] = move->next;
#if MAKHOS_CONT_HIST
            context->prev_move_to[ply + 1] = (uint8_t)move->path[move->path_len - 1];
#endif
            if (!native_search_prepare_child(context, move->next, ply + 1)) {
                return 0;
            }
            int score = -native_negamax(
                context, move->next, singular_depth,
                -singular_beta, -singular_beta + 1, ply + 1, true
#if MAKHOS_CUT_NODE_LMR
                ,
                cut_node
#endif
            );
            if (context->repetition_dependent[ply + 1]) {
                context->repetition_dependent[ply] = 1;
            }
            if (context->stopped) return 0;
            if (score >= singular_beta) {
                singular = false;
                break;
            }
        }
        singular_extension = singular ? 1 : 0;
    }
#endif
    int best_score = -MAKHOS_SEARCH_INFINITY;
    Move best_move;
    memset(&best_move, 0, sizeof(best_move));
    context->pv_length[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    bool best_tainted = false;
    bool any_tainted = false;
#endif

    for (uint32_t index = 0; index < moves->count; ++index) {
        Move *move = &moves->moves[index];
        context->line[ply + 1] = move->next;
#if MAKHOS_CONT_HIST
        context->prev_move_to[ply + 1] = (uint8_t)move->path[move->path_len - 1];
#endif
        if (!native_search_prepare_child(context, move->next, ply + 1)) {
            return 0;
        }
        int score;
        if (index == 0) {
#if MAKHOS_SINGULAR
            int first_depth = depth - 1 + singular_extension;
#else
            int first_depth = depth - 1;
#endif
            score = -native_negamax(
                context, move->next, first_depth, -beta, -alpha, ply + 1, true
#if MAKHOS_CUT_NODE_LMR
                ,
                (beta - alpha > 1) ? false : !cut_node
#endif
            );
        } else {
            bool quiet = move->capture_count == 0 && !move->promotes;
#if MAKHOS_LMR_LOG
            /* Quiet moves from the third on; one ply less at PV nodes, and
             * always at least one ply of depth left. */
            int reduction = 0;
            if (quiet && index >= 2 && depth >= 3) {
                reduction = LMR_TABLE[depth < 64 ? depth : 63][
                    index + 1 < 32 ? index + 1 : 31
                ];
                if (beta - alpha > 1 && reduction > 0) --reduction;
#if MAKHOS_CUT_NODE_LMR
                if (cut_node && beta - alpha == 1) ++reduction;
#endif
#if MAKHOS_HIST_LMR
                {
                    int32_t h = context->history[position.turn][move->path[0]][move->path[move->path_len - 1]];
                    int adj = (h - MAKHOS_HIST_LMR_BIAS) / MAKHOS_HIST_LMR_DIV;
                    if (adj > MAKHOS_HIST_LMR_MAX) adj = MAKHOS_HIST_LMR_MAX;
                    else if (adj < -MAKHOS_HIST_LMR_MAX) adj = -MAKHOS_HIST_LMR_MAX;
                    reduction -= adj;
                    if (reduction < 0) reduction = 0;
                }
#endif
                if (reduction > depth - 2) reduction = depth - 2;
            }
#else
            int reduction = quiet && index >= 3 && depth >= 3
                ? 1 + (MAKHOS_LMR_SECOND_REDUCTION && index >= 6 ? 1 : 0)
                : 0;
#endif
            score = -native_negamax(
                context,
                move->next,
                depth - 1 - reduction,
                -alpha - 1,
                -alpha,
                ply + 1,
                true
#if MAKHOS_CUT_NODE_LMR
                ,
                true
#endif
            );
            if (!context->stopped && score > alpha) {
                SEARCH_TELEMETRY_INC(context, pvs_researches);
                if (reduction > 0) {
                    SEARCH_TELEMETRY_INC(context, lmr_researches);
                }
                score = -native_negamax(
                    context,
                    move->next,
                    depth - 1,
                    -beta,
                    -alpha,
                    ply + 1,
                    true
#if MAKHOS_CUT_NODE_LMR
                    ,
                    (beta - alpha > 1) ? false : !cut_node
#endif
                );
            }
        }
        if (context->repetition_dependent[ply + 1]) {
            context->repetition_dependent[ply] = 1;
        }
        if (context->stopped) {
            return 0;
        }
#if MAKHOS_NMP_TAINT_VERIFY
        bool child_tainted = (context->nmp_tainted[ply + 1] != 0);
        if (child_tainted) any_tainted = true;
#endif
        if (score > best_score) {
            best_score = score;
            best_move = *move;
#if MAKHOS_NMP_TAINT_VERIFY
            best_tainted = child_tainted;
#endif
            store_native_pv_move(&context->pv[ply][0], move);
            uint8_t child_length = context->pv_length[ply + 1];
            if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
            }
            if (child_length > 0) {
                memcpy(
                    &context->pv[ply][1],
                    &context->pv[ply + 1][0],
                    (size_t)child_length * sizeof(NativePVMove)
                );
            }
            context->pv_length[ply] = (uint8_t)(child_length + 1);
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            SEARCH_TELEMETRY_INC(context, beta_cutoffs);
            SEARCH_TELEMETRY_ADD(context, beta_cutoff_index_sum, index);
            if (index == 0) {
                SEARCH_TELEMETRY_INC(context, beta_cutoff_first);
            }
            record_search_cutoff(context, position, move, depth, ply);
#if MAKHOS_HISTORY_MALUS
            if (move->capture_count == 0 && ply < MAKHOS_SEARCH_MAX_PLY) {
                apply_history_malus(
                    context, position, moves->moves, index, depth
#if MAKHOS_CONT_HIST
                    ,
                    ply
#endif
                );
            }
#endif
            break;
        }
    }

#if MAKHOS_RFP_CENSUS
    record_rfp_census_outcome(
        context, rfp_census_slot, rfp_census_delta, best_score >= beta
    );
#endif

    uint8_t flag = best_score >= beta
        ? SEARCH_TT_LOWER
        : (best_score > original_alpha ? SEARCH_TT_EXACT : SEARCH_TT_UPPER);
#if MAKHOS_NMP_TAINT_VERIFY
    bool node_tainted =
        best_score >= -MAKHOS_TAINT_DRAW_BAND &&
        best_score <= MAKHOS_TAINT_DRAW_BAND &&
        (flag == SEARCH_TT_LOWER ? best_tainted : any_tainted);
    context->nmp_tainted[ply] = node_tainted ? 1 : 0;
#endif
#if MAKHOS_CORR_HIST
    if (
        !context->stopped &&
        !context->repetition_dependent[ply] &&
        has_static_eval &&
        moves->moves[0].capture_count == 0 &&
        best_move.capture_count == 0 &&
        !best_move.promotes &&
        best_score > -300000 && best_score < 300000 &&
        (
            flag == SEARCH_TT_EXACT ||
            (flag == SEARCH_TT_LOWER && best_score > static_eval) ||
            (flag == SEARCH_TT_UPPER && best_score < static_eval)
        )
    ) {
#if MAKHOS_CORR_HIST_RAW && MAKHOS_NNUE_SEARCH_CANDIDATE
        update_corr_hist(context, position, depth, best_score - raw_eval);
#else
        update_corr_hist(context, position, depth, best_score - static_eval);
#endif
    }
#endif
    if (!context->repetition_dependent[ply]) {
#if MAKHOS_SHARED_TT
        int store_status = store_native_tt_entry(
            context,
            tt_index,
            key,
            best_score,
            depth,
            flag,
            &best_move,
            ply
#if MAKHOS_NMP_TAINT_VERIFY
            ,
            node_tainted
#endif
        );
        if (store_status != 0) {
            SEARCH_TELEMETRY_INC(context, tt_stores);
            if (store_status == 2) {
                SEARCH_TELEMETRY_INC(context, tt_replacements);
            }
        }
#else
        if (
            entry->key != key ||
#if !MAKHOS_TT_KEEP_DEEP_STALE_SAME_KEY
            entry->generation != context->generation ||
#endif
            depth >= entry->depth
        ) {
        SEARCH_TELEMETRY_INC(context, tt_stores);
        if (entry->flag != SEARCH_TT_EMPTY && entry->key != key) {
            SEARCH_TELEMETRY_INC(context, tt_replacements);
        }
        entry->key = key;
        entry->score = score_to_tt(best_score, ply);
        entry->depth = (int16_t)depth;
        entry->flag = flag;
        entry->generation = context->generation;
#if MAKHOS_COMPACT_TT
        compact_tt_move(&entry->best_move, &best_move);
#else
        entry->best_move = best_move;
#endif
        }
#endif
    }
    return best_score;
}
#endif

#if MAKHOS_SPEEDPACK_V3B && MAKHOS_EARLY_TT_CUTOFF && !MAKHOS_SEARCH_TELEMETRY && !MAKHOS_QSEARCH_TT_CENSUS
static int native_quiescence_ptr(
    NativeSearchContext *context,
    const Position *position,
    int alpha,
    int beta,
    int ply
) {
    if (MAKHOS_UNLIKELY(
        ply >= MAKHOS_SEARCH_MAX_PLY - 1 ||
        search_clock_horizon_ptr(context, position)
    )) {
#if MAKHOS_NMP_TAINT_VERIFY
        context->nmp_tainted[ply] = 0;
#endif
        return native_search_evaluate_leaf_ptr(context, position, position->turn, ply);
    }
    context->repetition_dependent[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    context->nmp_tainted[ply] = 0;
#endif
    ++context->nodes;
    if (MAKHOS_UNLIKELY(search_time_expired(context))) return 0;
    if (MAKHOS_UNLIKELY(
        context->repetition_limit > 0 &&
        search_repetition_count_ptr(
            context,
            position,
            ply
#if MAKHOS_REPETITION_CENSUS
            ,
            true
#endif
        ) >= context->repetition_limit
    )) {
        context->repetition_dependent[ply] = 1;
        context->pv_length[ply] = 0;
        return 0;
    }
    if (MAKHOS_UNLIKELY(search_rules_draw_ptr(context, position))) {
        context->pv_length[ply] = 0;
        return 0;
    }
#if MAKHOS_SEARCH_TB_DRAW
    {
        int tb_score;
        if (MAKHOS_UNLIKELY(search_tablebase_draw_fast(context, position, ply, &tb_score))) {
            context->pv_length[ply] = 0;
            return tb_score;
        }
    }
#endif
    if (MAKHOS_LIKELY(!fast_has_capture_bitboard_ptr(position))) {
        if (MAKHOS_UNLIKELY(!fast_has_quiet_move_bitboard_ptr(position))) {
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
        context->pv_length[ply] = 0;
        return native_search_evaluate_leaf_ptr(context, position, position->turn, ply);
    }

    uint32_t saved_arena_top = context->move_arena_top;
    Move *moves = NULL;
    uint32_t move_count = 0U;
    if (!v3b_generate_moves_arena(
        context, position, ply, true, NULL, UINT32_MAX, &moves, &move_count
    )) {
        context->move_arena_top = saved_arena_top;
        return 0;
    }
    if (MAKHOS_UNLIKELY(move_count == 0U)) {
        context->move_arena_top = saved_arena_top;
        if (!fast_has_quiet_move_bitboard_ptr(position)) {
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
        context->pv_length[ply] = 0;
        return native_search_evaluate_leaf_ptr(context, position, position->turn, ply);
    }

    uint64_t local_keys[64];
    uint64_t *keys = NULL;
    if (move_count > 1U) {
        keys = v3b_order_keys_buf(context, move_count, local_keys);
        if (MAKHOS_UNLIKELY(keys == NULL)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        uint32_t kings_mask = position->kings;
        for (uint32_t i = 0U; i < move_count; ++i) {
            const Move *m = &moves[i];
            int king_captures = 0;
            for (uint8_t c = 0; c < m->capture_count; ++c) {
                if ((kings_mask & bit_at(m->captured[c])) != 0U) {
                    ++king_captures;
                }
            }
            int32_t w = 1000000 + (int32_t)m->capture_count * 10000 + king_captures * 100;
            keys[i] = v3b_pack_order_key(w, i);
        }
    }

    int best_score = -MAKHOS_SEARCH_INFINITY;
    context->pv_length[ply] = 0;
    for (uint32_t index = 0U; index < move_count; ++index) {
        uint32_t mi = (move_count > 1U)
            ? v3b_pick_best_move_idx(keys, index, move_count)
            : 0U;
        Move *move = &moves[mi];
        context->line[ply + 1] = move->next;
        if (!native_search_prepare_child(context, move->next, ply + 1)) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        int score;
#if MAKHOS_QSEARCH_PVS
        if (index == 0U) {
            score = -native_quiescence_ptr(context, &move->next, -beta, -alpha, ply + 1);
        } else {
            score = -native_quiescence_ptr(context, &move->next, -alpha - 1, -alpha, ply + 1);
            if (!context->stopped && score > alpha && score < beta) {
                score = -native_quiescence_ptr(context, &move->next, -beta, -alpha, ply + 1);
            }
        }
#else
        score = -native_quiescence_ptr(context, &move->next, -beta, -alpha, ply + 1);
#endif
        if (context->repetition_dependent[ply + 1]) {
            context->repetition_dependent[ply] = 1;
        }
        if (context->stopped) {
            context->move_arena_top = saved_arena_top;
            return 0;
        }
        if (score > best_score) {
            best_score = score;
            store_native_pv_move(&context->pv[ply][0], move);
            uint8_t child_length = context->pv_length[ply + 1];
            if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
            }
            if (child_length > 0) {
                memcpy(
                    &context->pv[ply][1],
                    &context->pv[ply + 1][0],
                    (size_t)child_length * sizeof(NativePVMove)
                );
            }
            context->pv_length[ply] = (uint8_t)(child_length + 1);
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            break;
        }
    }
    context->move_arena_top = saved_arena_top;
    return best_score;
}

static int native_quiescence(
    NativeSearchContext *context,
    Position position,
    int alpha,
    int beta,
    int ply
) {
    return native_quiescence_ptr(context, &position, alpha, beta, ply);
}
#else
#if MAKHOS_SPEEDPACK_V3B
static int native_quiescence_ptr(
    NativeSearchContext *context,
    const Position *position,
    int alpha,
    int beta,
    int ply
) {
    return native_quiescence(context, *position, alpha, beta, ply);
}
#endif
static int native_quiescence(
    NativeSearchContext *context,
    Position position,
    int alpha,
    int beta,
    int ply
) {
    if (
        ply >= MAKHOS_SEARCH_MAX_PLY - 1 ||
        search_clock_horizon(context, position)
    ) {
#if MAKHOS_NMP_TAINT_VERIFY
        context->nmp_tainted[ply] = 0;
#endif
        return native_search_evaluate(context, position, position.turn, ply);
    }
    context->repetition_dependent[ply] = 0;
#if MAKHOS_NMP_TAINT_VERIFY
    context->nmp_tainted[ply] = 0;
#endif
    ++context->nodes;
    SEARCH_TELEMETRY_INC(context, qnodes);
    if (search_time_expired(context)) return 0;
    if (
        context->repetition_limit > 0 &&
        search_repetition_count(
            context,
            position,
            ply
#if MAKHOS_REPETITION_CENSUS
            ,
            true
#endif
        ) >= context->repetition_limit
    ) {
        context->repetition_dependent[ply] = 1;
        context->pv_length[ply] = 0;
        return 0;
    }
    if (search_rules_draw(context, position)) {
        context->pv_length[ply] = 0;
        return 0;
    }
#if MAKHOS_SEARCH_TB_DRAW
    {
        int tb_score;
        if (search_tablebase_draw(context, position, ply, &tb_score)) {
            context->pv_length[ply] = 0;
            return tb_score;
        }
    }
#endif
#if MAKHOS_QSEARCH_CAPTURE_ONLY && MAKHOS_QSEARCH_FAST_CAPTURE_EXISTS && MAKHOS_EARLY_TT_CUTOFF
    /* Most qnodes have no mandatory capture.  Prove that cheaply before
     * allocating or filling a full MoveList; if a capture exists, keep the
     * authoritative qsearch generator and ordering path unchanged. */
#if MAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY && MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY
#if MAKHOS_FAST_SEARCH_MOVEGEN
    if (!fast_has_capture_bitboard(position)) {
#else
    if (!qsearch_has_capture_fast_man_geometry(position)) {
#endif
#else
    if (!native_has_capture(position)) {
#endif
        if (!native_has_quiet_move(position)) {
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
        context->pv_length[ply] = 0;
        return native_search_evaluate(context, position, position.turn, ply);
    }
#endif
    MoveList *moves;
#if MAKHOS_QSEARCH_CAPTURE_ONLY
    if (context->workspace[ply] == NULL) {
        context->workspace[ply] = malloc(sizeof(*context->workspace[ply]));
        if (context->workspace[ply] == NULL) {
            context->allocation_failed = true;
            context->stopped = true;
            return 0;
        }
        ++context->workspace_count;
    }
    if (!generate_capture_moves(position, context->workspace[ply])) {
        context->allocation_failed = true;
        context->stopped = true;
        return 0;
    }
    SEARCH_TELEMETRY_INC(context, movegen_calls);
    SEARCH_TELEMETRY_ADD(
        context, moves_generated, context->workspace[ply]->count
    );
    moves = context->workspace[ply];
#else
    if (!generate_search_moves(context, position, ply, &moves)) {
        return 0;
    }
#endif
    if (moves->count == 0) {
#if MAKHOS_QSEARCH_CAPTURE_ONLY
#if MAKHOS_EARLY_TT_CUTOFF
        if (!native_has_quiet_move(position)) {
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
#else
        if (!generate_search_moves(context, position, ply, &moves)) {
            return 0;
        }
        if (moves->count == 0) {
            context->pv_length[ply] = 0;
            return -MAKHOS_SEARCH_MATE + ply;
        }
#endif
#endif
        context->pv_length[ply] = 0;
#if MAKHOS_QSEARCH_CAPTURE_ONLY
        return native_search_evaluate(context, position, position.turn, ply);
#else
        return -MAKHOS_SEARCH_MATE + ply;
#endif
    }
#if MAKHOS_QSEARCH_TT_CENSUS
    /* Only capture qnodes are candidates for a qsearch TT.  A quiet qnode is
     * already a static leaf, and recording it would measure irrelevant work.
     * The repetition-disabled guard keeps the census semantics independent of
     * the prior game history; project-rule searches require a history-aware
     * key and are intentionally excluded from this experiment. */
    if (
        context->repetition_limit == 0 &&
        moves->moves[0].capture_count != 0
    ) {
        record_qtt_census(context, position);
    }
#endif
#if !MAKHOS_QSEARCH_CAPTURE_ONLY
    if (moves->moves[0].capture_count == 0) {
        context->pv_length[ply] = 0;
        return native_search_evaluate(context, position, position.turn, ply);
    }
#endif

#if MAKHOS_QSEARCH_SINGLE_MOVE_FASTPATH
    if (moves->count > 1) {
        order_search_moves(
            context,
            position,
            moves->moves,
            moves->count,
            NULL,
            ply
        );
    }
#else
    order_search_moves(
        context,
        position,
        moves->moves,
        moves->count,
        NULL,
        ply
    );
#endif
    int best_score = -MAKHOS_SEARCH_INFINITY;
    context->pv_length[ply] = 0;
    for (uint32_t index = 0; index < moves->count; ++index) {
        Move *move = &moves->moves[index];
        context->line[ply + 1] = move->next;
        if (!native_search_prepare_child(context, move->next, ply + 1)) {
            return 0;
        }
        int score;
#if MAKHOS_QSEARCH_PVS
        if (index == 0) {
            score = -native_quiescence(
                context, move->next, -beta, -alpha, ply + 1
            );
        } else {
            score = -native_quiescence(
                context, move->next, -alpha - 1, -alpha, ply + 1
            );
            /* A null-window fail-high that also reaches beta is already a
             * valid cutoff.  Re-search only a possible new principal line. */
            if (!context->stopped && score > alpha && score < beta) {
                SEARCH_TELEMETRY_INC(context, pvs_researches);
                score = -native_quiescence(
                    context, move->next, -beta, -alpha, ply + 1
                );
            }
        }
#else
        score = -native_quiescence(
            context, move->next, -beta, -alpha, ply + 1
        );
#endif
        if (context->repetition_dependent[ply + 1]) {
            context->repetition_dependent[ply] = 1;
        }
        if (context->stopped) {
            return 0;
        }
        if (score > best_score) {
            best_score = score;
            store_native_pv_move(&context->pv[ply][0], move);
            uint8_t child_length = context->pv_length[ply + 1];
            if (child_length > MAKHOS_SEARCH_MAX_PLY - ply - 1) {
                child_length = (uint8_t)(MAKHOS_SEARCH_MAX_PLY - ply - 1);
            }
            if (child_length > 0) {
                memcpy(
                    &context->pv[ply][1],
                    &context->pv[ply + 1][0],
                    (size_t)child_length * sizeof(NativePVMove)
                );
            }
            context->pv_length[ply] = (uint8_t)(child_length + 1);
        }
        if (score > alpha) alpha = score;
        if (alpha >= beta) {
            SEARCH_TELEMETRY_INC(context, q_beta_cutoffs);
            break;
        }
    }
    return best_score;
}
#endif

static uint32_t search_elapsed_ms(const NativeSearchContext *context) {
    double elapsed = search_now_seconds() - context->start;
    if (elapsed <= 0) return 0;
    double milliseconds = elapsed * 1000.0;
    return milliseconds >= (double)UINT32_MAX
        ? UINT32_MAX
        : (uint32_t)(milliseconds + 0.5);
}

#if MAKHOS_NATIVE_LAZY_SMP
static bool allocate_native_search_entries(
    NativeSearchContext *context,
    size_t tt_count
) {
#else
static bool allocate_native_search(
    NativeSearchContext *context,
    int hash_power
) {
#endif
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    if (native_nnue_model == NULL || !MAKHOS_NNUE_HOST_READY()) return false;
#endif
    memset(context, 0, sizeof(*context));
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    native_nnue_initialize_stack(context);
#endif
#if MAKHOS_NATIVE_LAZY_SMP
#if MAKHOS_TT_CLUSTER16
    tt_count &= ~(size_t)3U;
    if (tt_count < 4U) tt_count = 4U;
#endif
    context->tt_count = tt_count;
    context->tt_power_of_two = (tt_count & (tt_count - 1)) == 0;
#else
    context->tt_count = (size_t)1 << hash_power;
#endif
#if MAKHOS_SHARED_TT
#if MAKHOS_SPEEDPACK_V3
    NativeSharedTT *shared = makhos_aligned_calloc64(1, sizeof(*shared));
#else
    NativeSharedTT *shared = calloc(1, sizeof(*shared));
#endif
    if (shared == NULL) {
        memset(context, 0, sizeof(*context));
        return false;
    }
#if MAKHOS_SPEEDPACK_V3
    shared->entries = alloc_tt_large_or_aligned64(
        context->tt_count, sizeof(*shared->entries), &shared->large_pages
    );
#elif MAKHOS_TT_CLUSTER16
    shared->entries = alloc_tt_aligned64(context->tt_count, sizeof(*shared->entries));
#else
    shared->entries = calloc(context->tt_count, sizeof(*shared->entries));
#endif
    if (shared->entries == NULL) {
#if MAKHOS_SPEEDPACK_V3
        makhos_aligned_free64(shared);
#else
        free(shared);
#endif
        memset(context, 0, sizeof(*context));
        return false;
    }
    shared->count = context->tt_count;
    atomic_init(&shared->references, 1);
#if MAKHOS_LOCKED_SHARED_TT
    atomic_init(&shared->generation, 1);
    for (size_t index = 0; index < MAKHOS_SHARED_TT_LOCKS; ++index) {
        atomic_flag_clear(&shared->locks[index].flag);
    }
    context->tt_requires_lock = false;
#endif
    context->shared_tt = shared;
    context->owns_shared_tt = true;
    context->tt = shared->entries;
#else
#if MAKHOS_SPEEDPACK_V3
    context->tt = alloc_tt_large_or_aligned64(
        context->tt_count, sizeof(*context->tt), &context->tt_is_large_pages
    );
#else
    context->tt = calloc(context->tt_count, sizeof(*context->tt));
#endif
    if (context->tt == NULL) {
        memset(context, 0, sizeof(*context));
        return false;
    }
#endif
#if MAKHOS_QSEARCH_TT_CENSUS
    context->qtt_census_count = context->tt_count >> 4;
    if (context->qtt_census_count < 256) {
        context->qtt_census_count = 256;
    }
    context->qtt_census = calloc(
        context->qtt_census_count,
        sizeof(*context->qtt_census)
    );
    if (context->qtt_census == NULL) {
        free(context->tt);
        memset(context, 0, sizeof(*context));
        return false;
    }
#endif
    context->generation = 1;
    return true;
}

#if MAKHOS_NATIVE_LAZY_SMP
static bool allocate_native_search(
    NativeSearchContext *context,
    int hash_power
) {
    return allocate_native_search_entries(context, (size_t)1 << hash_power);
}
#endif

#if MAKHOS_SHARED_TT
static bool allocate_native_search_shared(
    NativeSearchContext *context,
    NativeSearchContext *owner
) {
    if (owner == NULL || owner->shared_tt == NULL) return false;
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    if (native_nnue_model == NULL || !MAKHOS_NNUE_HOST_READY()) return false;
#endif
    memset(context, 0, sizeof(*context));
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    native_nnue_initialize_stack(context);
#endif
    context->shared_tt = owner->shared_tt;
    context->tt = context->shared_tt->entries;
    context->tt_count = context->shared_tt->count;
#if MAKHOS_NATIVE_LAZY_SMP
    context->tt_power_of_two = owner->tt_power_of_two;
#endif
    context->owns_shared_tt = false;
#if MAKHOS_LOCKED_SHARED_TT
    context->tt_requires_lock = true;
    owner->tt_requires_lock = true;
#endif
    atomic_fetch_add_explicit(
        &context->shared_tt->references,
        1,
        memory_order_relaxed
    );
    context->generation = 1;
    return true;
}
#endif

#if MAKHOS_TUNABLE
static MakhosOsOnce tunables_once = MAKHOS_OS_ONCE_INIT;
static int tune_unknown_names;

static int *tunable_slot(const char *name) {
    if (strcmp(name, "lmr_base") == 0) return &tune_lmr_base;
    if (strcmp(name, "lmr_div") == 0) return &tune_lmr_div;
    if (strcmp(name, "null_deep_reduction") == 0) return &tune_null_deep_reduction;
    if (strcmp(name, "null_deep_depth") == 0) return &tune_null_deep_depth;
    if (strcmp(name, "history_bonus") == 0) return &tune_history_bonus;
    return NULL;
}

/* Read "<this library>.tune" once per process; a missing file keeps the defaults. */
static void load_tunables_body(void) {
    char path[4096];
    size_t length = makhos_os_module_path(
        &tunables_once, path, sizeof(path) - 6U
    );
    if (length == 0U || length + 6U > sizeof(path)) return;
    memcpy(path + length, ".tune", 6);
    FILE *file = fopen(path, "r");
    if (file == NULL) return;
    char name[64];
    int value;
    while (fscanf(file, "%63s %d", name, &value) == 2) {
        int *slot = tunable_slot(name);
        if (slot == NULL) {
            ++tune_unknown_names;
        } else {
            *slot = value;
        }
    }
    fclose(file);
    if (tune_null_deep_reduction < 1) tune_null_deep_reduction = 1;
    if (tune_null_deep_depth < 3) tune_null_deep_depth = 3;
    if (tune_history_bonus < 1) tune_history_bonus = 1;
    if (tune_lmr_div < 50) tune_lmr_div = 50;
#if MAKHOS_LMR_LOG
    if (tune_lmr_base != 75 || tune_lmr_div != 225) {
        for (int depth = 0; depth < 64; ++depth) {
            for (int move = 0; move < 32; ++move) {
                double reduction = depth < 1 || move < 1 ? 0.0 :
                    tune_lmr_base / 100.0 +
                    log((double)depth) * log((double)move) / (tune_lmr_div / 100.0);
                if (reduction < 0.0) reduction = 0.0;
                if (reduction > 63.0) reduction = 63.0;
                lmr_tuned_table[depth][move] = (uint8_t)floor(reduction);
            }
        }
        lmr_tuned = true;
    }
#endif
}

MAKHOS_OS_DEFINE_ONCE_FN(load_tunables_cb, load_tunables_body)

static void ensure_tunables(void) {
    makhos_os_call_once(&tunables_once, load_tunables_cb);
}
#endif

static void prepare_native_search(
    NativeSearchContext *context,
    int no_progress_plies,
    int repetition_limit,
    int time_ms,
    const MakhosHistoryEntry *history,
    uint32_t history_count
) {
#if MAKHOS_TUNABLE
    ensure_tunables();
#endif
    context->nodes = 0;
#if MAKHOS_NNUE_SEARCH_CANDIDATE
    context->nnue_refreshes = 0U;
    context->nnue_updates = 0U;
    context->nnue_evaluations = 0U;
#endif
#if MAKHOS_SEARCH_TELEMETRY
    memset(&context->telemetry, 0, sizeof(context->telemetry));
#endif
#if MAKHOS_IIR_CENSUS
    memset(
        &context->iir_census_telemetry,
        0,
        sizeof(context->iir_census_telemetry)
    );
#endif
#if MAKHOS_REPETITION_CENSUS
    memset(
        &context->repetition_census_telemetry,
        0,
        sizeof(context->repetition_census_telemetry)
    );
#endif
#if MAKHOS_RFP_CENSUS
    memset(
        &context->rfp_census_telemetry,
        0,
        sizeof(context->rfp_census_telemetry)
    );
#endif
    context->stopped = false;
    context->allocation_failed = false;
    context->has_deadline = false;
#if MAKHOS_SPEEDPACK_V3B
    v3b_ensure_king_tables();
    context->move_arena_top = 0U;
    context->filtered_history_ready = false;
    context->filtered_history_count = 0U;
    context->has_sub_root_history = false;
    makhos_ensure_qpc_freq();
    int64_t start_ticks = search_now_ticks();
    context->start = makhos_os_monotonic_freq() > 0
        ? (double)start_ticks * makhos_os_monotonic_inv_freq()
        : search_now_seconds();
    context->deadline_ticks = 0;
#else
    context->start = search_now_seconds();
#endif
    context->no_progress_plies = (uint8_t)no_progress_plies;
    context->repetition_limit = (uint8_t)repetition_limit;
#if MAKHOS_LOCKED_SHARED_TT
    unsigned int generation = atomic_fetch_add_explicit(
        &context->shared_tt->generation,
        1,
        memory_order_relaxed
    ) + 1;
    context->generation = (uint8_t)generation;
    if (context->generation == 0) context->generation = 1;
#else
    ++context->generation;
    if (context->generation == 0) {
        context->generation = 1;
#if MAKHOS_QSEARCH_TT_CENSUS
        memset(
            context->qtt_census,
            0,
            context->qtt_census_count * sizeof(*context->qtt_census)
        );
#endif
    }
#endif
    context->initial_history = history;
    context->initial_history_count = history_count;
#if !MAKHOS_SPEEDPACK_V3B
    prepare_history_lookup(context);
#endif
    memset(context->pv_length, 0, sizeof(context->pv_length));
#if MAKHOS_CONT_HIST
    context->prev_move_to[0] = 32U;
#endif
#if MAKHOS_HIST_DECAY
    for (int s = 0; s < 3; ++s) {
        for (int a = 0; a < 32; ++a) {
            for (int b = 0; b < 32; ++b) {
                context->history[s][a][b] /= 2;
            }
        }
    }
#if MAKHOS_CONT_HIST
    for (int s = 0; s < 2; ++s) {
        for (int p = 0; p < 32; ++p) {
            for (int k = 0; k < 2; ++k) {
                for (int t = 0; t < 32; ++t) {
                    context->cont_hist[s][p][k][t] = (int16_t)(context->cont_hist[s][p][k][t] / 2);
                }
            }
        }
    }
#endif
#endif
    if (time_ms > 0) {
        context->has_deadline = true;
        context->deadline = context->start + (double)time_ms / 1000.0;
#if MAKHOS_SPEEDPACK_V3B
        context->deadline_ticks = search_deadline_ticks_from_now(start_ticks, time_ms);
#endif
    }
#if MAKHOS_SMART_TIME
    if (context->pending_soft_time_ms > 0 && time_ms > 0) {
        int capped = context->pending_soft_time_ms < time_ms
            ? context->pending_soft_time_ms
            : time_ms;
        context->soft_time_sec = (double)capped / 1000.0;
    } else {
        context->soft_time_sec = 0.0;
    }
    context->pending_soft_time_ms = 0;
#endif
}

static bool initialize_native_search(
    NativeSearchContext *context,
    int hash_power,
    int no_progress_plies,
    int repetition_limit,
    int time_ms,
    const MakhosHistoryEntry *history,
    uint32_t history_count
) {
    if (!allocate_native_search(context, hash_power)) return false;
    prepare_native_search(
        context,
        no_progress_plies,
        repetition_limit,
        time_ms,
        history,
        history_count
    );
    return true;
}

static void destroy_native_search(NativeSearchContext *context) {
#if MAKHOS_SHARED_TT
    NativeSharedTT *shared = context->shared_tt;
    if (
        shared != NULL &&
        atomic_fetch_sub_explicit(
            &shared->references,
            1,
            memory_order_acq_rel
        ) == 1
    ) {
#if MAKHOS_SPEEDPACK_V3
        free_tt_large_or_aligned64(shared->entries, shared->large_pages);
        makhos_aligned_free64(shared);
#else
#if MAKHOS_TT_CLUSTER16
        free_tt_aligned64(shared->entries);
#else
        free(shared->entries);
#endif
        free(shared);
#endif
    }
#else
#if MAKHOS_SPEEDPACK_V3
    free_tt_large_or_aligned64(context->tt, context->tt_is_large_pages);
    context->tt_is_large_pages = false;
#else
    free(context->tt);
#endif
#endif
#if MAKHOS_QSEARCH_TT_CENSUS
    free(context->qtt_census);
    context->qtt_census = NULL;
    context->qtt_census_count = 0;
#endif
    free(context->history_lookup);
#if MAKHOS_ITERATIVE_SESSION
    free(context->session_history);
    context->session_history = NULL;
    context->session_history_count = 0;
    context->session_history_capacity = 0;
    context->session_active = false;
#endif
    for (size_t ply = 0; ply < MAKHOS_SEARCH_MAX_PLY; ++ply) {
        free(context->workspace[ply]);
        context->workspace[ply] = NULL;
    }
#if MAKHOS_SPEEDPACK_V3B
    makhos_aligned_free64(context->move_arena);
    context->move_arena = NULL;
    context->move_arena_top = 0U;
    free(context->order_keys_overflow);
    context->order_keys_overflow = NULL;
    free(context->filtered_history);
    context->filtered_history = NULL;
    context->filtered_history_count = 0U;
    context->filtered_history_capacity = 0U;
    context->filtered_history_ready = false;
    context->has_sub_root_history = false;
#endif
    context->tt = NULL;
#if MAKHOS_SHARED_TT
    context->shared_tt = NULL;
#endif
    context->history_lookup = NULL;
    context->history_lookup_capacity = 0;
    context->history_lookup_ready = false;
    context->workspace_count = 0;
}

static int validate_native_search_inputs(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int max_depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result,
    Position *root
) {
    uint32_t all = red | black;
    if (
        result == NULL || root == NULL ||
        (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) ||
        reversible_plies < 0 || reversible_plies > 255 ||
        max_depth < 1 || max_depth >= MAKHOS_SEARCH_MAX_PLY - 1 ||
        time_ms < 0 || time_ms > 3600000 ||
        no_progress_plies < 1 || no_progress_plies > 255 ||
        (repetition_limit != 0 &&
         (repetition_limit < 2 || repetition_limit > 20)) ||
        (history_count > 0 && history == NULL)
    ) {
        return 1;
    }
    for (uint32_t index = 0; index < history_count; ++index) {
        uint32_t history_all = history[index].red | history[index].black;
        if (
            (history[index].red & history[index].black) != 0 ||
            (history[index].kings & ~history_all) != 0 ||
            (history[index].turn != RED && history[index].turn != BLACK) ||
            history[index].count == 0
        ) {
            return 1;
        }
    }
    root->red = red;
    root->black = black;
    root->kings = kings;
    root->turn = (uint8_t)turn;
    root->reversible_plies = (uint8_t)reversible_plies;
    if (no_progress_plies == MAKHOS_NO_PROGRESS_OFF) {
        /* No clock: the root clock does not exist. */
        root->reversible_plies = 0;
    }
    if (root->reversible_plies >= no_progress_plies) return 4;
    memset(result, 0, sizeof(*result));
    return 0;
}

#if MAKHOS_NATIVE_ROOT_PVS_SMP
static MAKHOS_OS_THREAD_RET run_native_root_pvs_worker(void *argument) {
    NativeRootPvsWorker *worker = argument;
    NativeRootPvsHandle *handle = worker->owner;
    NativeSearchContext *context = &handle->helpers[worker->index];
    for (;;) {
        if (!makhos_os_event_wait(&handle->start_events[worker->index])) {
            ++worker->failures;
            MAKHOS_OS_THREAD_RETURN_ZERO;
        }
        if (atomic_load_explicit(&handle->shutdown, memory_order_acquire)) {
            MAKHOS_OS_THREAD_RETURN_ZERO;
        }

        uint32_t stride = handle->active_helpers;
        for (
            uint32_t move_index = worker->index + 1;
            move_index < handle->task_move_count;
            move_index += stride
        ) {
            if (atomic_load_explicit(
                &handle->control.stop,
                memory_order_acquire
            )) {
                break;
            }
            Move *move = &handle->task_moves[move_index];
            context->stopped = false;
            context->line[0] = handle->task_root;
#if MAKHOS_SPEEDPACK_V3B
            prepare_root_history_filter(context, &handle->task_root);
#endif
            context->line[1] = move->next;
#if MAKHOS_NNUE_SEARCH_CANDIDATE
            if (
                !native_nnue_refresh_root(context, handle->task_root) ||
                !native_search_prepare_child(context, move->next, 1)
            ) {
                ++worker->failures;
                atomic_store_explicit(
                    &handle->task_states[move_index],
                    3,
                    memory_order_release
                );
                break;
            }
#endif
            atomic_store_explicit(
                &handle->task_states[move_index],
                1,
                memory_order_release
            );
            ++worker->tasks_started;
#if MAKHOS_CONT_HIST
            context->prev_move_to[1] = (uint8_t)move->path[move->path_len - 1];
#endif
            int score = -native_negamax(
                context,
                move->next,
                handle->task_depth - 1,
                -handle->task_alpha - 1,
                -handle->task_alpha,
                1,
                true
#if MAKHOS_CUT_NODE_LMR
                ,
                true
#endif
            );
            if (context->allocation_failed) {
                ++worker->failures;
                atomic_store_explicit(
                    &handle->task_states[move_index],
                    3,
                    memory_order_release
                );
                break;
            }
            if (context->stopped) {
                ++worker->tasks_aborted;
                atomic_store_explicit(
                    &handle->task_states[move_index],
                    3,
                    memory_order_release
                );
                break;
            }
            handle->task_scores[move_index] = score;
            atomic_store_explicit(
                &handle->task_states[move_index],
                2,
                memory_order_release
            );
            ++worker->tasks_completed;
            if (score > handle->task_alpha) ++worker->fail_highs;
        }
        if (!makhos_os_event_set(&handle->done_events[worker->index])) {
            ++worker->failures;
            MAKHOS_OS_THREAD_RETURN_ZERO;
        }
    }
}

static bool begin_native_root_pvs_shadow_iteration(
    NativeRootPvsHandle *handle,
    Position root,
    const MoveList *root_moves,
    int depth,
    int alpha
) {
    if (
        handle == NULL || handle->helper_count == 0 ||
        root_moves->count <= 1
    ) {
        return false;
    }
    uint32_t active = root_moves->count - 1;
    if (active > handle->helper_count) active = handle->helper_count;
    handle->task_root = root;
    handle->task_move_count = root_moves->count;
    memcpy(
        handle->task_moves,
        root_moves->moves,
        (size_t)root_moves->count * sizeof(*handle->task_moves)
    );
    handle->task_depth = depth;
    handle->task_alpha = alpha;
    handle->active_helpers = active;
    for (uint32_t index = 0; index < root_moves->count; ++index) {
        atomic_store_explicit(
            &handle->task_states[index],
            0,
            memory_order_relaxed
        );
        handle->task_scores[index] = 0;
    }
    if (active > handle->stats.active_helpers) {
        handle->stats.active_helpers = active;
    }
    atomic_store_explicit(&handle->control.stop, false, memory_order_release);
    for (uint32_t index = 0; index < active; ++index) {
        handle->helpers[index].stopped = false;
    }
    uint32_t started = 0;
    for (; started < active; ++started) {
        if (!makhos_os_event_set(&handle->start_events[started])) break;
    }
    if (started != active) {
        ++handle->stats.worker_failures;
        atomic_store_explicit(&handle->control.stop, true, memory_order_release);
        for (uint32_t index = 0; index < started; ++index) {
            (void)makhos_os_event_wait(&handle->done_events[index]);
        }
        handle->active_helpers = 0;
        return false;
    }
    ++handle->stats.shadow_iterations;
    return true;
}

static void record_native_root_pvs_shadow_readiness(
    NativeRootPvsHandle *handle,
    uint32_t move_index,
    int current_alpha
) {
    if (
        handle == NULL || move_index >= handle->task_move_count ||
        atomic_load_explicit(
            &handle->task_states[move_index],
            memory_order_acquire
        ) != 2
    ) {
        return;
    }
    ++handle->stats.scout_ready_before_main;
    int scout_score = handle->task_scores[move_index];
    if (scout_score > handle->task_alpha) {
        ++handle->stats.scout_ready_fail_highs;
    }
    if (scout_score > current_alpha) {
        ++handle->stats.scout_ready_above_current_alpha;
    }
}

static void finish_native_root_pvs_shadow_iteration(
    NativeRootPvsHandle *handle
) {
    if (handle == NULL || handle->active_helpers == 0) return;
    double wait_start = search_now_seconds();
    atomic_store_explicit(&handle->control.stop, true, memory_order_release);
    for (uint32_t index = 0; index < handle->active_helpers; ++index) {
        if (!makhos_os_event_wait(&handle->done_events[index])) {
            ++handle->stats.worker_failures;
        }
    }
    double waited = search_now_seconds() - wait_start;
    if (waited > 0.0) {
        handle->stats.main_wait_us += (uint64_t)(waited * 1000000.0);
    }
    handle->active_helpers = 0;
}
#endif

#if MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH
/* Stockfish's classic helper schedule: helper i skips the iterations where
 * (depth + phase) / size is odd, so helpers spread over the next depths
 * instead of repeating the leader's.  Worker zero searches every depth. */
static const uint8_t lazy_smp_skip_size[20] = {
    1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4
};
static const uint8_t lazy_smp_skip_phase[20] = {
    0, 1, 0, 1, 2, 3, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 6, 7
};

static bool lazy_smp_helper_skips_depth(uint32_t worker_index, int depth) {
    if (worker_index == 0) return false;
    uint32_t slot = (worker_index - 1) % 20;
    return
        ((depth + lazy_smp_skip_phase[slot]) / lazy_smp_skip_size[slot]) % 2
        != 0;
}
#endif

#if MAKHOS_NMP_TAINT_VERIFY
static int verify_root_tainted_draw(
    NativeSearchContext *context,
    Position root,
    uint64_t root_key,
    const Move *move,
    int depth,
    int score
) {
    if (context->stopped) return score;
#if MAKHOS_NMP_TAINT_SMP_ONLY && MAKHOS_NATIVE_LAZY_SMP
    if (context->lazy_smp_control == NULL) return score;
#endif
    uint32_t root_pieces = (uint32_t)native_count_bits(occupied(root));
    if (
        depth < MAKHOS_NMP_TAINT_MIN_DEPTH ||
        root_pieces < MAKHOS_NMP_TAINT_MIN_PIECES ||
        score < -MAKHOS_TAINT_DRAW_BAND ||
        score > MAKHOS_TAINT_DRAW_BAND
    ) {
        return score;
    }
    int vdepth = depth - MAKHOS_NMP_TAINT_REDUCE;
    if (vdepth < 14) vdepth = 14;
    if (vdepth > MAKHOS_NMP_TAINT_MAX_VDEPTH) vdepth = MAKHOS_NMP_TAINT_MAX_VDEPTH;
    if (vdepth > depth - 1) vdepth = depth - 1;

    uint64_t move_tag = root_key ^
        ((uint64_t)encode_tt16_move(move) * UINT64_C(0x9E3779B97F4A7C15));
    uint64_t tag_hi = move_tag & UINT64_C(0xFFFFFFFFFFFF0000);
    size_t slot = (size_t)((move_tag ^ (move_tag >> 16) ^ (move_tag >> 32)) &
        (MAKHOS_ROOT_VERIFY_SLOTS - 1U));
    NativeSharedTT *shared = context->shared_tt;
    if (shared != NULL) {
#if MAKHOS_SPEEDPACK_V3
        uint64_t v = atomic_load_explicit(&shared->root_verify[slot].val, memory_order_acquire);
        uint64_t k = atomic_load_explicit(&shared->root_verify[slot].key, memory_order_relaxed);
#else
        uint64_t v = atomic_load_explicit(&shared->root_verify_val[slot], memory_order_acquire);
        uint64_t k = atomic_load_explicit(&shared->root_verify_key[slot], memory_order_relaxed);
#endif
        if ((k ^ v) == move_tag) {
            int cached_d = (int)(v & 0xFFFFU);
            int cached_sc = (int)((uint32_t)(v >> 16)) - 1000000;
            if (cached_sc <= -MAKHOS_TAINT_DRAW_BAND) {
                return (cached_sc < score) ? cached_sc : score;
            }
            if (cached_sc >= 0 && vdepth <= cached_d + MAKHOS_NMP_TAINT_COOLDOWN - 1) {
                return score;
            }
        }
    }
    if (context->nmp_tainted[1] == 0) {
        return score;
    }
    uint64_t claim_tok = tag_hi | (uint64_t)((uint16_t)vdepth);
    if (shared != NULL) {
#if MAKHOS_SPEEDPACK_V3
        uint64_t prev = atomic_load_explicit(&shared->root_verify[slot].claim, memory_order_relaxed);
        if ((prev & UINT64_C(0xFFFFFFFFFFFF0000)) == tag_hi && (int)(prev & 0xFFFFU) >= vdepth) {
            return score;
        }
        if (!atomic_compare_exchange_strong_explicit(
                &shared->root_verify[slot].claim, &prev, claim_tok,
                memory_order_acq_rel, memory_order_relaxed)) {
            return score;
        }
#else
        uint64_t prev = atomic_load_explicit(&shared->root_verify_claim[slot], memory_order_relaxed);
        if ((prev & UINT64_C(0xFFFFFFFFFFFF0000)) == tag_hi && (int)(prev & 0xFFFFU) >= vdepth) {
            return score;
        }
        if (!atomic_compare_exchange_strong_explicit(
                &shared->root_verify_claim[slot], &prev, claim_tok,
                memory_order_acq_rel, memory_order_relaxed)) {
            return score;
        }
#endif
    }
    int saved_min_ply = context->verify_nmp_min_ply;
    uint8_t saved_side = context->verify_nmp_side;
    bool saved_draw = context->verify_nmp_draw;
    context->verify_nmp_min_ply = MAKHOS_NMP_TAINT_LOCK_PLY;
    context->verify_nmp_side = root.turn;
    context->verify_nmp_draw = true;
    int vscore = -native_negamax(
        context,
        move->next,
        vdepth,
        0,
        1,
        1,
        true
#if MAKHOS_CUT_NODE_LMR
        ,
        true
#endif
    );
    if (!context->stopped && vscore < 0) {
        vscore = -native_negamax(
            context,
            move->next,
            vdepth,
            0,
            MAKHOS_SEARCH_INFINITY,
            1,
            true
#if MAKHOS_CUT_NODE_LMR
            ,
            false
#endif
        );
    }
    context->verify_nmp_min_ply = saved_min_ply;
    context->verify_nmp_side = saved_side;
    context->verify_nmp_draw = saved_draw;
    if (context->stopped) {
        if (shared != NULL) {
            uint64_t cur = claim_tok;
#if MAKHOS_SPEEDPACK_V3
            (void)atomic_compare_exchange_strong_explicit(
                &shared->root_verify[slot].claim, &cur, UINT64_C(0),
                memory_order_release, memory_order_relaxed);
#else
            (void)atomic_compare_exchange_strong_explicit(
                &shared->root_verify_claim[slot], &cur, UINT64_C(0),
                memory_order_release, memory_order_relaxed);
#endif
        }
        return score;
    }
    if (shared != NULL) {
        int clamped_sc = vscore < -900000 ? -900000 : (vscore > 900000 ? 900000 : vscore);
        uint64_t val = ((uint64_t)(uint32_t)(clamped_sc + 1000000) << 16) |
            (uint64_t)((uint16_t)vdepth);
#if MAKHOS_SPEEDPACK_V3
        atomic_store_explicit(&shared->root_verify[slot].key, move_tag ^ val, memory_order_relaxed);
        atomic_store_explicit(&shared->root_verify[slot].val, val, memory_order_release);
#else
        atomic_store_explicit(&shared->root_verify_key[slot], move_tag ^ val, memory_order_relaxed);
        atomic_store_explicit(&shared->root_verify_val[slot], val, memory_order_release);
#endif
    }
    return (vscore < score) ? vscore : score;
}
#endif

static int execute_native_search_impl(
    NativeSearchContext *context,
    Position root,
    int start_depth,
    int max_depth,
    uint32_t lazy_worker_index,
#if MAKHOS_NATIVE_ROOT_PVS_SMP
    NativeRootPvsHandle *root_pvs,
#endif
    MakhosSearchResult *result
) {
    context->line[0] = root;
#if MAKHOS_SPEEDPACK_V3B
    prepare_root_history_filter(context, &root);
#endif
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
    context->nmp_min_ply = 0;
    context->nmp_side = 0;
#endif
#if MAKHOS_NMP_TAINT_VERIFY
    context->verify_nmp_min_ply = 0;
    context->verify_nmp_side = 0;
    context->verify_nmp_draw = false;
#endif
    if (!native_search_refresh_root(context, root)) return 2;
    MoveList *root_moves;
    if (!generate_search_moves(context, root, 0, &root_moves)) {
        return 2;
    }
    if (root_moves->count == 0) return 4;

    Move completed_move = root_moves->moves[0];
    context->line[1] = completed_move.next;
    if (!native_search_prepare_child(context, completed_move.next, 1)) return 2;
    int completed_score = -native_search_evaluate(
        context,
        completed_move.next,
        completed_move.next.turn,
        1
    );
    NativePVMove completed_pv[MAKHOS_SEARCH_MAX_PLY];
    store_native_pv_move(&completed_pv[0], &completed_move);
    uint8_t completed_pv_length = 1;
    uint32_t completed_depth = 0;
    Move previous_best;
    memset(&previous_best, 0, sizeof(previous_best));
    bool has_previous_best = false;
#if MAKHOS_SMART_TIME
    double best_frac_ema = 0.70;
    double instability = 0.0;
    int prev_completed_score = 0;
    bool has_prev_score = false;
#endif
    uint64_t root_key = SEARCH_KEY_FOR(search_clock_off(context), root);
    if (
        start_depth > 1 &&
        context->has_cached_root_best &&
        context->cached_root_key == root_key
    ) {
        previous_best = context->cached_root_best;
        completed_move = previous_best;
        has_previous_best = true;
    }

    for (int depth = start_depth; depth <= max_depth; ++depth) {
#if MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH
        if (lazy_smp_helper_skips_depth(lazy_worker_index, depth)) continue;
#endif
#if MAKHOS_NATIVE_ROOT_PVS_SMP
        bool shadow_started = false;
        if (root_pvs != NULL) root_pvs->stats.attempted_depth = (uint32_t)depth;
#endif
        order_search_moves(
            context,
            root,
            root_moves->moves,
            root_moves->count,
            has_previous_best ? &previous_best : NULL,
            0
        );
#if MAKHOS_NATIVE_LAZY_SMP && MAKHOS_NATIVE_LAZY_SMP_ROOT_ROTATION
        /* Worker zero retains the ordinary root order.  Helpers use a small,
         * deterministic rotation only at the root to diversify TT discovery
         * without sharing mutable history, PV, or move lists. */
        if (lazy_worker_index != 0 && root_moves->count > 1) {
            uint32_t rotation = lazy_worker_index % root_moves->count;
            while (rotation-- > 0) {
                Move first = root_moves->moves[0];
                memmove(
                    &root_moves->moves[0],
                    &root_moves->moves[1],
                    (size_t)(root_moves->count - 1) * sizeof(root_moves->moves[0])
                );
                root_moves->moves[root_moves->count - 1] = first;
            }
        }
#elif !MAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH
        (void)lazy_worker_index;
#endif

        int alpha = -MAKHOS_SEARCH_INFINITY;
        int iteration_score = -MAKHOS_SEARCH_INFINITY;
        Move iteration_move = root_moves->moves[0];
        NativePVMove iteration_pv[MAKHOS_SEARCH_MAX_PLY];
        uint8_t iteration_pv_length = 0;
#if MAKHOS_SMART_TIME
        uint64_t iter_start_nodes = context->nodes;
        uint64_t iter_best_nodes = 0;
#if MAKHOS_SMART_TIME_V2
        double iter_start_sec = (lazy_worker_index == 0 && context->soft_time_sec > 0.0)
            ? search_now_seconds()
            : 0.0;
#endif
#endif
        for (uint32_t index = 0; index < root_moves->count; ++index) {
#if MAKHOS_NATIVE_ROOT_PVS_SMP
            if (shadow_started && index > 0) {
                record_native_root_pvs_shadow_readiness(root_pvs, index, alpha);
            }
#endif
            Move *move = &root_moves->moves[index];
            context->line[1] = move->next;
#if MAKHOS_CONT_HIST
            context->prev_move_to[1] = (uint8_t)move->path[move->path_len - 1];
#endif
            if (!native_search_prepare_child(context, move->next, 1)) return 2;
#if MAKHOS_SMART_TIME
            uint64_t move_start_nodes = context->nodes;
#endif
            int score;
            if (index == 0) {
                score = -native_negamax(
                    context,
                    move->next,
                    depth - 1,
                    -MAKHOS_SEARCH_INFINITY,
                    -alpha,
                    1,
                    true
#if MAKHOS_CUT_NODE_LMR
                    ,
                    false
#endif
                );
            } else {
                score = -native_negamax(
                    context,
                    move->next,
                    depth - 1,
                    -alpha - 1,
                    -alpha,
                    1,
                    true
#if MAKHOS_CUT_NODE_LMR
                    ,
                    true
#endif
                );
                if (!context->stopped && score > alpha) {
                    SEARCH_TELEMETRY_INC(context, pvs_researches);
                    score = -native_negamax(
                        context,
                        move->next,
                        depth - 1,
                        -MAKHOS_SEARCH_INFINITY,
                        -alpha,
                        1,
                        true
#if MAKHOS_CUT_NODE_LMR
                        ,
                        false
#endif
                    );
                }
            }
            if (context->stopped) break;
#if MAKHOS_NMP_TAINT_VERIFY
            if (index == 0 || score > alpha) {
                score = verify_root_tainted_draw(context, root, root_key, move, depth, score);
                if (context->stopped) break;
            }
#endif
#if MAKHOS_NATIVE_ROOT_PVS_SMP
            if (index == 0 && root_pvs != NULL) {
                shadow_started = begin_native_root_pvs_shadow_iteration(
                    root_pvs,
                    root,
                    root_moves,
                    depth,
                    score
                );
            }
#endif
            if (score > iteration_score) {
                iteration_score = score;
                iteration_move = *move;
#if MAKHOS_SMART_TIME
                iter_best_nodes = context->nodes - move_start_nodes;
#endif
                store_native_pv_move(&iteration_pv[0], move);
                uint8_t child_length = context->pv_length[1];
                if (child_length > MAKHOS_SEARCH_MAX_PLY - 1) {
                    child_length = MAKHOS_SEARCH_MAX_PLY - 1;
                }
                if (child_length > 0) {
                    memcpy(
                        &iteration_pv[1],
                        &context->pv[1][0],
                        (size_t)child_length * sizeof(NativePVMove)
                    );
                }
                iteration_pv_length = (uint8_t)(child_length + 1);
            }
            if (score > alpha) alpha = score;
        }
#if MAKHOS_NATIVE_ROOT_PVS_SMP
        if (shadow_started) finish_native_root_pvs_shadow_iteration(root_pvs);
#endif
        if (context->stopped) break;

        completed_move = iteration_move;
        completed_score = iteration_score;
        completed_pv_length = iteration_pv_length;
        memcpy(
            completed_pv,
            iteration_pv,
            (size_t)iteration_pv_length * sizeof(NativePVMove)
        );
        completed_depth = (uint32_t)depth;
#if MAKHOS_NATIVE_ROOT_PVS_SMP
        if (root_pvs != NULL) root_pvs->stats.completed_depth = completed_depth;
#endif
#if MAKHOS_SMART_TIME
        bool best_changed = has_previous_best && !same_move(&iteration_move, &previous_best);
#endif
        previous_best = iteration_move;
        has_previous_best = true;
        context->cached_root_key = root_key;
        context->cached_root_best = iteration_move;
        context->has_cached_root_best = true;
#if MAKHOS_SMART_TIME
        if (lazy_worker_index == 0 && context->soft_time_sec > 0.0) {
            double elapsed = search_now_seconds() - context->start;
            double max_sec = context->has_deadline
                ? (context->deadline - context->start)
                : context->soft_time_sec;
            int abs_score = completed_score >= 0 ? completed_score : -completed_score;
            /* 1. Proven TB win/loss or forced mate: bank remaining clock quickly */
            if (
                depth >= 8 &&
                abs_score >= 400000 &&
#if MAKHOS_SMART_TIME_V2
                elapsed >= context->soft_time_sec * 0.08
#else
                elapsed >= context->soft_time_sec * 0.12
#endif
            ) {
                break;
            }
            /* 2. Root best-move instability & falling-eval extension */
            if (depth >= 6) {
                if (best_changed) {
                    instability = instability * 0.70 + 0.30;
                    if (instability > 0.90) instability = 0.90;
                } else {
                    instability *= 0.72;
                }
            }
            double falling = 1.0;
            if (
                has_prev_score && depth >= 6 &&
                abs_score < 300000 &&
                prev_completed_score > -300000 &&
                prev_completed_score < 300000
            ) {
                int drop = prev_completed_score - completed_score;
                if (drop > 12) {
                    falling = 1.0 + (double)(drop - 12) / 80.0;
                    if (falling > 1.75) falling = 1.75;
                }
            }
            /* 3. nodeTM: scale soft deadline by dominant root-move node share */
            uint64_t iter_nodes = context->nodes - iter_start_nodes;
            if (depth >= 8 && iter_nodes > 0) {
                double cur_frac = (double)iter_best_nodes / (double)iter_nodes;
                best_frac_ema = 0.50 * best_frac_ema + 0.50 * cur_frac;
            }
            double nodetm = depth >= 10
                ? (1.42 - 0.85 * best_frac_ema)
                : 1.0;
            if (nodetm < 0.55) nodetm = 0.55;
            if (nodetm > 1.35) nodetm = 1.35;
            double scale = nodetm * falling * (1.0 + instability);
            if (scale < 0.45) scale = 0.45;
            if (scale > 2.35) scale = 2.35;
            double eff_soft = context->soft_time_sec * scale;
            if (eff_soft > max_sec) eff_soft = max_sec;
            prev_completed_score = completed_score;
            has_prev_score = true;
#if MAKHOS_SMART_TIME_V2
            if (
                depth >= 12 && best_frac_ema > 0.90 &&
                instability < 0.05 && falling <= 1.0 &&
                elapsed >= eff_soft * 0.78
            ) {
                break;
            }
            if (depth >= 8 && iter_start_sec > 0.0) {
                double iter_elapsed = (context->start + elapsed) - iter_start_sec;
                if (iter_elapsed > 0.0 && elapsed + iter_elapsed * 0.55 >= max_sec) {
                    break;
                }
            }
#endif
            if (depth >= 6 && elapsed >= eff_soft) {
                break;
            }
        }
#endif
    }

    if (context->allocation_failed) {
        return 2;
    }

    result->score = completed_score;
    result->depth = completed_depth;
    result->nodes = context->nodes;
    result->elapsed_ms = search_elapsed_ms(context);
    result->pv_len = completed_pv_length;
    pack_move(&result->best_move, &completed_move);
    for (uint8_t index = 0; index < completed_pv_length; ++index) {
        pack_native_pv_move(&result->pv[index], &completed_pv[index]);
    }
    return 0;
}

static int execute_native_search(
    NativeSearchContext *context,
    Position root,
    int start_depth,
    int max_depth,
    uint32_t lazy_worker_index,
    MakhosSearchResult *result
) {
    return execute_native_search_impl(
        context,
        root,
        start_depth,
        max_depth,
        lazy_worker_index,
#if MAKHOS_NATIVE_ROOT_PVS_SMP
        NULL,
#endif
        result
    );
}

#if MAKHOS_NATIVE_LAZY_SMP
struct NativeLazySmpJob {
#if MAKHOS_PERSISTENT_SMP_POOL
    NativeLazySmpHandle *owner;
#endif
    NativeSearchContext *context;
    Position root;
    int max_depth;
    uint32_t worker_index;
    MakhosOsEvent *start_event;
    MakhosSearchResult result;
    int status;
};

#if MAKHOS_PERSISTENT_SMP_POOL
static MAKHOS_OS_THREAD_RET run_persistent_lazy_smp_helper(void *argument) {
    NativeLazySmpJob *job = argument;
    NativeLazySmpHandle *lazy = job->owner;
    uint64_t seen_epoch = 0U;
    for (;;) {
        makhos_os_mutex_lock(&lazy->pool_lock);
        while (lazy->pool_epoch == seen_epoch && !lazy->pool_shutdown) {
            makhos_os_cond_wait(&lazy->pool_wake_cv, &lazy->pool_lock);
        }
        if (lazy->pool_shutdown) {
            makhos_os_mutex_unlock(&lazy->pool_lock);
            MAKHOS_OS_THREAD_RETURN_ZERO;
        }
        seen_epoch = lazy->pool_epoch;
        Position root = lazy->pool_root;
        int max_depth = lazy->pool_max_depth;
        int no_progress_plies = lazy->pool_no_progress_plies;
        int repetition_limit = lazy->pool_repetition_limit;
        const MakhosHistoryEntry *history = lazy->pool_history;
        uint32_t history_count = lazy->pool_history_count;
        double common_start = lazy->pool_common_start;
        uint8_t common_gen = lazy->pool_generation;
        makhos_os_mutex_unlock(&lazy->pool_lock);

        NativeSearchContext *context = job->context;
        prepare_native_search(
            context,
            no_progress_plies,
            repetition_limit,
            0,
            history,
            history_count
        );
        context->start = common_start;
        context->has_deadline = lazy->control.has_deadline;
        context->deadline = lazy->control.deadline;
#if MAKHOS_SPEEDPACK_V3B
        context->deadline_ticks = lazy->control.deadline_ticks;
#endif
        context->lazy_smp_control = &lazy->control;
        context->lazy_worker_index = job->worker_index;
#if MAKHOS_SMART_TIME
        context->soft_time_sec = 0.0;
#endif
#if MAKHOS_LOCKLESS_TT
        context->generation = common_gen;
#else
        (void)common_gen;
#endif
        memset(&job->result, 0, sizeof(job->result));
        if (atomic_load_explicit(&lazy->control.stop, memory_order_relaxed)) {
            job->status = 0;
        } else {
            job->status = execute_native_search(
                context,
                root,
                1,
                max_depth,
                job->worker_index,
                &job->result
            );
            if (job->status == 2) {
                atomic_store_explicit(
                    &lazy->control.stop, true, memory_order_release
                );
            }
        }

        makhos_os_mutex_lock(&lazy->pool_lock);
        if (--lazy->pool_active_helpers == 0U) {
            makhos_os_cond_signal(&lazy->pool_done_cv);
        }
        makhos_os_mutex_unlock(&lazy->pool_lock);
    }
}
#else
static MAKHOS_OS_THREAD_RET run_native_lazy_smp_worker(void *argument) {
    NativeLazySmpJob *job = argument;
    for (;;) {
        int start_wait = makhos_os_event_wait_ms(job->start_event, 25U);
        if (start_wait == 1) break;
        if (start_wait == 0) {
            if (atomic_load_explicit(
                &job->context->lazy_smp_control->stop,
                memory_order_acquire
            )) {
                job->status = 0;
                MAKHOS_OS_THREAD_RETURN_ZERO;
            }
            continue;
        }
        job->status = 2;
        atomic_store_explicit(
            &job->context->lazy_smp_control->stop,
            true,
            memory_order_release
        );
        MAKHOS_OS_THREAD_RETURN_ZERO;
    }
    if (atomic_load_explicit(
        &job->context->lazy_smp_control->stop,
        memory_order_acquire
    )) {
        job->status = 0;
        MAKHOS_OS_THREAD_RETURN_ZERO;
    }
    job->status = execute_native_search(
        job->context,
        job->root,
        1,
        job->max_depth,
        job->worker_index,
        &job->result
    );
    /* Only worker zero's result is returned, so its end ends the search. */
    if (job->status == 2 || job->worker_index == 0) {
        atomic_store_explicit(
            &job->context->lazy_smp_control->stop,
            true,
            memory_order_release
        );
    }
    MAKHOS_OS_THREAD_RETURN_ZERO;
}
#endif
#endif

#if MAKHOS_ITERATIVE_SESSION
/* A session advances the ordinary iterative root loop one completed depth at a
 * time without rebuilding earlier layers.  It is candidate-only: the public
 * one-shot search path above remains the production reference. */
static bool copy_session_history(
    NativeSearchContext *context,
    const MakhosHistoryEntry *history,
    uint32_t history_count
) {
    if ((size_t)history_count > SIZE_MAX / sizeof(*context->session_history)) {
        return false;
    }
    if ((size_t)history_count > context->session_history_capacity) {
        MakhosHistoryEntry *resized = realloc(
            context->session_history,
            (size_t)history_count * sizeof(*resized)
        );
        if (resized == NULL) return false;
        context->session_history = resized;
        context->session_history_capacity = history_count;
    }
    if (history_count > 0) {
        memcpy(
            context->session_history,
            history,
            (size_t)history_count * sizeof(*history)
        );
    }
    context->session_history_count = history_count;
    return true;
}

static void write_native_session_result(
    const NativeSearchContext *context,
    MakhosSearchResult *result
) {
    result->score = context->session_completed_score;
    result->depth = context->session_completed_depth;
    result->nodes = context->nodes;
    result->elapsed_ms = search_elapsed_ms(context);
    result->pv_len = context->session_completed_pv_length;
    pack_move(&result->best_move, &context->session_completed_move);
    for (
        uint8_t index = 0;
        index < context->session_completed_pv_length;
        ++index
    ) {
        pack_native_pv_move(
            &result->pv[index],
            &context->session_completed_pv[index]
        );
    }
}

static int advance_native_search_session(
    NativeSearchContext *context,
    int max_depth,
    MakhosSearchResult *result
) {
    if (
        result == NULL || !context->session_active ||
        max_depth < 1 || max_depth >= MAKHOS_SEARCH_MAX_PLY - 1
    ) {
        return 1;
    }
    memset(result, 0, sizeof(*result));
    MoveList *root_moves = context->workspace[0];
    if (root_moves == NULL || root_moves->count == 0) return 4;
    context->line[0] = context->session_root;
    if (!native_search_refresh_root(context, context->session_root)) return 2;

    for (
        int depth = (int)context->session_completed_depth + 1;
        depth <= max_depth;
        ++depth
    ) {
        order_search_moves(
            context,
            context->session_root,
            root_moves->moves,
            root_moves->count,
            context->session_has_previous_best
                ? &context->session_previous_best
                : NULL,
            0
        );
        int alpha = -MAKHOS_SEARCH_INFINITY;
        int iteration_score = -MAKHOS_SEARCH_INFINITY;
        Move iteration_move = root_moves->moves[0];
        NativePVMove iteration_pv[MAKHOS_SEARCH_MAX_PLY];
        uint8_t iteration_pv_length = 0;
        for (uint32_t index = 0; index < root_moves->count; ++index) {
            Move *move = &root_moves->moves[index];
            context->line[1] = move->next;
#if MAKHOS_CONT_HIST
            context->prev_move_to[1] = (uint8_t)move->path[move->path_len - 1];
#endif
            if (!native_search_prepare_child(context, move->next, 1)) return 2;
            int score;
            if (index == 0) {
                score = -native_negamax(
                    context,
                    move->next,
                    depth - 1,
                    -MAKHOS_SEARCH_INFINITY,
                    -alpha,
                    1,
                    true
#if MAKHOS_CUT_NODE_LMR
                    ,
                    false
#endif
                );
            } else {
                score = -native_negamax(
                    context,
                    move->next,
                    depth - 1,
                    -alpha - 1,
                    -alpha,
                    1,
                    true
#if MAKHOS_CUT_NODE_LMR
                    ,
                    true
#endif
                );
                if (!context->stopped && score > alpha) {
                    SEARCH_TELEMETRY_INC(context, pvs_researches);
                    score = -native_negamax(
                        context,
                        move->next,
                        depth - 1,
                        -MAKHOS_SEARCH_INFINITY,
                        -alpha,
                        1,
                        true
#if MAKHOS_CUT_NODE_LMR
                        ,
                        false
#endif
                    );
                }
            }
            if (context->stopped) break;
#if MAKHOS_NMP_TAINT_VERIFY
            if (index == 0 || score > alpha) {
                score = verify_root_tainted_draw(
                    context, context->session_root, context->session_root_key, move, depth, score
                );
                if (context->stopped) break;
            }
#endif
            if (score > iteration_score) {
                iteration_score = score;
                iteration_move = *move;
                store_native_pv_move(&iteration_pv[0], move);
                uint8_t child_length = context->pv_length[1];
                if (child_length > MAKHOS_SEARCH_MAX_PLY - 1) {
                    child_length = MAKHOS_SEARCH_MAX_PLY - 1;
                }
                if (child_length > 0) {
                    memcpy(
                        &iteration_pv[1],
                        &context->pv[1][0],
                        (size_t)child_length * sizeof(NativePVMove)
                    );
                }
                iteration_pv_length = (uint8_t)(child_length + 1);
            }
            if (score > alpha) alpha = score;
        }
        if (context->stopped) break;
        context->session_completed_move = iteration_move;
        context->session_completed_score = iteration_score;
        context->session_completed_pv_length = iteration_pv_length;
        memcpy(
            context->session_completed_pv,
            iteration_pv,
            (size_t)iteration_pv_length * sizeof(NativePVMove)
        );
        context->session_completed_depth = (uint32_t)depth;
        context->session_previous_best = iteration_move;
        context->session_has_previous_best = true;
        context->cached_root_key = context->session_root_key;
        context->cached_root_best = iteration_move;
        context->has_cached_root_best = true;
    }

    if (context->allocation_failed) return 2;
    write_native_session_result(context, result);
    return 0;
}

static int begin_native_search_session(
    NativeSearchContext *context,
    Position root,
    int max_depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    if (!copy_session_history(context, history, history_count)) return 2;
    prepare_native_search(
        context,
        no_progress_plies,
        repetition_limit,
        time_ms,
        history_count > 0 ? context->session_history : NULL,
        history_count
    );
    context->session_active = false;
    context->session_root = root;
    context->session_root_key =
        SEARCH_KEY_FOR(search_clock_off(context), root);
    context->line[0] = root;
#if MAKHOS_SPEEDPACK_V3B
    prepare_root_history_filter(context, &root);
#endif
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
    context->nmp_min_ply = 0;
    context->nmp_side = 0;
#endif
#if MAKHOS_NMP_TAINT_VERIFY
    context->verify_nmp_min_ply = 0;
    context->verify_nmp_side = 0;
    context->verify_nmp_draw = false;
#endif
    if (!native_search_refresh_root(context, root)) return 2;
    MoveList *root_moves;
    if (!generate_search_moves(context, root, 0, &root_moves)) return 2;
    if (root_moves->count == 0) return 4;
    context->session_completed_move = root_moves->moves[0];
    context->line[1] = context->session_completed_move.next;
    if (!native_search_prepare_child(
            context, context->session_completed_move.next, 1)) return 2;
    context->session_completed_score = -native_search_evaluate(
        context,
        context->session_completed_move.next,
        context->session_completed_move.next.turn,
        1
    );
    store_native_pv_move(
        &context->session_completed_pv[0],
        &context->session_completed_move
    );
    context->session_completed_pv_length = 1;
    context->session_completed_depth = 0;
    memset(&context->session_previous_best, 0, sizeof(context->session_previous_best));
    context->session_has_previous_best = false;
    context->session_active = true;
    return advance_native_search_session(context, max_depth, result);
}

/* Attach after an ordinary completed iterative search on the same persistent
 * context.  That preserves its warmed TT/killer/history state and uses the
 * cached completed root move only as the next iteration's ordering hint. */
static int attach_native_search_session(
    NativeSearchContext *context,
    Position root,
    int completed_depth,
    int max_depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    if (completed_depth < 1 || completed_depth >= max_depth) return 1;
    uint64_t root_key = SEARCH_KEY_FOR(
        no_progress_plies == MAKHOS_NO_PROGRESS_OFF, root);
    bool has_cached_best =
        context->has_cached_root_best && context->cached_root_key == root_key;
    Move cached_best;
    if (has_cached_best) cached_best = context->cached_root_best;
    if (!copy_session_history(context, history, history_count)) return 2;
    prepare_native_search(
        context,
        no_progress_plies,
        repetition_limit,
        time_ms,
        history_count > 0 ? context->session_history : NULL,
        history_count
    );
    context->session_active = false;
    context->session_root = root;
    context->session_root_key = root_key;
    context->line[0] = root;
#if MAKHOS_SPEEDPACK_V3B
    prepare_root_history_filter(context, &root);
#endif
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
    context->nmp_min_ply = 0;
    context->nmp_side = 0;
#endif
#if MAKHOS_NMP_TAINT_VERIFY
    context->verify_nmp_min_ply = 0;
    context->verify_nmp_side = 0;
    context->verify_nmp_draw = false;
#endif
    if (!native_search_refresh_root(context, root)) return 2;
    MoveList *root_moves;
    if (!generate_search_moves(context, root, 0, &root_moves)) return 2;
    if (root_moves->count == 0) return 4;
    context->session_completed_move = has_cached_best
        ? cached_best
        : root_moves->moves[0];
    context->line[1] = context->session_completed_move.next;
    if (!native_search_prepare_child(
            context, context->session_completed_move.next, 1)) return 2;
    context->session_completed_score = -native_search_evaluate(
        context,
        context->session_completed_move.next,
        context->session_completed_move.next.turn,
        1
    );
    store_native_pv_move(
        &context->session_completed_pv[0],
        &context->session_completed_move
    );
    context->session_completed_pv_length = 1;
    context->session_completed_depth = (uint32_t)completed_depth;
    context->session_previous_best = context->session_completed_move;
    context->session_has_previous_best = has_cached_best;
    context->session_active = true;
    return advance_native_search_session(context, max_depth, result);
}

static void end_native_search_session(NativeSearchContext *context) {
    context->session_active = false;
    context->session_history_count = 0;
    context->initial_history = NULL;
    context->initial_history_count = 0;
    context->history_lookup_ready = false;
#if MAKHOS_SPEEDPACK_V3B
    context->filtered_history_ready = false;
    context->filtered_history_count = 0U;
    context->has_sub_root_history = false;
#endif
}
#endif

#if MAKHOS_EXPERIMENTAL_SEARCH_APIS
static int execute_native_window_search(
    NativeSearchContext *context,
    Position root,
    int depth,
    int alpha,
    int beta,
    MakhosSearchResult *result
) {
    context->line[0] = root;
#if MAKHOS_SPEEDPACK_V3B
    prepare_root_history_filter(context, &root);
#endif
#if MAKHOS_NMP_MIN_PLY_DEPTH > 0
    context->nmp_min_ply = 0;
    context->nmp_side = 0;
#endif
#if MAKHOS_NMP_TAINT_VERIFY
    context->verify_nmp_min_ply = 0;
    context->verify_nmp_side = 0;
    context->verify_nmp_draw = false;
#endif
    if (!native_search_refresh_root(context, root)) return 2;
    int score = native_negamax(context, root, depth, alpha, beta, 0, true
#if MAKHOS_CUT_NODE_LMR
        ,
        false
#endif
    );
    if (context->allocation_failed) return 2;
    if (context->stopped) return 5;

    uint8_t pv_length = context->pv_length[0];
    if (pv_length == 0) {
        MoveList *root_moves;
        if (!generate_search_moves(context, root, 0, &root_moves)) return 2;
        if (root_moves->count == 0) return 4;
        pack_move(&result->best_move, &root_moves->moves[0]);
        result->pv_len = 1;
        result->pv[0] = result->best_move;
    } else {
        result->pv_len = pv_length;
        pack_native_pv_move(&result->best_move, &context->pv[0][0]);
        for (uint8_t index = 0; index < pv_length; ++index) {
            pack_native_pv_move(&result->pv[index], &context->pv[0][index]);
        }
    }
    result->score = score;
    result->depth = (uint32_t)depth;
    result->nodes = context->nodes;
    result->elapsed_ms = search_elapsed_ms(context);
    return 0;
}
#endif

#if defined(_WIN32)
#define MAKHOS_API __declspec(dllexport)
#else
#define MAKHOS_API __attribute__((visibility("default")))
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
MAKHOS_API int makhos_search_nnue_load_model(const char *path) {
    last_error[0] = '\0';
    if (path == NULL) {
        set_error("NNUE search model path is null");
        return 1;
    }
    if (atomic_load_explicit(&native_nnue_model_published, memory_order_acquire) != NULL) {
        return 0;
    }
    makhos_os_mutex_lock(&native_nnue_model_lock);
    if (atomic_load_explicit(&native_nnue_model_published, memory_order_acquire) != NULL) {
        makhos_os_mutex_unlock(&native_nnue_model_lock);
        return 0;
    }
    uint8_t *encoded = NULL;
    size_t length = 0U;
    uint8_t digest[32];
    if (!read_file(path, &encoded, &length)) {
        makhos_os_mutex_unlock(&native_nnue_model_lock);
        return 2;
    }
    sha256_bytes(encoded, length, digest);
    free(encoded);
    if (memcmp(digest, native_nnue_binary_sha256, sizeof(digest)) != 0) {
        set_error("NNUE search model SHA-256 differs from KEEP artifact");
        makhos_os_mutex_unlock(&native_nnue_model_lock);
        return 3;
    }
    MakhosNnueIncrementalModel *loaded = makhos_nnue_incremental_load(
        path,
        native_nnue_source_model_sha256
    );
    if (loaded == NULL) {
        makhos_os_mutex_unlock(&native_nnue_model_lock);
        return 4;
    }
    if (!MAKHOS_NNUE_HOST_READY()) {
        makhos_nnue_incremental_free_model(loaded);
#if MAKHOS_SPEEDPACK_V3 || MAKHOS_NNUE_ALLOW_NON_AVX2 || defined(MAKHOS_ISA_TIER) || defined(__AVX2__)
        set_error("NNUE search candidate requires compatible host ISA");
#else
        set_error("NNUE search candidate requires AVX2");
#endif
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

MAKHOS_API int makhos_search_nnue_telemetry(
    const void *handle,
    uint64_t *refreshes,
    uint64_t *updates,
    uint64_t *evaluations
) {
    if (
        handle == NULL || refreshes == NULL || updates == NULL ||
        evaluations == NULL
    ) {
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
#elif MAKHOS_COMPACT_TT
    return 5;
#else
    return 4;
#endif
}

/* 1: this build implements the clock-off rules selected by passing
 * MAKHOS_NO_PROGRESS_OFF as no_progress_plies. A DLL without this export does
 * not, and must never be given that value. */
MAKHOS_API int makhos_search_clock_off_version(void) {
    return 1;
}

MAKHOS_API int makhos_evaluate(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int *score
) {
    uint32_t all = red | black;
    if (
        score == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) ||
        reversible_plies < 0 || reversible_plies > 255
    ) {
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
    if (
        !native_nnue_features(position, RED, red_features, &red_count) ||
        !native_nnue_features(position, BLACK, black_features, &black_count) ||
        !makhos_nnue_incremental_refresh(
            native_nnue_model,
            &accumulator,
            red_features,
            red_count,
            black_features,
            black_count
        ) ||
#if MAKHOS_NNUE_ALLOW_NON_AVX2 || (defined(MAKHOS_ISA_TIER) && (MAKHOS_ISA_TIER <= 1))
        !makhos_nnue_incremental_eval(
            native_nnue_model,
            &accumulator,
            position.turn,
            &output_sum
        )
#else
        !makhos_nnue_avx2_eval(
            native_nnue_model,
            &accumulator,
            position.turn,
            &output_sum
        )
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
MAKHOS_API int makhos_search_debug_position_key(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    uint64_t *out_key
) {
    uint32_t all = red | black;
    if (
        out_key == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) ||
        reversible_plies < 0 || reversible_plies > 255
    ) {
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
MAKHOS_API int makhos_search_debug_position_key_clock(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int clock_off,
    uint64_t *out_key
) {
    uint32_t all = red | black;
    if (
        out_key == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) ||
        reversible_plies < 0 || reversible_plies > 255
    ) {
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
MAKHOS_API int makhos_capture_exists(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int *exists
) {
    uint32_t all = red | black;
    if (
        exists == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) ||
        reversible_plies < 0 || reversible_plies > 255
    ) {
        return 1;
    }
    Position position;
    position.red = red;
    position.black = black;
    position.kings = kings;
    position.turn = (uint8_t)turn;
    position.reversible_plies = (uint8_t)reversible_plies;
#if MAKHOS_SPEEDPACK_V3B
    v3b_ensure_king_tables();
#endif
    *exists = native_has_capture(position) ? 1 : 0;
    return 0;
}

#if MAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY && MAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY
/* Test-only export for the scoped qsearch capture-existence geometry.  The
 * normal-search terminality helper remains makhos_capture_exists above. */
MAKHOS_API int makhos_qsearch_fast_capture_exists(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int *exists
) {
    uint32_t all = red | black;
    if (
        exists == NULL || (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) ||
        reversible_plies < 0 || reversible_plies > 255
    ) {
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
#endif

#if MAKHOS_QSEARCH_CAPTURE_ONLY
/* Test-only export for differential checking of the separate qsearch capture
 * generator.  The caller owns the output buffer; production search never
 * calls this entry point. */
MAKHOS_API int makhos_qsearch_capture_moves(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    Move *moves,
    uint32_t capacity,
    uint32_t *count
) {
    uint32_t all = red | black;
    if (
        count == NULL || (moves == NULL && capacity != 0) ||
        (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) ||
        reversible_plies < 0 || reversible_plies > 255
    ) {
        return 1;
    }
    Position position;
    position.red = red;
    position.black = black;
    position.kings = kings;
    position.turn = (uint8_t)turn;
    position.reversible_plies = (uint8_t)reversible_plies;

    MoveList generated;
#if MAKHOS_SPEEDPACK_V3B
    v3b_ensure_king_tables();
    if (!v3b_generate_captures_buf(&position, generated.moves, &generated.count, MAX_MOVES)) {
        return 3;
    }
#else
    if (!generate_capture_moves(position, &generated)) {
        return 3;
    }
#endif
    *count = generated.count;
    if (capacity < generated.count) {
        return 2;
    }
    if (generated.count != 0) {
        memcpy(moves, generated.moves, (size_t)generated.count * sizeof(*moves));
    }
    return 0;
}
#endif

MAKHOS_API int makhos_search(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int max_depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    int hash_power,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    Position root;
    if (hash_power < 12 || hash_power > 24) return 1;
    int status = validate_native_search_inputs(
        red,
        black,
        kings,
        turn,
        reversible_plies,
        max_depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result,
        &root
    );
    if (status != 0) return status;

#if MAKHOS_SPEEDPACK_V3
    NativeSearchContext *context = makhos_aligned_calloc64(1, sizeof(*context));
#else
    NativeSearchContext *context = calloc(1, sizeof(*context));
#endif
    if (context == NULL) return 2;
    if (!initialize_native_search(
        context,
        hash_power,
        no_progress_plies,
        repetition_limit,
        time_ms,
        history,
        history_count
    )) {
#if MAKHOS_SPEEDPACK_V3
        makhos_aligned_free64(context);
#else
        free(context);
#endif
        return 2;
    }
    status = execute_native_search(context, root, 1, max_depth, 0, result);
    destroy_native_search(context);
#if MAKHOS_SPEEDPACK_V3
    makhos_aligned_free64(context);
#else
    free(context);
#endif
    return status;
}

MAKHOS_API void *makhos_search_create(int hash_power) {
    if (hash_power < 12 || hash_power > 24) return NULL;
#if MAKHOS_SPEEDPACK_V3
    NativeSearchContext *context = makhos_aligned_calloc64(1, sizeof(*context));
#else
    NativeSearchContext *context = malloc(sizeof(*context));
#endif
    if (context == NULL) return NULL;
    if (!allocate_native_search(context, hash_power)) {
#if MAKHOS_SPEEDPACK_V3
        makhos_aligned_free64(context);
#else
        free(context);
#endif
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
#if MAKHOS_SPEEDPACK_V3
    NativeSearchContext *context = makhos_aligned_calloc64(1, sizeof(*context));
#else
    NativeSearchContext *context = malloc(sizeof(*context));
#endif
    if (context == NULL) return NULL;
    if (!allocate_native_search_shared(context, owner_handle)) {
#if MAKHOS_SPEEDPACK_V3
        makhos_aligned_free64(context);
#else
        free(context);
#endif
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
#if MAKHOS_SPEEDPACK_V3
    makhos_aligned_free64(context);
#else
    free(context);
#endif
}

static int clear_native_search(void *handle, bool clear_tt) {
    if (handle == NULL) return 1;
    NativeSearchContext *context = handle;
    if (clear_tt) {
        memset(context->tt, 0, context->tt_count * sizeof(*context->tt));
#if MAKHOS_LOCKED_SHARED_TT
        atomic_store_explicit(
            &context->shared_tt->generation,
            1,
            memory_order_relaxed
        );
#endif
    }
    memset(context->killers, 0, sizeof(context->killers));
    memset(context->killer_count, 0, sizeof(context->killer_count));
    memset(context->history, 0, sizeof(context->history));
#if MAKHOS_CORR_HIST
    memset(context->corr_men, 0, sizeof(context->corr_men));
    memset(context->corr_mat, 0, sizeof(context->corr_mat));
#endif
#if MAKHOS_CONT_HIST
    memset(context->cont_hist, 0, sizeof(context->cont_hist));
    memset(context->prev_move_to, 32, sizeof(context->prev_move_to));
#endif
    context->has_cached_root_best = false;
    context->history_lookup_ready = false;
#if MAKHOS_SPEEDPACK_V3B
    context->move_arena_top = 0U;
    context->filtered_history_ready = false;
    context->filtered_history_count = 0U;
    context->has_sub_root_history = false;
#endif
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
#if MAKHOS_SPEEDPACK_V3
            atomic_store_explicit(&context->shared_tt->root_verify[i].key, UINT64_C(0), memory_order_relaxed);
            atomic_store_explicit(&context->shared_tt->root_verify[i].val, UINT64_C(0), memory_order_relaxed);
            atomic_store_explicit(&context->shared_tt->root_verify[i].claim, UINT64_C(0), memory_order_relaxed);
#else
            atomic_store_explicit(&context->shared_tt->root_verify_key[i], UINT64_C(0), memory_order_relaxed);
            atomic_store_explicit(&context->shared_tt->root_verify_val[i], UINT64_C(0), memory_order_relaxed);
            atomic_store_explicit(&context->shared_tt->root_verify_claim[i], UINT64_C(0), memory_order_relaxed);
#endif
        }
    }
#endif
#if MAKHOS_SEARCH_TELEMETRY
    memset(&context->telemetry, 0, sizeof(context->telemetry));
#endif
#if MAKHOS_IIR_CENSUS
    memset(
        &context->iir_census_telemetry,
        0,
        sizeof(context->iir_census_telemetry)
    );
#endif
#if MAKHOS_REPETITION_CENSUS
    memset(
        &context->repetition_census_telemetry,
        0,
        sizeof(context->repetition_census_telemetry)
    );
#endif
#if MAKHOS_RFP_CENSUS
    memset(
        &context->rfp_census_telemetry,
        0,
        sizeof(context->rfp_census_telemetry)
    );
#endif
#if MAKHOS_QSEARCH_TT_CENSUS
    memset(
        context->qtt_census,
        0,
        context->qtt_census_count * sizeof(*context->qtt_census)
    );
    memset(
        &context->qtt_census_telemetry,
        0,
        sizeof(context->qtt_census_telemetry)
    );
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
#include "makhos_tbc_probe.c"
#endif

#if MAKHOS_SEARCH_TB_DRAW
/* Attach a borrowed tablebase set and its probe; NULL set or probe detaches.
 * Probing applies only while a search uses the same no-progress horizon.
 * The horizon MAKHOS_NO_PROGRESS_OFF marks the clockless tables of
 * MAKHOS_SEARCH_TB_CLOCKLESS, probed only by clock-off searches. */
MAKHOS_API int makhos_search_attach_tablebase(
    void *handle,
    const MakhosTBSet *set,
    NativeSearchTBProbe probe,
    uint32_t no_progress_plies,
    uint32_t max_pieces
) {
    if (handle == NULL) return 1;
    NativeSearchContext *context = handle;
    if (set == NULL || probe == NULL) {
        context->tb_set = NULL;
        context->tb_probe = NULL;
        context->tb_no_progress_plies = 0;
        context->tb_max_pieces = 0;
        return 0;
    }
    if (
        no_progress_plies == 0 || no_progress_plies > 255 ||
        max_pieces == 0 || max_pieces > 32
    ) {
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

#if MAKHOS_NATIVE_ROOT_PVS_SMP
MAKHOS_API uint64_t makhos_search_memory_bytes(void *handle);

static int native_root_pvs_power_for_budget(uint64_t bytes) {
    uint64_t entries = bytes / (uint64_t)sizeof(NativeTTEntry);
    int power = 0;
    while (power < 24 && (UINT64_C(1) << (power + 1)) <= entries) {
        ++power;
    }
    if (power < 12) power = 12;
    if (power > 24) power = 24;
    return power;
}

static uint64_t native_root_pvs_tt_bytes(int power) {
    return (UINT64_C(1) << power) * (uint64_t)sizeof(NativeTTEntry);
}

static void destroy_native_root_pvs_handle(NativeRootPvsHandle *handle) {
    if (handle == NULL) return;
    atomic_store_explicit(&handle->shutdown, true, memory_order_release);
    for (uint32_t index = 0; index < handle->created_helpers; ++index) {
        (void)makhos_os_event_set(&handle->start_events[index]);
    }
    for (uint32_t index = 0; index < handle->created_helpers; ++index) {
        (void)makhos_os_thread_join(&handle->worker_threads[index]);
    }
    for (uint32_t index = 0; index < handle->helper_count; ++index) {
        makhos_os_event_destroy(&handle->start_events[index]);
        makhos_os_event_destroy(&handle->done_events[index]);
    }
    for (uint32_t index = 0; index < handle->allocated_helpers; ++index) {
        destroy_native_search(&handle->helpers[index]);
    }
    if (handle->main_allocated) destroy_native_search(&handle->main_context);
#if MAKHOS_SPEEDPACK_V3
    makhos_aligned_free64(handle);
#else
    free(handle);
#endif
}

static void reset_native_root_pvs_stats(NativeRootPvsHandle *handle) {
    memset(&handle->stats, 0, sizeof(handle->stats));
    handle->stats.requested_threads = handle->requested_threads;
    handle->stats.effective_threads = handle->effective_threads;
    handle->stats.main_hash_power = (uint32_t)handle->main_hash_power;
    handle->stats.helper_hash_power = handle->helper_count > 0
        ? (uint32_t)handle->helper_hash_power
        : 0;
    handle->stats.allocated_tt_bytes = native_root_pvs_tt_bytes(
        handle->main_hash_power
    );
    if (handle->helper_count > 0) {
        handle->stats.allocated_tt_bytes +=
            (uint64_t)handle->helper_count *
            native_root_pvs_tt_bytes(handle->helper_hash_power);
    }
    for (uint32_t index = 0; index < handle->helper_count; ++index) {
        NativeRootPvsWorker *worker = &handle->workers[index];
        worker->tasks_started = 0;
        worker->tasks_completed = 0;
        worker->fail_highs = 0;
        worker->tasks_aborted = 0;
        worker->failures = 0;
    }
}

MAKHOS_API int makhos_root_pvs_shadow_available(void) {
    return 1;
}

MAKHOS_API const char *makhos_root_pvs_shadow_backend(void) {
    return "native-authoritative-root-pvs-shadow-candidate";
}

MAKHOS_API void *makhos_root_pvs_shadow_create(int threads, int hash_mb) {
    if (
        threads < 1 || threads > MAKHOS_NATIVE_ROOT_PVS_MAX_THREADS ||
        hash_mb < 1 || hash_mb > 65536
    ) {
        return NULL;
    }
    uint64_t total_bytes = (uint64_t)hash_mb * UINT64_C(1024) * UINT64_C(1024);
    uint32_t helper_count = (uint32_t)(threads - 1);
    int main_power = 12;
    int helper_power = 0;
    uint64_t allocated_tt_bytes = 0;
    for (;;) {
        uint64_t main_budget = helper_count > 0
            ? total_bytes * UINT64_C(5) / UINT64_C(8)
            : total_bytes;
        main_power = native_root_pvs_power_for_budget(main_budget);
        allocated_tt_bytes = native_root_pvs_tt_bytes(main_power);
        if (helper_count > 0) {
            uint64_t helper_budget =
                (total_bytes - main_budget) / (uint64_t)helper_count;
            helper_power = native_root_pvs_power_for_budget(helper_budget);
            allocated_tt_bytes +=
                (uint64_t)helper_count *
                native_root_pvs_tt_bytes(helper_power);
        } else {
            helper_power = 0;
        }
        if (allocated_tt_bytes <= total_bytes) break;
        if (helper_count == 0) return NULL;
        --helper_count;
    }

#if MAKHOS_SPEEDPACK_V3
    NativeRootPvsHandle *handle = makhos_aligned_calloc64(1, sizeof(*handle));
#else
    NativeRootPvsHandle *handle = calloc(1, sizeof(*handle));
#endif
    if (handle == NULL) return NULL;
    atomic_init(&handle->control.stop, false);
    atomic_init(&handle->shutdown, false);
    for (uint32_t index = 0; index < MAX_MOVES; ++index) {
        atomic_init(&handle->task_states[index], 0);
    }
    handle->requested_threads = (uint32_t)threads;
    handle->effective_threads = helper_count + 1;
    handle->helper_count = helper_count;
    handle->main_hash_power = main_power;
    handle->helper_hash_power = helper_power;

    if (!allocate_native_search(&handle->main_context, main_power)) {
        destroy_native_root_pvs_handle(handle);
        return NULL;
    }
    handle->main_allocated = true;
    for (uint32_t index = 0; index < helper_count; ++index) {
        if (!allocate_native_search(&handle->helpers[index], helper_power)) {
            destroy_native_root_pvs_handle(handle);
            return NULL;
        }
        ++handle->allocated_helpers;
    }

    for (uint32_t index = 0; index < helper_count; ++index) {
        handle->workers[index].owner = handle;
        handle->workers[index].index = index;
        if (
            !makhos_os_event_init(&handle->start_events[index], false) ||
            !makhos_os_event_init(&handle->done_events[index], false)
        ) {
            destroy_native_root_pvs_handle(handle);
            return NULL;
        }
        if (!makhos_os_thread_create(
            &handle->worker_threads[index],
            run_native_root_pvs_worker,
            &handle->workers[index]
        )) {
            destroy_native_root_pvs_handle(handle);
            return NULL;
        }
        ++handle->created_helpers;
    }
    reset_native_root_pvs_stats(handle);
    return handle;
}

MAKHOS_API void makhos_root_pvs_shadow_destroy(void *opaque) {
    if (opaque == NULL) return;
    NativeRootPvsHandle *handle = opaque;
    if (handle->running) return;
    destroy_native_root_pvs_handle(handle);
}

MAKHOS_API int makhos_root_pvs_shadow_clear(void *opaque) {
    if (opaque == NULL) return 1;
    NativeRootPvsHandle *handle = opaque;
    if (handle->running) return 1;
    if (clear_native_search(&handle->main_context, true) != 0) return 2;
    for (uint32_t index = 0; index < handle->helper_count; ++index) {
        if (clear_native_search(&handle->helpers[index], true) != 0) return 2;
    }
    reset_native_root_pvs_stats(handle);
    return 0;
}

MAKHOS_API int makhos_root_pvs_shadow_run(
    void *opaque,
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int max_depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    if (opaque == NULL) return 1;
    NativeRootPvsHandle *handle = opaque;
    if (handle->running) return 1;
    Position root;
    int status = validate_native_search_inputs(
        red,
        black,
        kings,
        turn,
        reversible_plies,
        max_depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result,
        &root
    );
    if (status != 0) return status;

    handle->running = true;
    reset_native_root_pvs_stats(handle);
    prepare_native_search(
        &handle->main_context,
        no_progress_plies,
        repetition_limit,
        time_ms,
        history,
        history_count
    );
    double common_start = handle->main_context.start;
    for (uint32_t index = 0; index < handle->helper_count; ++index) {
        NativeSearchContext *context = &handle->helpers[index];
        prepare_native_search(
            context,
            no_progress_plies,
            repetition_limit,
            0,
            history,
            history_count
        );
        context->start = common_start;
        context->has_deadline = handle->main_context.has_deadline;
        context->deadline = handle->main_context.deadline;
#if MAKHOS_SPEEDPACK_V3B
        context->deadline_ticks = handle->main_context.deadline_ticks;
#endif
        context->root_pvs_control = &handle->control;
    }
    atomic_store_explicit(&handle->control.stop, false, memory_order_release);

    status = execute_native_search_impl(
        &handle->main_context,
        root,
        1,
        max_depth,
        0,
        handle,
        result
    );
    finish_native_root_pvs_shadow_iteration(handle);
    atomic_store_explicit(&handle->control.stop, true, memory_order_release);

    handle->stats.main_nodes = handle->main_context.nodes;
    for (uint32_t index = 0; index < handle->helper_count; ++index) {
        NativeSearchContext *context = &handle->helpers[index];
        NativeRootPvsWorker *worker = &handle->workers[index];
        context->root_pvs_control = NULL;
        handle->stats.helper_nodes += context->nodes;
        handle->stats.scout_tasks_started += worker->tasks_started;
        handle->stats.scout_tasks_completed += worker->tasks_completed;
        handle->stats.scout_fail_highs += worker->fail_highs;
        handle->stats.scout_tasks_aborted += worker->tasks_aborted;
        handle->stats.worker_failures += worker->failures;
    }
    handle->running = false;
    return status;
}

MAKHOS_API int makhos_root_pvs_shadow_stats(
    void *opaque,
    MakhosRootPvsStats *output
) {
    if (opaque == NULL || output == NULL) return 1;
    NativeRootPvsHandle *handle = opaque;
    if (handle->running) return 1;
    *output = handle->stats;
    return 0;
}

MAKHOS_API uint64_t makhos_root_pvs_shadow_memory_bytes(void *opaque) {
    if (opaque == NULL) return 0;
    NativeRootPvsHandle *handle = opaque;
    uint64_t bytes = (uint64_t)sizeof(*handle) -
        (uint64_t)sizeof(handle->main_context) -
        (uint64_t)sizeof(handle->helpers);
    bytes += makhos_search_memory_bytes(&handle->main_context);
    for (uint32_t index = 0; index < handle->helper_count; ++index) {
        bytes += makhos_search_memory_bytes(&handle->helpers[index]);
    }
    return bytes;
}
#endif

#if MAKHOS_NATIVE_LAZY_SMP
MAKHOS_API int makhos_lazy_smp_available(void) {
    return 1;
}

static void free_native_lazy_smp(
    NativeLazySmpHandle *lazy,
    uint32_t allocated
) {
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
#if MAKHOS_SPEEDPACK_V3
    makhos_aligned_free64(lazy->workers);
#else
    free(lazy->workers);
#endif
    free(lazy->jobs);
    free(lazy->thread_handles);
    free(lazy->worker_nodes);
    free(lazy->worker_depth);
#if MAKHOS_SPEEDPACK_V3 || MAKHOS_PERSISTENT_SMP_POOL
    makhos_aligned_free64(lazy);
#else
    free(lazy);
#endif
}

MAKHOS_API void *makhos_lazy_smp_create(int threads, uint64_t tt_entries) {
    if (
        threads < 1 || threads > MAKHOS_NATIVE_LAZY_SMP_MAX_THREADS ||
        tt_entries < MAKHOS_NATIVE_LAZY_SMP_MIN_TT_ENTRIES ||
        tt_entries > MAKHOS_NATIVE_LAZY_SMP_MAX_TT_ENTRIES ||
        tt_entries > SIZE_MAX / sizeof(NativeTTEntry)
    ) {
        return NULL;
    }
#if MAKHOS_SPEEDPACK_V3 || MAKHOS_PERSISTENT_SMP_POOL
    NativeLazySmpHandle *handle = makhos_aligned_calloc64(1, sizeof(*handle));
#else
    NativeLazySmpHandle *handle = calloc(1, sizeof(*handle));
#endif
    if (handle == NULL) return NULL;
    size_t count = (size_t)threads;
#if MAKHOS_SPEEDPACK_V3
    handle->workers = makhos_aligned_calloc64(count, sizeof(*handle->workers));
#else
    handle->workers = calloc(count, sizeof(*handle->workers));
#endif
    handle->jobs = calloc(count, sizeof(*handle->jobs));
    handle->thread_handles = calloc(count, sizeof(*handle->thread_handles));
    handle->worker_nodes = calloc(count, sizeof(*handle->worker_nodes));
    handle->worker_depth = calloc(count, sizeof(*handle->worker_depth));
    if (
        handle->workers == NULL || handle->jobs == NULL ||
        handle->thread_handles == NULL || handle->worker_nodes == NULL ||
        handle->worker_depth == NULL ||
        !allocate_native_search_entries(&handle->workers[0], (size_t)tt_entries)
    ) {
        free_native_lazy_smp(handle, 0);
        return NULL;
    }
    uint32_t allocated = 1;
    for (uint32_t index = 1; index < (uint32_t)threads; ++index) {
        if (!allocate_native_search_shared(
            &handle->workers[index],
            &handle->workers[0]
        )) {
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
        if (!makhos_os_thread_create(
            &handle->thread_handles[index],
            run_persistent_lazy_smp_helper,
            &handle->jobs[index]
        )) {
            free_native_lazy_smp(handle, allocated);
            return NULL;
        }
        ++handle->pool_created_helpers;
    }
#endif
    return handle;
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
        jobs[index].bytes = index + 1 == parts
            ? bytes - (size_t)index * slice
            : slice;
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
#if MAKHOS_LOCKED_SHARED_TT
    atomic_store_explicit(
        &lazy->workers[0].shared_tt->generation,
        1,
        memory_order_relaxed
    );
#endif
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        if (clear_native_search(&lazy->workers[index], false) != 0) return 1;
    }
    atomic_store_explicit(&lazy->control.stop, false, memory_order_release);
    memset(&lazy->stats, 0, sizeof(lazy->stats));
    memset(
        lazy->worker_nodes, 0, lazy->threads * sizeof(*lazy->worker_nodes)
    );
    memset(
        lazy->worker_depth, 0, lazy->threads * sizeof(*lazy->worker_depth)
    );
    return 0;
}

MAKHOS_API int makhos_lazy_smp_run(
    void *handle,
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int max_depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    if (handle == NULL) return 1;
    NativeLazySmpHandle *lazy = handle;
    if (lazy->running) return 1;
    Position root;
    int status = validate_native_search_inputs(
        red,
        black,
        kings,
        turn,
        reversible_plies,
        max_depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result,
        &root
    );
    if (status != 0) return status;

    lazy->running = true;
    memset(&lazy->stats, 0, sizeof(lazy->stats));
    lazy->stats.requested_threads = lazy->threads;
    atomic_store_explicit(&lazy->control.stop, false, memory_order_release);
    lazy->control.has_deadline = time_ms > 0;
#if MAKHOS_SPEEDPACK_V3B
    makhos_ensure_qpc_freq();
    int64_t common_start_ticks = search_now_ticks();
    double common_start = makhos_os_monotonic_freq() > 0
        ? (double)common_start_ticks * makhos_os_monotonic_inv_freq()
        : search_now_seconds();
    lazy->control.deadline = lazy->control.has_deadline
        ? common_start + (double)time_ms / 1000.0
        : 0.0;
    lazy->control.deadline_ticks = lazy->control.has_deadline
        ? search_deadline_ticks_from_now(common_start_ticks, time_ms)
        : 0;
#else
    double common_start = search_now_seconds();
    lazy->control.deadline = lazy->control.has_deadline
        ? common_start + (double)time_ms / 1000.0
        : 0.0;
#endif
#if MAKHOS_SMART_TIME
    int smp_soft_ms = lazy->workers[0].pending_soft_time_ms;
    lazy->workers[0].pending_soft_time_ms = 0;
#endif

#if MAKHOS_PERSISTENT_SMP_POOL
    NativeLazySmpJob *jobs = lazy->jobs;
    memset(
        lazy->worker_nodes, 0, lazy->threads * sizeof(*lazy->worker_nodes)
    );
    memset(
        lazy->worker_depth, 0, lazy->threads * sizeof(*lazy->worker_depth)
    );
    {
        NativeSearchContext *w0 = &lazy->workers[0];
        prepare_native_search(
            w0,
            no_progress_plies,
            repetition_limit,
            0,
            history,
            history_count
        );
        w0->start = common_start;
        w0->has_deadline = lazy->control.has_deadline;
        w0->deadline = lazy->control.deadline;
#if MAKHOS_SPEEDPACK_V3B
        w0->deadline_ticks = lazy->control.deadline_ticks;
#endif
        w0->lazy_smp_control = &lazy->control;
        w0->lazy_worker_index = 0U;
#if MAKHOS_SMART_TIME
        if (smp_soft_ms > 0 && time_ms > 0) {
            int capped = smp_soft_ms < time_ms ? smp_soft_ms : time_ms;
            w0->soft_time_sec = (double)capped / 1000.0;
        } else {
            w0->soft_time_sec = 0.0;
        }
#endif
    }
    memset(&jobs[0].result, 0, sizeof(jobs[0].result));
    jobs[0].status = 0;
    if (lazy->pool_created_helpers > 0U) {
        makhos_os_mutex_lock(&lazy->pool_lock);
        lazy->pool_root = root;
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
    jobs[0].status = execute_native_search(
        &lazy->workers[0],
        root,
        1,
        max_depth,
        0U,
        &jobs[0].result
    );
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
        prepare_native_search(
            context,
            no_progress_plies,
            repetition_limit,
            0,
            history,
            history_count
        );
        context->start = common_start;
        context->has_deadline = lazy->control.has_deadline;
        context->deadline = lazy->control.deadline;
#if MAKHOS_SPEEDPACK_V3B
        context->deadline_ticks = lazy->control.deadline_ticks;
#endif
        context->lazy_smp_control = &lazy->control;
#if MAKHOS_SMART_TIME
        if (index == 0 && smp_soft_ms > 0 && time_ms > 0) {
            int capped = smp_soft_ms < time_ms ? smp_soft_ms : time_ms;
            context->soft_time_sec = (double)capped / 1000.0;
        } else {
            context->soft_time_sec = 0.0;
        }
#endif
#if MAKHOS_LOCKLESS_TT
        /* One search is one TT generation for every worker. */
        context->generation = lazy->workers[0].generation;
#endif
    }

    NativeLazySmpJob *jobs = lazy->jobs;
    MakhosOsThread *threads = lazy->thread_handles;
    memset(jobs, 0, lazy->threads * sizeof(*jobs));
    memset(threads, 0, lazy->threads * sizeof(*threads));
    memset(
        lazy->worker_nodes, 0, lazy->threads * sizeof(*lazy->worker_nodes)
    );
    memset(
        lazy->worker_depth, 0, lazy->threads * sizeof(*lazy->worker_depth)
    );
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
        if (!makhos_os_thread_create(
            &threads[index],
            run_native_lazy_smp_worker,
            &jobs[index]
        )) {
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
                        if (
                            jobs[i].result.score > jobs[chosen].result.score ||
                            (jobs[i].result.score == jobs[chosen].result.score &&
                             jobs[i].result.depth > jobs[chosen].result.depth)
                        ) {
                            chosen = i;
                        }
                    }
                } else {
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
                            if (
                                jobs[j].result.best_move.path_len == jobs[i].result.best_move.path_len &&
                                memcmp(
                                    jobs[j].result.best_move.path,
                                    jobs[i].result.best_move.path,
                                    jobs[i].result.best_move.path_len
                                ) == 0
                            ) {
                                int64_t sc_term = (int64_t)(jobs[j].result.score - min_sc) + 14;
                                if (sc_term < 1) sc_term = 1;
                                uint32_t gap = max_d - jobs[j].result.depth;
                                int64_t dw = (gap == 0) ? 4 : (gap == 1 ? 3 : 2);
                                v += sc_term * (int64_t)jobs[j].result.depth * dw;
                                if (
                                    jobs[j].result.depth > jobs[rep].result.depth ||
                                    (jobs[j].result.depth == jobs[rep].result.depth &&
                                     jobs[j].result.score > jobs[rep].result.score)
                                ) {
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
MAKHOS_API int makhos_search_telemetry(
    void *handle,
    MakhosSearchTelemetry *telemetry
) {
    if (handle == NULL || telemetry == NULL) return 1;
    const NativeSearchContext *context = handle;
    *telemetry = context->telemetry;
    return 0;
}
#endif

#if MAKHOS_IIR_CENSUS
MAKHOS_API int makhos_search_iir_census(
    void *handle,
    MakhosIirCensusTelemetry *telemetry
) {
    if (handle == NULL || telemetry == NULL) return 1;
    const NativeSearchContext *context = handle;
    *telemetry = context->iir_census_telemetry;
    return 0;
}
#endif

#if MAKHOS_REPETITION_CENSUS
MAKHOS_API int makhos_search_repetition_census(
    void *handle,
    MakhosRepetitionCensusTelemetry *telemetry
) {
    if (handle == NULL || telemetry == NULL) return 1;
    const NativeSearchContext *context = handle;
    *telemetry = context->repetition_census_telemetry;
    return 0;
}
#endif

#if MAKHOS_RFP_CENSUS
MAKHOS_API int makhos_search_rfp_census(
    void *handle,
    MakhosRfpCensusTelemetry *telemetry
) {
    if (handle == NULL || telemetry == NULL) return 1;
    const NativeSearchContext *context = handle;
    *telemetry = context->rfp_census_telemetry;
    return 0;
}
#endif

#if MAKHOS_QSEARCH_TT_CENSUS
MAKHOS_API int makhos_search_qtt_census(
    void *handle,
    MakhosQttCensusTelemetry *telemetry
) {
    if (handle == NULL || telemetry == NULL) return 1;
    const NativeSearchContext *context = handle;
    *telemetry = context->qtt_census_telemetry;
    telemetry->table_entries = (uint64_t)context->qtt_census_count;
    return 0;
}
#endif

MAKHOS_API uint64_t makhos_search_memory_bytes(void *handle) {
    if (handle == NULL) return 0;
    const NativeSearchContext *context = handle;
    uint64_t bytes =
        (uint64_t)sizeof(*context) +
        (uint64_t)context->history_lookup_capacity *
            (uint64_t)sizeof(*context->history_lookup) +
        (uint64_t)context->workspace_count *
            (uint64_t)sizeof(MoveList);
#if MAKHOS_ITERATIVE_SESSION
    bytes += (uint64_t)context->session_history_capacity *
        (uint64_t)sizeof(*context->session_history);
#endif
#if MAKHOS_SHARED_TT
    if (context->owns_shared_tt) {
        bytes +=
            (uint64_t)sizeof(*context->shared_tt) +
            (uint64_t)context->tt_count * (uint64_t)sizeof(*context->tt);
    }
#else
    bytes +=
        (uint64_t)context->tt_count * (uint64_t)sizeof(*context->tt);
#endif
#if MAKHOS_QSEARCH_TT_CENSUS
    bytes +=
        (uint64_t)context->qtt_census_count *
        (uint64_t)sizeof(*context->qtt_census);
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
        (uint64_t)lazy->threads * (uint64_t)(
            sizeof(*lazy->jobs) + sizeof(*lazy->thread_handles) +
            sizeof(*lazy->worker_nodes) + sizeof(*lazy->worker_depth)
        );
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        bytes += makhos_search_memory_bytes((void *)&lazy->workers[index]);
    }
    return bytes;
}

MAKHOS_API int makhos_lazy_smp_stats(
    void *handle,
    MakhosLazySmpStats *output
) {
    if (handle == NULL || output == NULL) return 1;
    const NativeLazySmpHandle *lazy = handle;
    *output = lazy->stats;
    return 0;
}

/* Copies the first min(capacity, Threads) workers' nodes and completed
 * depths of the last search; returns 1 on a missing handle or buffer. */
MAKHOS_API int makhos_lazy_smp_worker_stats(
    void *handle,
    uint64_t *nodes,
    uint32_t *depths,
    uint32_t capacity
) {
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
MAKHOS_API int makhos_lazy_smp_attach_tablebase(
    void *handle,
    const MakhosTBSet *set,
    NativeSearchTBProbe probe,
    uint32_t no_progress_plies,
    uint32_t max_pieces
) {
    if (handle == NULL) return 1;
    NativeLazySmpHandle *lazy = handle;
    if (lazy->running) return 1;
    for (uint32_t index = 0; index < lazy->threads; ++index) {
        int status = makhos_search_attach_tablebase(
            &lazy->workers[index],
            set,
            probe,
            no_progress_plies,
            max_pieces
        );
        if (status != 0) return status;
    }
    return 0;
}

/* Cumulative sums over every worker: probes, exact-draw cutoffs, errors. */
MAKHOS_API int makhos_lazy_smp_tablebase_counters(
    void *handle,
    uint64_t *output
) {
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

#if MAKHOS_SPEEDPACK_V3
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
#if MAKHOS_COMPACT_TT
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
#else
    return 1;
#endif
}

MAKHOS_API int makhos_search_run(
    void *handle,
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int max_depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(
        red,
        black,
        kings,
        turn,
        reversible_plies,
        max_depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result,
        &root
    );
    if (status != 0) return status;
    NativeSearchContext *context = handle;
#if MAKHOS_ITERATIVE_SESSION
    end_native_search_session(context);
#endif
    prepare_native_search(
        context,
        no_progress_plies,
        repetition_limit,
        time_ms,
        history,
        history_count
    );
    status = execute_native_search(context, root, 1, max_depth, 0, result);
    return status;
}

#if MAKHOS_SMART_TIME
MAKHOS_API int makhos_search_set_soft_time_ms(void *handle, int soft_time_ms) {
    if (handle == NULL || soft_time_ms < 0 || soft_time_ms > 3600000) return 1;
    NativeSearchContext *context = handle;
    context->pending_soft_time_ms = soft_time_ms;
    return 0;
}

#if MAKHOS_SMART_TIME_V2
MAKHOS_API int makhos_smart_time_v2_available(void) {
    return 1;
}
#endif

#if MAKHOS_NATIVE_LAZY_SMP
MAKHOS_API int makhos_lazy_smp_set_soft_time_ms(void *handle, int soft_time_ms) {
    if (handle == NULL || soft_time_ms < 0 || soft_time_ms > 3600000) return 1;
    NativeLazySmpHandle *lazy = handle;
    if (lazy->running) return 1;
    lazy->workers[0].pending_soft_time_ms = soft_time_ms;
    return 0;
}
#endif
#endif

#if MAKHOS_ITERATIVE_SESSION
MAKHOS_API int makhos_search_session_available(void) {
    return 1;
}

MAKHOS_API int makhos_search_session_begin(
    void *handle,
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int max_depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(
        red,
        black,
        kings,
        turn,
        reversible_plies,
        max_depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result,
        &root
    );
    if (status != 0) return status;
    return begin_native_search_session(
        handle,
        root,
        max_depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result
    );
}

MAKHOS_API int makhos_search_session_attach(
    void *handle,
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int completed_depth,
    int max_depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(
        red,
        black,
        kings,
        turn,
        reversible_plies,
        max_depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result,
        &root
    );
    if (status != 0) return status;
    return attach_native_search_session(
        handle,
        root,
        completed_depth,
        max_depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result
    );
}

MAKHOS_API int makhos_search_session_advance(
    void *handle,
    int max_depth,
    MakhosSearchResult *result
) {
    if (handle == NULL) return 1;
    return advance_native_search_session(handle, max_depth, result);
}

MAKHOS_API int makhos_search_session_end(void *handle) {
    if (handle == NULL) return 1;
    end_native_search_session(handle);
    return 0;
}
#endif

#if MAKHOS_EXPERIMENTAL_SEARCH_APIS
MAKHOS_API int makhos_search_fixed(
    void *handle,
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int depth,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(
        red,
        black,
        kings,
        turn,
        reversible_plies,
        depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result,
        &root
    );
    if (status != 0) return status;
    NativeSearchContext *context = handle;
    prepare_native_search(
        context,
        no_progress_plies,
        repetition_limit,
        time_ms,
        history,
        history_count
    );
    status = execute_native_search(context, root, depth, depth, 0, result);
    if (status != 0) return status;
    return result->depth == (uint32_t)depth ? 0 : 5;
}

MAKHOS_API int makhos_search_window(
    void *handle,
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int depth,
    int alpha,
    int beta,
    int time_ms,
    int no_progress_plies,
    int repetition_limit,
    const MakhosHistoryEntry *history,
    uint32_t history_count,
    MakhosSearchResult *result
) {
    if (handle == NULL) return 1;
    Position root;
    int status = validate_native_search_inputs(
        red,
        black,
        kings,
        turn,
        reversible_plies,
        depth,
        time_ms,
        no_progress_plies,
        repetition_limit,
        history,
        history_count,
        result,
        &root
    );
    if (status != 0) return status;
    if (
        alpha < -MAKHOS_SEARCH_INFINITY ||
        beta > MAKHOS_SEARCH_INFINITY ||
        alpha >= beta
    ) {
        return 1;
    }
    NativeSearchContext *context = handle;
    prepare_native_search(
        context,
        no_progress_plies,
        repetition_limit,
        time_ms,
        history,
        history_count
    );
    return execute_native_window_search(
        context, root, depth, alpha, beta, result
    );
}
#endif

MAKHOS_API int makhos_fnv1a_file_ranges(
    const char *path,
    const uint64_t *offsets,
    const uint64_t *lengths,
    uint32_t range_count,
    uint64_t *output
) {
    if (
        path == NULL || offsets == NULL || lengths == NULL ||
        range_count == 0 || output == NULL
    ) {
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
            size_t wanted = remaining < buffer_size
                ? (size_t)remaining
                : buffer_size;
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
    if (
        no_progress_plies < 1 || no_progress_plies > 200 ||
        hash_power < 16 || hash_power > 28
    ) {
        return 1;
    }
    requested_capacity = (size_t)1 << hash_power;
    makhos_os_mutex_lock(&global_tb3_lock);
    if (
        global_three_piece_tablebase.entries != NULL &&
        global_three_piece_tablebase.no_progress_plies == no_progress_plies &&
        global_three_piece_tablebase.capacity == requested_capacity
    ) {
        makhos_os_mutex_unlock(&global_tb3_lock);
        return 0;
    }
    makhos_tb3_shutdown_locked();
    if (!exact_context_init(
        &global_three_piece_tablebase, no_progress_plies, hash_power, 3
    )) {
        makhos_os_mutex_unlock(&global_tb3_lock);
        return 2;
    }
    if (!solve_three_piece_roots(
        &global_three_piece_tablebase, &global_three_piece_counts
    )) {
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
    if (
        trim_working_set != NULL &&
        trim_working_set[0] != '\0' &&
        strcmp(trim_working_set, "0") != 0
    ) {
        (void)SetProcessWorkingSetSize(
            GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1
        );
    }
#endif
    makhos_os_mutex_unlock(&global_tb3_lock);
    return 0;
}

MAKHOS_API int makhos_tb3_probe(
    uint32_t red,
    uint32_t black,
    uint32_t kings,
    int turn,
    int reversible_plies,
    int *outcome,
    int *distance
) {
    makhos_os_mutex_lock(&global_tb3_lock);
    if (global_three_piece_tablebase.entries == NULL) {
        makhos_os_mutex_unlock(&global_tb3_lock);
        return 4;
    }
    uint32_t all = red | black;
    if (
        (red & black) != 0 || (kings & ~all) != 0 ||
        (turn != RED && turn != BLACK) ||
        reversible_plies < 0 ||
        reversible_plies > global_three_piece_tablebase.no_progress_plies ||
        count_bits(all) < 1 || count_bits(all) > 3 ||
        outcome == NULL || distance == NULL
    ) {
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
int main(int argc, char **argv) {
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
        if (
            !parse_bounded_int(argv[2], 1, 200, &no_progress_plies) ||
            !parse_bounded_int(argv[3], 16, 28, &hash_power)
        ) {
            fprintf(stderr, "verify-1v1 requires NO_PROGRESS 1..200 and HASH_POWER 16..28\n");
            return 1;
        }
        return command_verify_one_vs_one(no_progress_plies, hash_power);
    }
    if (argc == 4 && strcmp(argv[1], "verify-3piece") == 0) {
        int no_progress_plies;
        int hash_power;
        if (
            !parse_bounded_int(argv[2], 1, 200, &no_progress_plies) ||
            !parse_bounded_int(argv[3], 16, 28, &hash_power)
        ) {
            fprintf(stderr, "verify-3piece requires NO_PROGRESS 1..200 and HASH_POWER 16..28\n");
            return 1;
        }
        return command_verify_three_piece(no_progress_plies, hash_power);
    }
    if (argc == 5 && strcmp(argv[1], "solve") == 0) {
        int no_progress_plies;
        int hash_power;
        if (
            !parse_bounded_int(argv[3], 1, 200, &no_progress_plies) ||
            !parse_bounded_int(argv[4], 16, 28, &hash_power)
        ) {
            fprintf(stderr, "solve requires NO_PROGRESS 1..200 and HASH_POWER 16..28\n");
            return 1;
        }
        return command_exact_position(argv[2], no_progress_plies, hash_power);
    }
    fprintf(
        stderr,
        "usage:\n"
        "  makhos_native perft DEPTH\n"
        "  makhos_native moves POSITION\n"
        "  makhos_native moves-state POSITION CLOCK\n"
        "  makhos_native perft-position POSITION DEPTH\n"
        "  makhos_native verify-1v1 NO_PROGRESS HASH_POWER\n"
        "  makhos_native verify-3piece NO_PROGRESS HASH_POWER\n"
        "  makhos_native solve POSITION NO_PROGRESS HASH_POWER\n"
    );
    return 1;
}
#endif
