/*
 * Probe of the clockless WDL + distance tablebases (makhos_tb_clockless.c)
 * inside the search DLL.  Included by makhos_native.c when
 * MAKHOS_SEARCH_TB_CLOCKLESS is set; it is not a translation unit of its own.
 *
 * Files: <dir>/tbc_<bm><bk><rm><rk>.bin, an 80-byte header, then one
 * little-endian uint16 per position at rank * 2 + (turn == BLACK), with the
 * rank of makhos/ranked_tablebase.py (the np80 ranking).  Code 0 is a draw;
 * code v > 0: the game ends in v - 1 plies with best play and the side to
 * move wins exactly when v - 1 is odd.  The value does not depend on the
 * reversible clock, so the clock of a query is ignored.
 *
 * Every canonical signature of 2..max_pieces pieces must be present.  Open
 * maps all of them and checks each header (magic, version, entry size,
 * material, piece count, board and position counts, W/D/L sum, rule flags,
 * file length).  makhos_tbc_set_verify() then scans one payload: FNV-1a 64
 * against the header and the W/D/L counts and maximum distance it declares.
 * The set is immutable after open and may be probed from any thread.  The
 * probe has the signature of the borrowed main-search probe
 * (NativeSearchTBProbe); the set pointer it receives is a MakhosTBCSet.
 */

#define TBC_MAGIC "MKTBCL01"
#define TBC_VERSION 1u
#define TBC_HEADER_BYTES 80u
/* Header rule flags: 0.  Bit 0 marked the retired lone-kings draw (tables
 * built before 2026-11-22); those files are refused. */
#define TBC_RULE_FLAGS 0u
#define TBC_MAX_PIECES 6u
#define TBC_COUNT_KEYS 2401u /* 7^4 */
#define TBC_MAX_SIGNATURES 160u
#define TBC7_COUNT_KEYS 4096u /* 8^4, material count <= 7 */
#define TBC7_MAX_SIGNATURES 112u /* 104 canonical 7-piece signatures */
#define TBC7_SLOT_UNPROBED 0u
#define TBC7_SLOT_MISSING 255u
#ifndef MAKHOS_SPEEDPACK_V3
#define MAKHOS_SPEEDPACK_V3 0
#endif
#if MAKHOS_SPEEDPACK_V3
#define TBC_DENSE_STATES 210u /* C(6+4, 4) valid tuples with bm+bk+rm+rk <= 6 */
#endif

typedef struct {
    uint8_t counts[4]; /* BM, BK, RM, RK */
    uint32_t pieces;
    uint64_t boards, positions, wins, draws, losses, payload_fnv1a64;
    uint32_t max_distance, verified;
    uint64_t file_bytes;
    const uint8_t *data; /* the whole file; payload at TBC_HEADER_BYTES */
#if defined(_WIN32)
    HANDLE file;
#else
    int file;
#endif
} TbcSignature;

typedef struct MakhosTBCSet {
    atomic_uint references;
    uint32_t max_pieces, signature_count;
#if MAKHOS_SPEEDPACK_V3
    /* Dense L1/L2-friendly 32-bit pre-summed rank deltas:
     * 210 * 32 * 4 * 4 = 107,520 B (~105 KB vs 619 KB sparse table).
     * Max 6-piece board count is 124,966,800 (< 3% of UINT32_MAX). */
    uint32_t (*rank_delta)[32][4];
    uint32_t root_boards[TBC_DENSE_STATES];
    uint8_t state_id[TBC_COUNT_KEYS];
    uint8_t state_dec[TBC_DENSE_STATES][4];
#else
    uint64_t *completions; /* [33][TBC_COUNT_KEYS] */
#endif
    uint8_t index[TBC_COUNT_KEYS]; /* signature + 1, 0 = none */
    TbcSignature signatures[TBC_MAX_SIGNATURES];
    /* Root-only lazy 7-piece DTM cache: 0 bytes allocated and 0 files mapped
     * unless a 7-piece root probe is actually issued. */
    char directory[4096];
    MakhosOsMutex lazy7_lock;
    uint64_t *comp7; /* [33][TBC7_COUNT_KEYS], allocated lazily on first 7p probe */
    uint32_t lazy7_count;
    uint8_t lazy7_index[TBC7_COUNT_KEYS]; /* 0 = unprobed, 255 = missing, else slot + 1 */
    TbcSignature lazy7_sigs[TBC7_MAX_SIGNATURES];
} MakhosTBCSet;

typedef struct {
    uint32_t struct_size, version;
    uint8_t counts[4];
    uint32_t pieces, max_distance, verified, rule_flags;
    uint64_t boards, positions, wins, draws, losses, payload_fnv1a64, file_bytes;
} MakhosTBCInfo;

_Static_assert(sizeof(MakhosTBCInfo) == 88, "clockless info ABI");

static uint32_t tbc_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t tbc_u64(const uint8_t *p) {
    return (uint64_t)tbc_u32(p) | ((uint64_t)tbc_u32(p + 4) << 32);
}

static uint32_t tbc_count_key(const uint8_t c[4]) {
    return ((c[0] * 7u + c[1]) * 7u + c[2]) * 7u + c[3];
}

/* Piece types 0 BM, 1 BK, 2 RM, 3 RK; black men never stand on squares 0..3
 * and red men never on 28..31 (they would have promoted). */
static int tbc_allowed(uint32_t type, uint32_t square) {
    return !((type == 0 && square < 4) || (type == 2 && square >= 28));
}

#if MAKHOS_SPEEDPACK_V3
static uint64_t tbc_completion(const MakhosTBCSet *set, uint32_t square, const uint8_t c[4]) {
    (void)square;
    uint8_t id = set->state_id[tbc_count_key(c)];
    return id < TBC_DENSE_STATES ? (uint64_t)set->root_boards[id] : UINT64_C(0);
}

static int tbc_prepare_completions(MakhosTBCSet *set) {
    memset(set->state_id, 0xff, sizeof(set->state_id));
    memset(set->state_dec, 0xff, sizeof(set->state_dec));
    uint8_t tuple_counts[TBC_DENSE_STATES][4];
    uint32_t count = 0u;
    for (uint8_t bm = 0; bm <= 6; bm++)
        for (uint8_t bk = 0; bk <= 6 - bm; bk++)
            for (uint8_t rm = 0; rm <= 6 - bm - bk; rm++)
                for (uint8_t rk = 0; rk <= 6 - bm - bk - rm; rk++) {
                    uint8_t c[4] = {bm, bk, rm, rk};
                    tuple_counts[count][0] = bm;
                    tuple_counts[count][1] = bk;
                    tuple_counts[count][2] = rm;
                    tuple_counts[count][3] = rk;
                    set->state_id[tbc_count_key(c)] = (uint8_t)count;
                    count++;
                }
    for (uint32_t id = 0; id < count; id++) {
        for (uint32_t type = 0; type < 4; type++) {
            if (tuple_counts[id][type] != 0u) {
                uint8_t c[4] = {tuple_counts[id][0], tuple_counts[id][1], tuple_counts[id][2],
                                tuple_counts[id][3]};
                c[type]--;
                set->state_dec[id][type] = set->state_id[tbc_count_key(c)];
            }
        }
    }
    uint32_t (*comp)[TBC_DENSE_STATES] = calloc(33u, sizeof(*comp));
    set->rank_delta = calloc(TBC_DENSE_STATES, sizeof(*set->rank_delta));
    if (!comp || !set->rank_delta) {
        free(comp);
        free(set->rank_delta);
        set->rank_delta = NULL;
        return MK_EG_NO_MEMORY;
    }
    comp[32][set->state_id[0]] = 1u;
    for (int square = 31; square >= 0; square--) {
        for (uint32_t id = 0; id < count; id++) {
            uint32_t prefix = comp[square + 1][id];
            for (uint32_t type = 0; type < 4; type++) {
                set->rank_delta[id][square][type] = prefix;
                uint8_t dec = set->state_dec[id][type];
                if (dec != 0xffu && tbc_allowed(type, (uint32_t)square)) {
                    prefix += comp[square + 1][dec];
                }
            }
            comp[square][id] = prefix;
        }
    }
    memcpy(set->root_boards, comp[0], sizeof(set->root_boards));
    free(comp);
    return MK_EG_OK;
}
#else
static uint64_t tbc_completion(const MakhosTBCSet *set, uint32_t square, const uint8_t c[4]) {
    return set->completions[square * TBC_COUNT_KEYS + tbc_count_key(c)];
}

static int tbc_prepare_completions(MakhosTBCSet *set) {
    set->completions = calloc(33u * TBC_COUNT_KEYS, sizeof(uint64_t));
    if (!set->completions) return MK_EG_NO_MEMORY;
    set->completions[32u * TBC_COUNT_KEYS] = 1;
    for (int square = 31; square >= 0; square--) {
        for (uint8_t bm = 0; bm <= 6; bm++)
            for (uint8_t bk = 0; bk <= 6 - bm; bk++)
                for (uint8_t rm = 0; rm <= 6 - bm - bk; rm++)
                    for (uint8_t rk = 0; rk <= 6 - bm - bk - rm; rk++) {
                        uint8_t c[4] = {bm, bk, rm, rk};
                        uint64_t value = tbc_completion(set, (uint32_t)square + 1, c);
                        for (uint32_t type = 0; type < 4; type++) {
                            if (c[type] && tbc_allowed(type, (uint32_t)square)) {
                                c[type]--;
                                value += tbc_completion(set, (uint32_t)square + 1, c);
                                c[type]++;
                            }
                        }
                        set->completions[(uint32_t)square * TBC_COUNT_KEYS + tbc_count_key(c)] =
                            value;
                    }
    }
    return MK_EG_OK;
}
#endif

static void tbc_unmap(TbcSignature *signature) {
    if (!signature->data) return;
#if defined(_WIN32)
    UnmapViewOfFile(signature->data);
    CloseHandle(signature->file);
#else
    munmap((void *)signature->data, (size_t)signature->file_bytes);
    close(signature->file);
#endif
    signature->data = NULL;
}

static int tbc_map(const char *path, TbcSignature *signature) {
#if defined(_WIN32)
    UINT cp = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    int count = MultiByteToWideChar(cp, flags, path, -1, NULL, 0);
    if (count <= 0) {
        cp = CP_ACP;
        flags = 0U;
        count = MultiByteToWideChar(cp, flags, path, -1, NULL, 0);
    }
    if (count <= 0) return MK_EG_INVALID;
    wchar_t *wide = malloc((size_t)count * sizeof(*wide));
    if (!wide) return MK_EG_NO_MEMORY;
    if (!MultiByteToWideChar(cp, flags, path, -1, wide, count)) {
        free(wide);
        return MK_EG_INVALID;
    }
    HANDLE file = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    free(wide);
    if (file == INVALID_HANDLE_VALUE) return MK_EG_IO;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || GetFileType(file) != FILE_TYPE_DISK) {
        CloseHandle(file);
        return MK_EG_IO;
    }
    if (size.QuadPart < (LONGLONG)TBC_HEADER_BYTES || (uint64_t)size.QuadPart > SIZE_MAX) {
        CloseHandle(file);
        return MK_EG_CORRUPT;
    }
    HANDLE mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!mapping) {
        CloseHandle(file);
        return MK_EG_IO;
    }
    const uint8_t *data = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(mapping);
    if (!data) {
        CloseHandle(file);
        return MK_EG_IO;
    }
    signature->file = file;
    signature->file_bytes = (uint64_t)size.QuadPart;
#else
    int file = open(path, O_RDONLY | O_CLOEXEC);
    if (file < 0) return MK_EG_IO;
    struct stat info;
    if (fstat(file, &info) != 0 || !S_ISREG(info.st_mode)) {
        close(file);
        return MK_EG_IO;
    }
    if (info.st_size < (off_t)TBC_HEADER_BYTES || (uintmax_t)info.st_size > SIZE_MAX) {
        close(file);
        return MK_EG_CORRUPT;
    }
    void *mapped = mmap(NULL, (size_t)info.st_size, PROT_READ, MAP_PRIVATE, file, 0);
    if (mapped == MAP_FAILED) {
        close(file);
        return MK_EG_IO;
    }
    const uint8_t *data = mapped;
    signature->file = file;
    signature->file_bytes = (uint64_t)info.st_size;
#endif
    signature->data = data;
    return MK_EG_OK;
}

/* Header fields are compared with counts computed here, never trusted. */
static int tbc_check_header(const MakhosTBCSet *set, TbcSignature *signature) {
    const uint8_t *p = signature->data;
    uint64_t boards = tbc_completion(set, 0, signature->counts);
    uint64_t positions = boards * 2;
    uint64_t wins = tbc_u64(p + 40), draws = tbc_u64(p + 48), losses = tbc_u64(p + 56);
    uint32_t max_distance = tbc_u32(p + 64);
    if (memcmp(p, TBC_MAGIC, 8) != 0 || tbc_u32(p + 8) != TBC_VERSION || tbc_u32(p + 12) != 2u ||
        memcmp(p + 16, signature->counts, 4) != 0 || tbc_u32(p + 20) != signature->pieces ||
        tbc_u64(p + 24) != boards || tbc_u64(p + 32) != positions ||
        tbc_u32(p + 68) != TBC_RULE_FLAGS || wins > positions || draws > positions ||
        losses > positions || wins + draws + losses != positions || max_distance > 65534u ||
        signature->file_bytes != TBC_HEADER_BYTES + positions * 2) {
        return MK_EG_CORRUPT;
    }
    signature->boards = boards;
    signature->positions = positions;
    signature->wins = wins;
    signature->draws = draws;
    signature->losses = losses;
    signature->max_distance = max_distance;
    signature->payload_fnv1a64 = tbc_u64(p + 72);
    return MK_EG_OK;
}

MAKHOS_API int makhos_tbc_version(void) {
    return 1;
}

MAKHOS_API void makhos_tbc_set_retain(MakhosTBCSet *set) {
    if (set) atomic_fetch_add_explicit(&set->references, 1, memory_order_relaxed);
}

MAKHOS_API void makhos_tbc_set_release(MakhosTBCSet *set) {
    if (set && atomic_fetch_sub_explicit(&set->references, 1, memory_order_acq_rel) == 1) {
        for (uint32_t i = 0; i < set->signature_count; i++)
            tbc_unmap(&set->signatures[i]);
        for (uint32_t i = 0; i < set->lazy7_count; i++)
            tbc_unmap(&set->lazy7_sigs[i]);
        free(set->comp7);
        makhos_os_mutex_destroy(&set->lazy7_lock);
#if MAKHOS_SPEEDPACK_V3
        free(set->rank_delta);
#else
        free(set->completions);
#endif
        free(set);
    }
}

/*
 * Map every signature of 2..max_pieces pieces from directory (UTF-8).  On
 * failure *failed_key names the material (count key, -1 when none) and every
 * resource is released.  The caller owns one reference on success.
 */
MAKHOS_API int32_t makhos_tbc_set_open(const char *directory, uint32_t max_pieces,
                                       MakhosTBCSet **output, int32_t *failed_key) {
    if (failed_key) *failed_key = -1;
    if (!output) return MK_EG_INVALID;
    *output = NULL;
    if (!directory || !directory[0] || max_pieces < 2 || max_pieces > TBC_MAX_PIECES) {
        return MK_EG_INVALID;
    }
    size_t length = strlen(directory);
    if (length > 4000) return MK_EG_INVALID;
    MakhosTBCSet *set = calloc(1, sizeof(*set));
    if (!set) return MK_EG_NO_MEMORY;
    atomic_init(&set->references, 1);
    makhos_os_mutex_init(&set->lazy7_lock);
    memcpy(set->directory, directory, length + 1U);
    set->max_pieces = max_pieces;
    int status = tbc_prepare_completions(set);
    if (status) {
        makhos_tbc_set_release(set);
        return status;
    }
    char *path = malloc(length + 32);
    if (!path) {
        makhos_tbc_set_release(set);
        return MK_EG_NO_MEMORY;
    }
    for (uint32_t pieces = 2; pieces <= max_pieces; pieces++)
        for (uint32_t bm = 0; bm <= pieces; bm++)
            for (uint32_t bk = 0; bk <= pieces - bm; bk++)
                for (uint32_t rm = 0; rm <= pieces - bm - bk; rm++) {
                    uint32_t rk = pieces - bm - bk - rm;
                    if (bm + bk == 0 || rm + rk == 0) continue;
                    if (set->signature_count >= TBC_MAX_SIGNATURES) {
                        status = MK_EG_INVALID;
                        goto fail;
                    }
                    TbcSignature *signature = &set->signatures[set->signature_count];
                    signature->counts[0] = (uint8_t)bm;
                    signature->counts[1] = (uint8_t)bk;
                    signature->counts[2] = (uint8_t)rm;
                    signature->counts[3] = (uint8_t)rk;
                    signature->pieces = pieces;
                    if (failed_key) *failed_key = (int32_t)tbc_count_key(signature->counts);
                    char last = directory[length - 1];
                    snprintf(path, length + 32, "%s%stbc_%u%u%u%u.bin", directory,
                             (last == '/' || last == '\\') ? "" : "/", bm, bk, rm, rk);
                    status = tbc_map(path, signature);
                    if (status) goto fail;
                    set->signature_count++;
                    status = tbc_check_header(set, signature);
                    if (status) goto fail;
                    set->index[tbc_count_key(signature->counts)] = (uint8_t)set->signature_count;
                }
    free(path);
    if (failed_key) *failed_key = -1;
    *output = set;
    return MK_EG_OK;
fail:
    free(path);
    makhos_tbc_set_release(set);
    return status;
}

MAKHOS_API uint32_t makhos_tbc_set_signature_count(const MakhosTBCSet *set) {
    return set ? set->signature_count : 0;
}

MAKHOS_API int32_t makhos_tbc_set_signature_info(const MakhosTBCSet *set, uint32_t index,
                                                 MakhosTBCInfo *output) {
    if (!set || !output || index >= set->signature_count ||
        output->struct_size != sizeof(*output) || output->version != MAKHOS_ENDGAME_API_V1) {
        return MK_EG_INVALID;
    }
    const TbcSignature *signature = &set->signatures[index];
    memcpy(output->counts, signature->counts, 4);
    output->pieces = signature->pieces;
    output->max_distance = signature->max_distance;
    output->verified = signature->verified;
    output->rule_flags = TBC_RULE_FLAGS;
    output->boards = signature->boards;
    output->positions = signature->positions;
    output->wins = signature->wins;
    output->draws = signature->draws;
    output->losses = signature->losses;
    output->payload_fnv1a64 = signature->payload_fnv1a64;
    output->file_bytes = signature->file_bytes;
    return MK_EG_OK;
}

/*
 * Scan one payload: FNV-1a 64 must match the header, and the W/D/L counts
 * and the largest distance it holds must equal the header's.  Different
 * indices may be verified concurrently; one index from one thread at a time.
 */
MAKHOS_API int32_t makhos_tbc_set_verify(MakhosTBCSet *set, uint32_t index) {
    if (!set || index >= set->signature_count) return MK_EG_INVALID;
    TbcSignature *signature = &set->signatures[index];
    const uint8_t *payload = signature->data + TBC_HEADER_BYTES;
    uint64_t checksum = UINT64_C(1469598103934665603);
    uint64_t wins = 0, losses = 0;
    uint32_t largest = 0;
    for (uint64_t i = 0; i < signature->positions; i++) {
        uint8_t low = payload[i * 2], high = payload[i * 2 + 1];
        checksum = (checksum ^ low) * UINT64_C(1099511628211);
        checksum = (checksum ^ high) * UINT64_C(1099511628211);
        uint32_t code = (uint32_t)low | ((uint32_t)high << 8);
        if (code) {
            uint32_t distance = code - 1;
            if (distance & 1u)
                wins++;
            else
                losses++;
            if (distance > largest) largest = distance;
        }
    }
    if (checksum != signature->payload_fnv1a64 || wins != signature->wins ||
        losses != signature->losses || largest != signature->max_distance) {
        return MK_EG_CORRUPT;
    }
    signature->verified = 1;
    return MK_EG_OK;
}

/*
 * Exact clockless value for the side to move: outcome +1/0/-1 and, for a
 * win or loss, the plies to the end of the game with best play (distance -1
 * for a draw).  A side to move without pieces has lost (distance 0).
 */
MAKHOS_API int32_t makhos_tbc_set_probe(const MakhosTBSet *opaque, const MakhosEndgamePosition *p,
                                        MakhosTBProbe *out) {
    const MakhosTBCSet *set = (const MakhosTBCSet *)(const void *)opaque;
    if (!set || !p || !out || out->struct_size != sizeof(*out) ||
        out->version != MAKHOS_ENDGAME_API_V1) {
        return MK_EG_INVALID;
    }
    uint32_t occupied = p->red | p->black;
    if ((p->red & p->black) || (p->kings & ~occupied) || (p->turn != RED && p->turn != BLACK)) {
        return MK_EG_INVALID;
    }
#if MAKHOS_SPEEDPACK_V3
    uint32_t bm_bits = p->black & ~p->kings;
    uint32_t bk_bits = p->black & p->kings;
    uint32_t rm_bits = p->red & ~p->kings;
    uint32_t rk_bits = p->red & p->kings;
    uint32_t bm = (uint32_t)native_count_bits(bm_bits);
    uint32_t bk = (uint32_t)native_count_bits(bk_bits);
    uint32_t rm = (uint32_t)native_count_bits(rm_bits);
    uint32_t rk = (uint32_t)native_count_bits(rk_bits);
    uint32_t pieces = bm + bk + rm + rk;
    uint32_t own = p->turn == BLACK ? (bm + bk) : (rm + rk);
    if (own == 0u) {
        out->outcome = -1;
        out->distance = 0;
        out->material_count = pieces;
        out->progress = 0;
        return MK_EG_OK;
    }
    if (own == pieces) return MK_EG_INVALID; /* the game already ended */
    if (pieces > set->max_pieces) return MK_EG_MISS;
    if ((bm_bits & UINT32_C(0x0000000F)) != 0u || (rm_bits & UINT32_C(0xF0000000)) != 0u) {
        return MK_EG_INVALID;
    }
    uint32_t ckey = ((bm * 7u + bk) * 7u + rm) * 7u + rk;
    uint32_t id = set->index[ckey];
    if (!id) return MK_EG_MISS;
    const TbcSignature *signature = &set->signatures[id - 1];
    uint32_t state = set->state_id[ckey];
    uint64_t rank = 0;
    uint32_t occ = occupied;
    while (occ != 0u) {
        uint32_t square = (uint32_t)pop_lsb(&occ);
        uint32_t bit = UINT32_C(1) << square;
        uint32_t actual = ((p->black & bit) ? 0u : 2u) + ((p->kings & bit) ? 1u : 0u);
        rank += (uint64_t)set->rank_delta[state][square][actual];
        state = set->state_dec[state][actual];
    }
#else
    uint32_t pieces = (uint32_t)native_count_bits(occupied);
    uint32_t own = (uint32_t)native_count_bits(p->turn == BLACK ? p->black : p->red);
    if (own == 0) {
        out->outcome = -1;
        out->distance = 0;
        out->material_count = pieces;
        out->progress = 0;
        return MK_EG_OK;
    }
    if (own == pieces) return MK_EG_INVALID; /* the game already ended */
    if (pieces > set->max_pieces) return MK_EG_MISS;
    uint8_t types[32], counts[4] = {0, 0, 0, 0};
    for (uint32_t square = 0; square < 32; square++) {
        uint32_t bit = UINT32_C(1) << square;
        if (!(occupied & bit)) {
            types[square] = 4;
            continue;
        }
        uint32_t type = ((p->black & bit) ? 0u : 2u) + ((p->kings & bit) ? 1u : 0u);
        if (!tbc_allowed(type, square)) return MK_EG_INVALID;
        types[square] = (uint8_t)type;
        counts[type]++;
    }
    uint32_t id = set->index[tbc_count_key(counts)];
    if (!id) return MK_EG_MISS;
    const TbcSignature *signature = &set->signatures[id - 1];
    uint64_t rank = 0;
    for (uint32_t square = 0; square < 32; square++) {
        uint32_t actual = types[square];
        if (actual == 4) continue;
        rank += tbc_completion(set, square + 1, counts);
        for (uint32_t type = 0; type < actual; type++) {
            if (counts[type] && tbc_allowed(type, square)) {
                counts[type]--;
                rank += tbc_completion(set, square + 1, counts);
                counts[type]++;
            }
        }
        counts[actual]--;
    }
#endif
    if (rank >= signature->boards) return MK_EG_CORRUPT;
    uint64_t offset = TBC_HEADER_BYTES + (rank * 2 + (p->turn == BLACK ? 1u : 0u)) * 2;
    uint32_t code =
        (uint32_t)signature->data[offset] | ((uint32_t)signature->data[offset + 1] << 8);
    out->material_count = pieces;
    out->progress = 0;
    if (code == 0) {
        out->outcome = 0;
        out->distance = -1;
        return MK_EG_OK;
    }
    uint32_t distance = code - 1;
    if (distance > signature->max_distance) return MK_EG_CORRUPT;
    out->outcome = (distance & 1u) ? 1 : -1;
    out->distance = (int32_t)distance;
    return MK_EG_OK;
}

static inline uint32_t tbc7_count_key(const uint8_t c[4]) {
    return ((c[0] * 8u + c[1]) * 8u + c[2]) * 8u + c[3];
}

static int tbc7_ensure_completions(MakhosTBCSet *set) {
    if (set->comp7 != NULL) return MK_EG_OK;
    uint64_t *comp = calloc(33u * TBC7_COUNT_KEYS, sizeof(uint64_t));
    if (!comp) return MK_EG_NO_MEMORY;
    comp[32u * TBC7_COUNT_KEYS] = 1u;
    for (int square = 31; square >= 0; square--) {
        for (uint8_t bm = 0; bm <= 7; bm++)
            for (uint8_t bk = 0; bk <= 7 - bm; bk++)
                for (uint8_t rm = 0; rm <= 7 - bm - bk; rm++)
                    for (uint8_t rk = 0; rk <= 7 - bm - bk - rm; rk++) {
                        uint8_t c[4] = {bm, bk, rm, rk};
                        uint64_t val =
                            comp[((uint32_t)square + 1u) * TBC7_COUNT_KEYS + tbc7_count_key(c)];
                        for (uint32_t type = 0; type < 4; type++) {
                            if (c[type] && tbc_allowed(type, (uint32_t)square)) {
                                c[type]--;
                                val += comp[((uint32_t)square + 1u) * TBC7_COUNT_KEYS +
                                            tbc7_count_key(c)];
                                c[type]++;
                            }
                        }
                        comp[(uint32_t)square * TBC7_COUNT_KEYS + tbc7_count_key(c)] = val;
                    }
    }
    set->comp7 = comp;
    return MK_EG_OK;
}

static int tbc7_check_header(const MakhosTBCSet *set, TbcSignature *signature) {
    const uint8_t *p = signature->data;
    uint64_t boards = set->comp7[tbc7_count_key(signature->counts)];
    uint64_t positions = boards * 2u;
    uint64_t wins = tbc_u64(p + 40), draws = tbc_u64(p + 48), losses = tbc_u64(p + 56);
    uint32_t max_distance = tbc_u32(p + 64);
    if (memcmp(p, TBC_MAGIC, 8) != 0 || tbc_u32(p + 8) != TBC_VERSION || tbc_u32(p + 12) != 2u ||
        memcmp(p + 16, signature->counts, 4) != 0 || tbc_u32(p + 20) != 7u ||
        tbc_u64(p + 24) != boards || tbc_u64(p + 32) != positions ||
        tbc_u32(p + 68) != TBC_RULE_FLAGS || wins > positions || draws > positions ||
        losses > positions || wins + draws + losses != positions || max_distance > 65534u ||
        signature->file_bytes != TBC_HEADER_BYTES + positions * 2u) {
        return MK_EG_CORRUPT;
    }
    signature->boards = boards;
    signature->positions = positions;
    signature->wins = wins;
    signature->draws = draws;
    signature->losses = losses;
    signature->max_distance = max_distance;
    signature->payload_fnv1a64 = tbc_u64(p + 72);
    return MK_EG_OK;
}

/*
 * Root-only probe supporting 2..6p (via eager set) and lazy on-demand 7p DTM
 * files (`<dir>/tbc_<bm><bk><rm><rk>.bin`). Never called inside search, so
 * 7-piece tables incur 0% RAM/L2/NPS cost during tree search.
 */
MAKHOS_API int32_t makhos_tbc_probe_root7(MakhosTBSet *opaque, const MakhosEndgamePosition *p,
                                          MakhosTBProbe *out) {
    MakhosTBCSet *set = (MakhosTBCSet *)(void *)opaque;
    if (!set || !p || !out || out->struct_size != sizeof(*out) ||
        out->version != MAKHOS_ENDGAME_API_V1) {
        return MK_EG_INVALID;
    }
    uint32_t occupied = p->red | p->black;
    if ((p->red & p->black) || (p->kings & ~occupied) || (p->turn != RED && p->turn != BLACK)) {
        return MK_EG_INVALID;
    }
    uint32_t bm_bits = p->black & ~p->kings;
    uint32_t bk_bits = p->black & p->kings;
    uint32_t rm_bits = p->red & ~p->kings;
    uint32_t rk_bits = p->red & p->kings;
    uint32_t bm = (uint32_t)native_count_bits(bm_bits);
    uint32_t bk = (uint32_t)native_count_bits(bk_bits);
    uint32_t rm = (uint32_t)native_count_bits(rm_bits);
    uint32_t rk = (uint32_t)native_count_bits(rk_bits);
    uint32_t pieces = bm + bk + rm + rk;
    if (pieces <= 6u) {
        return makhos_tbc_set_probe(opaque, p, out);
    }
    if (pieces != 7u || bm + bk == 0u || rm + rk == 0u) {
        return MK_EG_MISS;
    }
    if ((bm_bits & UINT32_C(0x0000000F)) != 0u || (rm_bits & UINT32_C(0xF0000000)) != 0u) {
        return MK_EG_INVALID;
    }
    uint8_t counts[4] = {(uint8_t)bm, (uint8_t)bk, (uint8_t)rm, (uint8_t)rk};
    uint32_t key7 = tbc7_count_key(counts);

    makhos_os_mutex_lock(&set->lazy7_lock);
    uint8_t slot = set->lazy7_index[key7];
    if (slot == TBC7_SLOT_UNPROBED) {
        int st = tbc7_ensure_completions(set);
        if (st != MK_EG_OK || set->lazy7_count >= TBC7_MAX_SIGNATURES) {
            makhos_os_mutex_unlock(&set->lazy7_lock);
            return st != MK_EG_OK ? st : MK_EG_MISS;
        }
        char path[4128];
        size_t dlen = strlen(set->directory);
        char last = dlen > 0u ? set->directory[dlen - 1u] : '\0';
        snprintf(path, sizeof(path), "%s%stbc_%u%u%u%u.bin", set->directory,
                 (last == '/' || last == '\\') ? "" : "/", bm, bk, rm, rk);
        TbcSignature *sig = &set->lazy7_sigs[set->lazy7_count];
        memset(sig, 0, sizeof(*sig));
        memcpy(sig->counts, counts, 4);
        sig->pieces = 7u;
        st = tbc_map(path, sig);
        if (st == MK_EG_IO) {
            set->lazy7_index[key7] = TBC7_SLOT_MISSING;
            makhos_os_mutex_unlock(&set->lazy7_lock);
            return MK_EG_MISS;
        }
        if (st != MK_EG_OK) {
            makhos_os_mutex_unlock(&set->lazy7_lock);
            return st;
        }
        st = tbc7_check_header(set, sig);
        if (st != MK_EG_OK) {
            tbc_unmap(sig);
            set->lazy7_index[key7] = TBC7_SLOT_MISSING;
            makhos_os_mutex_unlock(&set->lazy7_lock);
            return st;
        }
        set->lazy7_count++;
        slot = (uint8_t)set->lazy7_count;
        set->lazy7_index[key7] = slot;
    }
    if (slot == TBC7_SLOT_MISSING) {
        makhos_os_mutex_unlock(&set->lazy7_lock);
        return MK_EG_MISS;
    }
    const TbcSignature *signature = &set->lazy7_sigs[slot - 1u];
    const uint64_t *comp7 = set->comp7;
    makhos_os_mutex_unlock(&set->lazy7_lock);

    uint64_t rank = 0;
    uint32_t occ = occupied;
    while (occ != 0u) {
        uint32_t square = (uint32_t)pop_lsb(&occ);
        uint32_t bit = UINT32_C(1) << square;
        uint32_t actual = ((p->black & bit) ? 0u : 2u) + ((p->kings & bit) ? 1u : 0u);
        rank += comp7[(square + 1u) * TBC7_COUNT_KEYS + tbc7_count_key(counts)];
        for (uint32_t type = 0; type < actual; type++) {
            if (counts[type] && tbc_allowed(type, square)) {
                counts[type]--;
                rank += comp7[(square + 1u) * TBC7_COUNT_KEYS + tbc7_count_key(counts)];
                counts[type]++;
            }
        }
        counts[actual]--;
    }
    if (rank >= signature->boards) return MK_EG_CORRUPT;
    uint64_t offset = TBC_HEADER_BYTES + (rank * 2u + (p->turn == BLACK ? 1u : 0u)) * 2u;
    uint32_t code =
        (uint32_t)signature->data[offset] | ((uint32_t)signature->data[offset + 1u] << 8);
    out->material_count = 7u;
    out->progress = 0;
    if (code == 0u) {
        out->outcome = 0;
        out->distance = -1;
        return MK_EG_OK;
    }
    uint32_t distance = code - 1u;
    if (distance > signature->max_distance) return MK_EG_CORRUPT;
    out->outcome = (distance & 1u) ? 1 : -1;
    out->distance = (int32_t)distance;
    return MK_EG_OK;
}
