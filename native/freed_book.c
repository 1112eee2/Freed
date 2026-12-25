/*
 * Pure C17 Opening Book loader & prober for `freed-doe-book-v1`.
 */
#define _CRT_SECURE_NO_WARNINGS
#include "freed_book.h"
#include "freed_inflate.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#define FREED_BOOK_MAX_BYTES (128U * 1024U * 1024U)
#define FREED_BOOK_MIN_DEPTH 14
#define FREED_BOOK_SHARP_MARGIN_CP 6
#define FREED_BOOK_MIN_SAFE_CP (-15)

typedef struct {
    char move_text[96];
    int32_t mm;
    int32_t depth;
    int32_t sub;
    double sh;
} BookMoveItem;

typedef struct {
    char *key;
    uint64_t hash;
    BookMoveItem *items;
    size_t count;
} BookSlot;

struct FreedBook {
    char *path;
    BookSlot *slots;
    size_t capacity;
    size_t count;
};

static uint64_t fnv1a_str(const char *s) {
    uint64_t h = UINT64_C(14695981039346656037);
    while (*s != '\0') {
        h ^= (uint64_t)(unsigned char)*s++;
        h *= UINT64_C(1099511628211);
    }
    return h;
}

static uint64_t splitmix64_next(uint64_t *state) {
    uint64_t z = (*state += UINT64_C(0x9E3779B97F4A7C15));
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}

static double rng_uniform01(uint64_t *state) {
    return (double)(splitmix64_next(state) >> 11) * (1.0 / 9007199254740992.0);
}

static void book_set_err(char *err, size_t err_size, const char *msg) {
    if (err != NULL && err_size > 0U) {
        snprintf(err, err_size, "%s", msg);
    }
}

void freed_format_position(Position pos, char *buf, size_t buf_size) {
    if (buf == NULL || buf_size == 0U) return;
    size_t off = 0U;
    int n = snprintf(buf, buf_size, "%c", pos.turn == BLACK ? 'B' : 'R');
    if (n < 0 || (size_t)n >= buf_size) {
        buf[0] = '\0';
        return;
    }
    off = (size_t)n;

    struct {
        const char *prefix;
        uint32_t mask;
    } groups[4] = {
        {"BM", pos.black & ~pos.kings},
        {"BK", pos.black & pos.kings},
        {"RM", pos.red & ~pos.kings},
        {"RK", pos.red & pos.kings},
    };
    for (int g = 0; g < 4; ++g) {
        uint32_t bits = groups[g].mask;
        if (bits == 0U) continue;
        n = snprintf(buf + off, buf_size - off, ":%s", groups[g].prefix);
        if (n < 0 || (size_t)n >= buf_size - off) break;
        off += (size_t)n;
        bool first = true;
        for (int sq = 0; sq < 32; ++sq) {
            if ((bits & (UINT32_C(1) << sq)) == 0U) continue;
            n = snprintf(buf + off, buf_size - off, "%s%d", first ? "" : ",", sq + 1);
            if (n < 0 || (size_t)n >= buf_size - off) break;
            off += (size_t)n;
            first = false;
        }
    }
}

static void format_path_bytes(const uint8_t *path, uint8_t path_len, uint8_t capture_count,
                              char *buf, size_t buf_size) {
    if (buf == NULL || buf_size == 0U) return;
    size_t off = 0U;
    char sep = capture_count > 0U ? 'x' : '-';
    buf[0] = '\0';
    for (uint8_t i = 0U; i < path_len && off < buf_size; ++i) {
        int n = snprintf(buf + off, buf_size - off, "%s%u", i == 0U ? "" : (sep == 'x' ? "x" : "-"),
                         (unsigned)path[i] + 1U);
        if (n < 0 || (size_t)n >= buf_size - off) break;
        off += (size_t)n;
    }
}

void freed_format_move(const Move *move, char *buf, size_t buf_size) {
    if (move == NULL) {
        if (buf != NULL && buf_size > 0U) buf[0] = '\0';
        return;
    }
    format_path_bytes(move->path, move->path_len, move->capture_count, buf, buf_size);
}

void freed_format_packed_move(const MakhosPackedMove *move, char *buf, size_t buf_size) {
    if (move == NULL) {
        if (buf != NULL && buf_size > 0U) buf[0] = '\0';
        return;
    }
    format_path_bytes(move->path, move->path_len, move->capture_count, buf, buf_size);
}

bool freed_book_parse_mode(const char *text, FreedBookMode *out) {
    if (text == NULL || out == NULL) return false;
    if (strcmp(text, "safe") == 0) {
        *out = FREED_BOOK_SAFE;
        return true;
    }
    if (strcmp(text, "sharp") == 0) {
        *out = FREED_BOOK_SHARP;
        return true;
    }
    if (strcmp(text, "sharp-varied") == 0) {
        *out = FREED_BOOK_SHARP_VARIED;
        return true;
    }
    return false;
}

const char *freed_book_mode_name(FreedBookMode mode) {
    switch (mode) {
    case FREED_BOOK_SAFE:
        return "safe";
    case FREED_BOOK_SHARP:
        return "sharp";
    default:
        return "sharp-varied";
    }
}

/* ---------------- Minimal strict JSON cursor parser ---------------- */
typedef struct {
    const char *p;
    const char *end;
} JsonCursor;

static void json_skip_ws(JsonCursor *j) {
    while (j->p < j->end) {
        unsigned char c = (unsigned char)*j->p;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++j->p;
        } else {
            break;
        }
    }
}

static bool json_expect(JsonCursor *j, char ch) {
    json_skip_ws(j);
    if (j->p >= j->end || *j->p != ch) return false;
    ++j->p;
    return true;
}

static bool json_parse_string(JsonCursor *j, char *out, size_t out_cap, size_t *out_len) {
    json_skip_ws(j);
    if (j->p >= j->end || *j->p != '"') return false;
    ++j->p;
    size_t n = 0U;
    while (j->p < j->end) {
        char c = *j->p++;
        if (c == '"') {
            if (out != NULL && out_cap > 0U) out[n < out_cap ? n : out_cap - 1U] = '\0';
            if (out_len != NULL) *out_len = n;
            return true;
        }
        if (c == '\\') {
            if (j->p >= j->end) return false;
            char esc = *j->p++;
            switch (esc) {
            case '"':
            case '\\':
            case '/':
                c = esc;
                break;
            case 'b':
                c = '\b';
                break;
            case 'f':
                c = '\f';
                break;
            case 'n':
                c = '\n';
                break;
            case 'r':
                c = '\r';
                break;
            case 't':
                c = '\t';
                break;
            case 'u':
                if (j->end - j->p < 4) return false;
                j->p += 4;
                c = '?';
                break;
            default:
                return false;
            }
        }
        if (out != NULL && n + 1U < out_cap) {
            out[n] = c;
        }
        ++n;
    }
    return false;
}

static bool json_parse_number(JsonCursor *j, double *out_num) {
    json_skip_ws(j);
    if (j->p >= j->end) return false;
    char *endptr = NULL;
    double v = strtod(j->p, &endptr);
    if (endptr == j->p || endptr > j->end || !isfinite(v)) return false;
    j->p = endptr;
    if (out_num != NULL) *out_num = v;
    return true;
}

static bool json_skip_value(JsonCursor *j, int depth) {
    if (depth > 64) return false;
    json_skip_ws(j);
    if (j->p >= j->end) return false;
    char c = *j->p;
    if (c == '"') return json_parse_string(j, NULL, 0U, NULL);
    if (c == '{') {
        ++j->p;
        json_skip_ws(j);
        if (j->p < j->end && *j->p == '}') {
            ++j->p;
            return true;
        }
        for (;;) {
            if (!json_parse_string(j, NULL, 0U, NULL)) return false;
            if (!json_expect(j, ':')) return false;
            if (!json_skip_value(j, depth + 1)) return false;
            json_skip_ws(j);
            if (j->p < j->end && *j->p == ',') {
                ++j->p;
                continue;
            }
            return json_expect(j, '}');
        }
    }
    if (c == '[') {
        ++j->p;
        json_skip_ws(j);
        if (j->p < j->end && *j->p == ']') {
            ++j->p;
            return true;
        }
        for (;;) {
            if (!json_skip_value(j, depth + 1)) return false;
            json_skip_ws(j);
            if (j->p < j->end && *j->p == ',') {
                ++j->p;
                continue;
            }
            return json_expect(j, ']');
        }
    }
    if (c == 't' && j->end - j->p >= 4 && memcmp(j->p, "true", 4) == 0) {
        j->p += 4;
        return true;
    }
    if (c == 'f' && j->end - j->p >= 5 && memcmp(j->p, "false", 5) == 0) {
        j->p += 5;
        return true;
    }
    if (c == 'n' && j->end - j->p >= 4 && memcmp(j->p, "null", 4) == 0) {
        j->p += 4;
        return true;
    }
    return json_parse_number(j, NULL);
}

static bool book_grow(FreedBook *book, size_t new_cap) {
    BookSlot *next = calloc(new_cap, sizeof(*next));
    if (next == NULL) return false;
    size_t mask = new_cap - 1U;
    for (size_t i = 0U; i < book->capacity; ++i) {
        if (book->slots[i].key == NULL) continue;
        size_t idx = (size_t)book->slots[i].hash & mask;
        while (next[idx].key != NULL)
            idx = (idx + 1U) & mask;
        next[idx] = book->slots[i];
    }
    free(book->slots);
    book->slots = next;
    book->capacity = new_cap;
    return true;
}

static bool book_insert(FreedBook *book, const char *key, BookMoveItem *items, size_t count) {
    if (book->capacity == 0U || (book->count + 1U) * 10U >= book->capacity * 7U) {
        size_t new_cap = book->capacity == 0U ? 1024U : book->capacity * 2U;
        if (!book_grow(book, new_cap)) return false;
    }
    uint64_t h = fnv1a_str(key);
    size_t mask = book->capacity - 1U;
    size_t idx = (size_t)h & mask;
    while (book->slots[idx].key != NULL) {
        if (book->slots[idx].hash == h && strcmp(book->slots[idx].key, key) == 0) {
            free(book->slots[idx].items);
            book->slots[idx].items = items;
            book->slots[idx].count = count;
            return true;
        }
        idx = (idx + 1U) & mask;
    }
    size_t klen = strlen(key);
    char *kcopy = malloc(klen + 1U);
    if (kcopy == NULL) return false;
    memcpy(kcopy, key, klen + 1U);
    book->slots[idx].key = kcopy;
    book->slots[idx].hash = h;
    book->slots[idx].items = items;
    book->slots[idx].count = count;
    book->count++;
    return true;
}

static bool parse_move_object(JsonCursor *j, BookMoveItem *item) {
    memset(item, 0, sizeof(*item));
    if (!json_expect(j, '{')) return false;
    json_skip_ws(j);
    if (j->p < j->end && *j->p == '}') {
        ++j->p;
        return true;
    }
    for (;;) {
        char k[64];
        if (!json_parse_string(j, k, sizeof(k), NULL)) return false;
        if (!json_expect(j, ':')) return false;
        if (strcmp(k, "m") == 0) {
            if (!json_parse_string(j, item->move_text, sizeof(item->move_text), NULL)) {
                return false;
            }
        } else if (strcmp(k, "mm") == 0) {
            double v = 0.0;
            if (!json_parse_number(j, &v)) return false;
            item->mm = (int32_t)v;
        } else if (strcmp(k, "d") == 0) {
            double v = 0.0;
            if (!json_parse_number(j, &v)) return false;
            item->depth = (int32_t)v;
        } else if (strcmp(k, "sub") == 0) {
            double v = 0.0;
            if (!json_parse_number(j, &v)) return false;
            item->sub = (int32_t)v;
        } else if (strcmp(k, "sh") == 0) {
            double v = 0.0;
            if (!json_parse_number(j, &v)) return false;
            item->sh = v;
        } else {
            if (!json_skip_value(j, 2)) return false;
        }
        json_skip_ws(j);
        if (j->p < j->end && *j->p == ',') {
            ++j->p;
            continue;
        }
        return json_expect(j, '}');
    }
}

static bool parse_entries(JsonCursor *j, FreedBook *book) {
    if (!json_expect(j, '{')) return false;
    json_skip_ws(j);
    if (j->p < j->end && *j->p == '}') {
        ++j->p;
        return true;
    }
    for (;;) {
        char pos_key[256];
        if (!json_parse_string(j, pos_key, sizeof(pos_key), NULL)) return false;
        if (!json_expect(j, ':')) return false;
        if (!json_expect(j, '[')) return false;

        BookMoveItem *items = NULL;
        size_t count = 0U;
        size_t cap = 0U;
        json_skip_ws(j);
        if (j->p < j->end && *j->p == ']') {
            ++j->p;
        } else {
            for (;;) {
                BookMoveItem item;
                if (!parse_move_object(j, &item)) {
                    free(items);
                    return false;
                }
                if (count == cap) {
                    size_t next_cap = cap == 0U ? 4U : cap * 2U;
                    BookMoveItem *grown = realloc(items, next_cap * sizeof(*grown));
                    if (grown == NULL) {
                        free(items);
                        return false;
                    }
                    items = grown;
                    cap = next_cap;
                }
                items[count++] = item;
                json_skip_ws(j);
                if (j->p < j->end && *j->p == ',') {
                    ++j->p;
                    continue;
                }
                if (!json_expect(j, ']')) {
                    free(items);
                    return false;
                }
                break;
            }
        }
        if (count > 0U) {
            if (!book_insert(book, pos_key, items, count)) {
                free(items);
                return false;
            }
        } else {
            free(items);
        }
        json_skip_ws(j);
        if (j->p < j->end && *j->p == ',') {
            ++j->p;
            continue;
        }
        return json_expect(j, '}');
    }
}

static FILE *open_book_binary_read(const char *path) {
#if defined(_WIN32)
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (wlen > 0 && wlen <= 4096) {
        wchar_t wpath[4096];
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, wlen) > 0) {
            FILE *wfp = NULL;
            if (_wfopen_s(&wfp, wpath, L"rb") == 0 && wfp != NULL) {
                return wfp;
            }
        }
    }
    FILE *fp = NULL;
    if (fopen_s(&fp, path, "rb") != 0) return NULL;
    return fp;
#else
    return fopen(path, "rb");
#endif
}

static bool read_entire_file(const char *path, uint8_t **out_buf, size_t *out_len) {
    FILE *fp = open_book_binary_read(path);
    if (fp == NULL) return false;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }
    long sz = ftell(fp);
    if (sz < 0 || (uint64_t)sz > FREED_BOOK_MAX_BYTES) {
        fclose(fp);
        return false;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return false;
    }
    uint8_t *buf = malloc((size_t)sz + 1U);
    if (buf == NULL) {
        fclose(fp);
        return false;
    }
    size_t got = sz > 0 ? fread(buf, 1U, (size_t)sz, fp) : 0U;
    fclose(fp);
    if (got != (size_t)sz) {
        free(buf);
        return false;
    }
    buf[got] = '\0';
    *out_buf = buf;
    *out_len = got;
    return true;
}

FreedBook *freed_book_load(const char *path, char *err, size_t err_size) {
    if (path == NULL || path[0] == '\0') {
        book_set_err(err, err_size, "book path is empty");
        return NULL;
    }
    uint8_t *raw = NULL;
    size_t raw_len = 0U;
    if (!read_entire_file(path, &raw, &raw_len)) {
        book_set_err(err, err_size, "unable to read opening book file");
        return NULL;
    }

    uint8_t *json_buf = raw;
    size_t json_len = raw_len;
    if (freed_is_gzip(raw, raw_len)) {
        uint8_t *inflated = NULL;
        size_t inflated_len = 0U;
        int rc =
            freed_gzip_decompress(raw, raw_len, &inflated, &inflated_len, FREED_BOOK_MAX_BYTES);
        free(raw);
        if (rc != FREED_INFLATE_OK) {
            char msg[128];
            snprintf(msg, sizeof(msg), "gzip decompression failed (code %d)", rc);
            book_set_err(err, err_size, msg);
            return NULL;
        }
        json_buf = inflated;
        json_len = inflated_len;
    }

    FreedBook *book = calloc(1U, sizeof(*book));
    if (book == NULL) {
        free(json_buf);
        book_set_err(err, err_size, "out of memory");
        return NULL;
    }
    size_t plen = strlen(path);
    book->path = malloc(plen + 1U);
    if (book->path == NULL) {
        free(json_buf);
        freed_book_free(book);
        book_set_err(err, err_size, "out of memory");
        return NULL;
    }
    memcpy(book->path, path, plen + 1U);

    JsonCursor j = {(const char *)json_buf, (const char *)json_buf + json_len};
    bool ok = json_expect(&j, '{');
    bool format_ok = false;
    bool entries_ok = false;

    if (ok) {
        json_skip_ws(&j);
        if (j.p < j.end && *j.p == '}') {
            ++j.p;
        } else {
            for (;;) {
                char key[64];
                if (!json_parse_string(&j, key, sizeof(key), NULL) || !json_expect(&j, ':')) {
                    ok = false;
                    break;
                }
                if (strcmp(key, "format") == 0) {
                    char fmt[64];
                    if (!json_parse_string(&j, fmt, sizeof(fmt), NULL) ||
                        strcmp(fmt, "freed-doe-book-v1") != 0) {
                        book_set_err(err, err_size, "unsupported opening book format");
                        ok = false;
                        break;
                    }
                    format_ok = true;
                } else if (strcmp(key, "entries") == 0) {
                    if (!parse_entries(&j, book)) {
                        book_set_err(err, err_size, "invalid opening book entries");
                        ok = false;
                        break;
                    }
                    entries_ok = true;
                } else {
                    if (!json_skip_value(&j, 1)) {
                        ok = false;
                        break;
                    }
                }
                json_skip_ws(&j);
                if (j.p < j.end && *j.p == ',') {
                    ++j.p;
                    continue;
                }
                if (!json_expect(&j, '}')) ok = false;
                break;
            }
        }
    }

    free(json_buf);
    if (!ok || !format_ok || !entries_ok) {
        if (err != NULL && err[0] == '\0') {
            book_set_err(err, err_size, "malformed opening book JSON");
        }
        freed_book_free(book);
        return NULL;
    }
    return book;
}

void freed_book_free(FreedBook *book) {
    if (book == NULL) return;
    for (size_t i = 0U; i < book->capacity; ++i) {
        free(book->slots[i].key);
        free(book->slots[i].items);
    }
    free(book->slots);
    free(book->path);
    free(book);
}

size_t freed_book_entry_count(const FreedBook *book) {
    return book == NULL ? 0U : book->count;
}

const char *freed_book_path(const FreedBook *book) {
    return (book == NULL || book->path == NULL) ? "" : book->path;
}

static uint32_t history_count_for(const MakhosHistoryEntry *history, uint32_t count, Position pos) {
    for (uint32_t i = 0U; i < count; ++i) {
        if (history[i].red == pos.red && history[i].black == pos.black &&
            history[i].kings == pos.kings && history[i].turn == pos.turn) {
            return history[i].count;
        }
    }
    return 0U;
}

typedef struct {
    const Move *move;
    const BookMoveItem *item;
    char notation[96];
} ValidBookCandidate;

bool freed_book_probe(const FreedBook *book, Position pos, const MoveList *legal,
                      const MakhosHistoryEntry *history, uint32_t history_count,
                      int repetition_limit, FreedBookMode mode, uint64_t *rng_state,
                      FreedBookProbeResult *out) {
    if (book == NULL || legal == NULL || legal->count == 0U || out == NULL ||
        book->capacity == 0U) {
        return false;
    }
    char key[256];
    freed_format_position(pos, key, sizeof(key));
    uint64_t h = fnv1a_str(key);
    size_t mask = book->capacity - 1U;
    size_t idx = (size_t)h & mask;
    const BookSlot *slot = NULL;
    while (book->slots[idx].key != NULL) {
        if (book->slots[idx].hash == h && strcmp(book->slots[idx].key, key) == 0) {
            slot = &book->slots[idx];
            break;
        }
        idx = (idx + 1U) & mask;
    }
    if (slot == NULL || slot->count == 0U) return false;

    ValidBookCandidate *valid = calloc(slot->count, sizeof(*valid));
    if (valid == NULL) return false;
    size_t valid_count = 0U;

    for (size_t i = 0U; i < slot->count; ++i) {
        const BookMoveItem *it = &slot->items[i];
        if (it->depth < FREED_BOOK_MIN_DEPTH) continue;
        const Move *matched = NULL;
        char mv_text[96];
        for (uint32_t m = 0U; m < legal->count; ++m) {
            freed_format_move(&legal->moves[m], mv_text, sizeof(mv_text));
            if (strcmp(mv_text, it->move_text) == 0) {
                matched = &legal->moves[m];
                break;
            }
        }
        if (matched == NULL) continue;
        if (history != NULL && repetition_limit > 0) {
            if ((int)history_count_for(history, history_count, matched->next) + 1 >=
                repetition_limit) {
                continue;
            }
        }
        valid[valid_count].move = matched;
        valid[valid_count].item = it;
        snprintf(valid[valid_count].notation, sizeof(valid[valid_count].notation), "%s", mv_text);
        valid_count++;
    }

    if (valid_count == 0U) {
        free(valid);
        return false;
    }
    int32_t best_mm = valid[0].item->mm;
    for (size_t i = 1U; i < valid_count; ++i) {
        if (valid[i].item->mm > best_mm) best_mm = valid[i].item->mm;
    }
    if (best_mm < FREED_BOOK_MIN_SAFE_CP) {
        free(valid);
        return false;
    }

    /* Filter to expanded moves within sharp margin of best_mm (require_expanded=true). */
    size_t filtered = 0U;
    for (size_t i = 0U; i < valid_count; ++i) {
        if (valid[i].item->sub != 0 && best_mm - valid[i].item->mm <= FREED_BOOK_SHARP_MARGIN_CP &&
            valid[i].item->mm >= FREED_BOOK_MIN_SAFE_CP) {
            valid[filtered++] = valid[i];
        }
    }
    if (filtered == 0U) {
        free(valid);
        return false;
    }
    valid_count = filtered;
    best_mm = valid[0].item->mm;
    for (size_t i = 1U; i < valid_count; ++i) {
        if (valid[i].item->mm > best_mm) best_mm = valid[i].item->mm;
    }

    size_t chosen = 0U;
    if (mode == FREED_BOOK_SHARP_VARIED) {
        if (valid_count > 1U) {
            double total_w = 0.0;
            double *weights = calloc(valid_count, sizeof(*weights));
            if (weights != NULL) {
                for (size_t i = 0U; i < valid_count; ++i) {
                    const BookMoveItem *it = valid[i].item;
                    double base = 15.0 + it->sh;
                    if (base < 1.0) base = 1.0;
                    double w =
                        base * (it->sub != 0 ? 1.4 : 1.0) * pow(0.85, (double)(best_mm - it->mm));
                    weights[i] = w;
                    total_w += w;
                }
                if (total_w > 0.0) {
                    double pick = rng_uniform01(rng_state) * total_w;
                    double acc = 0.0;
                    for (size_t i = 0U; i < valid_count; ++i) {
                        acc += weights[i];
                        if (pick <= acc) {
                            chosen = i;
                            break;
                        }
                    }
                }
                free(weights);
            }
        }
    } else if (mode == FREED_BOOK_SHARP) {
        for (size_t i = 1U; i < valid_count; ++i) {
            const BookMoveItem *a = valid[i].item;
            const BookMoveItem *b = valid[chosen].item;
            if (a->sh > b->sh || (a->sh == b->sh && a->sub > b->sub) ||
                (a->sh == b->sh && a->sub == b->sub && a->mm > b->mm) ||
                (a->sh == b->sh && a->sub == b->sub && a->mm == b->mm && a->depth > b->depth)) {
                chosen = i;
            }
        }
    } else {
        for (size_t i = 1U; i < valid_count; ++i) {
            const BookMoveItem *a = valid[i].item;
            const BookMoveItem *b = valid[chosen].item;
            if (a->mm > b->mm || (a->mm == b->mm && a->sub > b->sub) ||
                (a->mm == b->mm && a->sub == b->sub && a->sh > b->sh) ||
                (a->mm == b->mm && a->sub == b->sub && a->sh == b->sh && a->depth > b->depth)) {
                chosen = i;
            }
        }
    }

    out->move = *valid[chosen].move;
    snprintf(out->notation, sizeof(out->notation), "%s", valid[chosen].notation);
    out->minimax_cp = valid[chosen].item->mm;
    out->depth = valid[chosen].item->depth;
    out->sharp_pressure = valid[chosen].item->sh;
    out->mode_name = freed_book_mode_name(mode);
    out->candidates = (uint32_t)valid_count;
    free(valid);
    return true;
}
