/* Search position identity, clock rules and compact move conversions. */

static int native_count_bits(uint32_t bits) {
#if (defined(__clang__) || defined(__GNUC__))
    return __builtin_popcount(bits);
#elif defined(_MSC_VER)
    return (int)__popcnt(bits);
#else
    return __builtin_popcount(bits);
#endif
}

static bool same_search_position(Position left, Position right) {
    return left.red == right.red && left.black == right.black && left.kings == right.kings &&
           left.turn == right.turn;
}

static inline bool same_search_position_ptr(const Position *left, const Position *right) {
    return left->red == right->red && left->black == right->black && left->kings == right->kings &&
           left->turn == right->turn;
}

static inline bool same_history_entry_ptr(const MakhosHistoryEntry *entry,
                                          const Position *position) {
    return entry->red == position->red && entry->black == position->black &&
           entry->kings == position->kings && entry->turn == position->turn;
}

/* The clock rule is off for this search (MAKHOS_NO_PROGRESS_OFF). */
static inline bool search_clock_off(const NativeSearchContext *context) {
    return context->no_progress_plies == MAKHOS_NO_PROGRESS_OFF;
}

/* Draw by the rules of this search besides repetition: the no-progress clock.
 * With the clock off (MAKHOS_NO_PROGRESS_OFF, 255) no line reaches it, because
 * the clock-horizon leaf (search_clock_horizon) comes first.
 * One king against one king is an ordinary position under both rules. */
static inline bool search_rules_draw(const NativeSearchContext *context, Position position) {
    return position.reversible_plies >= context->no_progress_plies;
}

/* Clock off: a line this many quiet plies deep ends as a leaf. */
static inline bool search_clock_horizon(const NativeSearchContext *context, Position position) {
    return search_clock_off(context) &&
           position.reversible_plies >= MAKHOS_NO_PROGRESS_OFF_LINE_HORIZON;
}

static inline bool search_rules_draw_ptr(const NativeSearchContext *context,
                                         const Position *position) {
    return position->reversible_plies >= context->no_progress_plies;
}

static inline bool search_clock_horizon_ptr(const NativeSearchContext *context,
                                            const Position *position) {
    return search_clock_off(context) &&
           position->reversible_plies >= MAKHOS_NO_PROGRESS_OFF_LINE_HORIZON;
}

static bool same_move(const Move *left, const Move *right) {
    return left->path_len == right->path_len && left->capture_count == right->capture_count &&
           left->promotes == right->promotes &&
           memcmp(left->path, right->path, left->path_len) == 0 &&
           memcmp(left->captured, right->captured, left->capture_count) == 0;
}

static bool same_packed_killer(const Move *move, const MakhosPackedMove *packed) {
    return move->path_len == packed->path_len && move->capture_count == packed->capture_count &&
           move->promotes == packed->promotes &&
           memcmp(move->path, packed->path, move->path_len) == 0 &&
           memcmp(move->captured, packed->captured, move->capture_count) == 0;
}

static void compact_tt_move(NativeCompactMove *output, const Move *move) {
    memset(output, 0, sizeof(*output));
    uint8_t low_path_count = move->path_len < 12 ? move->path_len : 12;
    for (uint8_t index = 0; index < low_path_count; ++index) {
        output->path_low |= (uint64_t)(move->path[index] & 31) << (index * 5);
    }
    for (uint8_t index = 12; index < move->path_len; ++index) {
        output->path_high_meta |= (uint32_t)(move->path[index] & 31) << ((index - 12) * 5);
    }
    uint8_t low_capture_count = move->capture_count < 12 ? move->capture_count : 12;
    for (uint8_t index = 0; index < low_capture_count; ++index) {
        output->captured_low |= (uint64_t)(move->captured[index] & 31) << (index * 5);
    }
    for (uint8_t index = 12; index < move->capture_count; ++index) {
        output->captured_high_meta |= (uint32_t)(move->captured[index] & 31) << ((index - 12) * 5);
    }
    output->path_high_meta |= (uint32_t)move->path_len << 25;
    output->path_high_meta |= (uint32_t)(move->promotes != 0) << 30;
    output->captured_high_meta |= (uint32_t)move->capture_count << 20;
}

static bool same_compact_tt_move(const Move *move, const NativeCompactMove *compact) {
    uint8_t path_len = (uint8_t)((compact->path_high_meta >> 25) & 31);
    uint8_t capture_count = (uint8_t)((compact->captured_high_meta >> 20) & 31);
    uint8_t promotes = (uint8_t)((compact->path_high_meta >> 30) & 1);
    if (move->path_len != path_len || move->capture_count != capture_count ||
        move->promotes != promotes) {
        return false;
    }
    for (uint8_t index = 0; index < move->path_len; ++index) {
        uint8_t square = index < 12
                             ? (uint8_t)((compact->path_low >> (index * 5)) & 31)
                             : (uint8_t)((compact->path_high_meta >> ((index - 12) * 5)) & 31);
        if (move->path[index] != square) return false;
    }
    for (uint8_t index = 0; index < move->capture_count; ++index) {
        uint8_t square = index < 12
                             ? (uint8_t)((compact->captured_low >> (index * 5)) & 31)
                             : (uint8_t)((compact->captured_high_meta >> ((index - 12) * 5)) & 31);
        if (move->captured[index] != square) return false;
    }
    return true;
}

static void expand_compact_tt_move(Move *output, const NativeCompactMove *compact) {
    memset(&output->next, 0, sizeof(output->next));
    output->path_len = (uint8_t)((compact->path_high_meta >> 25) & 31);
    output->capture_count = (uint8_t)((compact->captured_high_meta >> 20) & 31);
    output->promotes = (uint8_t)((compact->path_high_meta >> 30) & 1);
    uint8_t low_path_count = output->path_len < 12 ? output->path_len : 12;
    for (uint8_t index = 0; index < low_path_count; ++index) {
        output->path[index] = (uint8_t)((compact->path_low >> (index * 5)) & 31);
    }
    for (uint8_t index = 12; index < output->path_len; ++index) {
        output->path[index] = (uint8_t)((compact->path_high_meta >> ((index - 12) * 5)) & 31);
    }
    uint8_t low_capture_count = output->capture_count < 12 ? output->capture_count : 12;
    for (uint8_t index = 0; index < low_capture_count; ++index) {
        output->captured[index] = (uint8_t)((compact->captured_low >> (index * 5)) & 31);
    }
    for (uint8_t index = 12; index < output->capture_count; ++index) {
        output->captured[index] =
            (uint8_t)((compact->captured_high_meta >> ((index - 12) * 5)) & 31);
    }
}
