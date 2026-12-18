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
#if defined(_WIN32)
#include <malloc.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#if defined(MAKHOS_NO_MAIN)
#include <fcntl.h>
#include <unistd.h>
#endif
#endif

/* Permanent V2 core speed-pack flags (kept defined for included headers/NNUE modules). */
#ifndef MAKHOS_SPEEDPACK_V3
#define MAKHOS_SPEEDPACK_V3 1
#endif
#ifndef MAKHOS_SPEEDPACK_V3B
#define MAKHOS_SPEEDPACK_V3B 1
#endif
#include "../makhos_types.h"
#include "../makhos_format.h"
#include "../makhos_os_sync.h"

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
    bool continued = false;
    uint8_t player = position.turn;
    uint32_t enemy = pieces_for(position, other(player));

    int begin = 0;
    int end = 4;
    if (!king) {
        begin = player == RED ? 2 : 0;
        end = player == RED ? 4 : 2;
    }

    for (int direction_index = begin; direction_index < end; ++direction_index) {
        int captured = -1;
        int landing = -1;

        if (!king) {
            captured = captured_steps[direction_index][square];
            landing = landing_steps[direction_index][square];
            if (
                captured < 0 || landing < 0 ||
                (enemy & bit_at(captured)) == 0 ||
                (occupied(position) & bit_at(landing)) != 0
            ) {
                continue;
            }
        } else {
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

