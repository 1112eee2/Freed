/* Transposition table indexing, allocation and synchronized entry access. */

static inline size_t native_tt_index(const NativeSearchContext *context, uint64_t key) {
#if MAKHOS_TT_CLUSTER16
    size_t clusters = context->tt_count >> 2;
    size_t cluster;
#if MAKHOS_NATIVE_LAZY_SMP
    if (!context->tt_power_of_two) {
        cluster = (size_t)(((unsigned __int128)key * (unsigned __int128)clusters) >> 64);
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
        return (size_t)(((unsigned __int128)key * (unsigned __int128)context->tt_count) >> 64);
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

#if defined(_WIN32)
static INIT_ONCE makhos_lp_once = INIT_ONCE_STATIC_INIT;
static size_t makhos_lp_min_bytes = 0U;

static BOOL CALLBACK makhos_init_large_pages_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    SIZE_T min_lp = GetLargePageMinimum();
    if (min_lp == 0U) return TRUE;
    /* Load advapi32 dynamically so static DLL imports stay KERNEL32.dll-only. */
    HMODULE advapi = LoadLibraryA("advapi32.dll");
    if (advapi == NULL) return TRUE;
    typedef BOOL(WINAPI * OpenProcessTokenFn)(HANDLE, DWORD, PHANDLE);
    typedef BOOL(WINAPI * LookupPrivilegeValueAFn)(LPCSTR, LPCSTR, PLUID);
    typedef BOOL(WINAPI * AdjustTokenPrivilegesFn)(HANDLE, BOOL, PTOKEN_PRIVILEGES, DWORD,
                                                   PTOKEN_PRIVILEGES, PDWORD);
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
        if (pOpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
            TOKEN_PRIVILEGES tp;
            memset(&tp, 0, sizeof(tp));
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            if (pLookupPrivilegeValueA(NULL, "SeLockMemoryPrivilege", &tp.Privileges[0].Luid)) {
                SetLastError(0);
                if (pAdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL) &&
                    GetLastError() == ERROR_SUCCESS) {
                    makhos_lp_min_bytes = (size_t)min_lp;
                }
            }
            CloseHandle(token);
        }
    }
    FreeLibrary(advapi);
    return TRUE;
}

static void *alloc_tt_large_or_aligned64(size_t count, size_t elem_size, bool *used_large_pages) {
    *used_large_pages = false;
    if (elem_size != 0U && count > SIZE_MAX / elem_size) return NULL;
    size_t bytes = count * elem_size;
    if (bytes == 0U) return NULL;
    InitOnceExecuteOnce(&makhos_lp_once, makhos_init_large_pages_cb, NULL, NULL);
    if (makhos_lp_min_bytes != 0U && bytes >= makhos_lp_min_bytes) {
        size_t lp = makhos_lp_min_bytes;
        if (bytes <= SIZE_MAX - (lp - 1U)) {
            size_t rounded = ((bytes + lp - 1U) / lp) * lp;
            void *ptr = VirtualAlloc(NULL, rounded, MEM_RESERVE | MEM_COMMIT | MEM_LARGE_PAGES,
                                     PAGE_READWRITE);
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
static void *alloc_tt_large_or_aligned64(size_t count, size_t elem_size, bool *used_large_pages) {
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
_Static_assert(sizeof(NativeTTEntry) == NATIVE_TT_WORDS * sizeof(uint64_t),
               "lockless TT entry must be exact 64-bit words");

static inline uint64_t native_tt_load_word(const NativeTTEntry *slot, size_t word) {
#if defined(__clang__) || defined(__GNUC__)
    return __atomic_load_n(&slot->words[word], __ATOMIC_RELAXED);
#elif defined(_MSC_VER)
    return (uint64_t)ReadNoFence64((const volatile LONG64 *)&slot->words[word]);
#else
    return atomic_load_explicit(&slot->atomic_words[word], memory_order_relaxed);
#endif
}

static inline void native_tt_store_word(NativeTTEntry *slot, size_t word, uint64_t value) {
#if defined(__clang__) || defined(__GNUC__)
    __atomic_store_n(&slot->words[word], value, __ATOMIC_RELAXED);
#elif defined(_MSC_VER)
    WriteNoFence64((volatile LONG64 *)&slot->words[word], (LONG64)value);
#else
    atomic_store_explicit(&slot->atomic_words[word], value, memory_order_relaxed);
#endif
}

static void load_native_tt_entry(NativeSearchContext *context, size_t index,
                                 NativeTTEntry *output) {
    const NativeTTEntry *slot = &context->tt[index];
    uint64_t w0 = native_tt_load_word(slot, 0);
    for (size_t word = 1; word < NATIVE_TT_WORDS; ++word) {
        uint64_t wi = native_tt_load_word(slot, word);
        output->words[word] = wi;
        w0 ^= wi;
    }
    output->words[0] = w0;
}

static void publish_native_tt_entry(NativeSearchContext *context, size_t index,
                                    const NativeTTEntry *entry) {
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
    atomic_flag *lock = &context->shared_tt->locks[index & (MAKHOS_SHARED_TT_LOCKS - 1)].flag;
    while (atomic_flag_test_and_set_explicit(lock, memory_order_acquire)) {
        /* TT critical sections only copy or replace one 40-byte entry. */
    }
}

static void unlock_native_tt(NativeSearchContext *context, size_t index) {
    if (!context->tt_requires_lock) return;
    atomic_flag_clear_explicit(
        &context->shared_tt->locks[index & (MAKHOS_SHARED_TT_LOCKS - 1)].flag,
        memory_order_release);
}

static void load_native_tt_entry(NativeSearchContext *context, size_t index,
                                 NativeTTEntry *output) {
    lock_native_tt(context, index);
    *output = context->tt[index];
    unlock_native_tt(context, index);
}
#endif
