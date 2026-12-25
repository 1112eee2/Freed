#ifndef MAKHOS_OS_SYNC_H
#define MAKHOS_OS_SYNC_H

#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#if defined(__clang__) || defined(__GNUC__)
#define MAKHOS_OS_UNUSED __attribute__((unused))
#else
#define MAKHOS_OS_UNUSED
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

/* ---------------- Mutex (Win32 SRWLOCK, KERNEL32.dll) ---------------- */
typedef SRWLOCK MakhosOsMutex;
#define MAKHOS_OS_MUTEX_INIT SRWLOCK_INIT

static inline void makhos_os_mutex_init(MakhosOsMutex *m) {
    InitializeSRWLock(m);
}

static inline void makhos_os_mutex_destroy(MakhosOsMutex *m) {
    (void)m;
}

static inline void makhos_os_mutex_lock(MakhosOsMutex *m) {
    AcquireSRWLockExclusive(m);
}

static inline void makhos_os_mutex_unlock(MakhosOsMutex *m) {
    ReleaseSRWLockExclusive(m);
}

/* ---------------- Condition Variable (Win32 CV + SRWLOCK) ---------------- */
typedef CONDITION_VARIABLE MakhosOsCond;

static inline void makhos_os_cond_init(MakhosOsCond *c) {
    InitializeConditionVariable(c);
}

static inline void makhos_os_cond_destroy(MakhosOsCond *c) {
    (void)c;
}

static inline void makhos_os_cond_wait(MakhosOsCond *c, MakhosOsMutex *m) {
    SleepConditionVariableSRW(c, m, INFINITE, 0);
}

static inline void makhos_os_cond_signal(MakhosOsCond *c) {
    WakeConditionVariable(c);
}

static inline void makhos_os_cond_broadcast(MakhosOsCond *c) {
    WakeAllConditionVariable(c);
}

/* ---------------- Thread (Win32 CreateThread) ---------------- */
typedef HANDLE MakhosOsThread;
#define MAKHOS_OS_THREAD_RET DWORD WINAPI
#define MAKHOS_OS_THREAD_RETURN_ZERO return 0
typedef DWORD(WINAPI *MakhosOsThreadFn)(void *);

static inline bool makhos_os_thread_is_valid(MakhosOsThread t) {
    return t != NULL;
}

static inline bool makhos_os_thread_create(MakhosOsThread *out, MakhosOsThreadFn fn, void *arg) {
    /* Reserve 4 MiB stack on Windows to match POSIX (search recurses up to 96 plies). */
    *out = CreateThread(NULL, (SIZE_T)4U * 1024U * 1024U, fn, arg,
                        STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (*out == NULL) {
        *out = CreateThread(NULL, 0, fn, arg, 0, NULL);
    }
    return *out != NULL;
}

static inline bool makhos_os_thread_join(MakhosOsThread *t) {
    if (*t == NULL) return true;
    bool ok = WaitForSingleObject(*t, INFINITE) == WAIT_OBJECT_0;
    CloseHandle(*t);
    *t = NULL;
    return ok;
}

/* ---------------- Event (Win32 Event: auto-reset or manual-reset) ---------------- */
typedef HANDLE MakhosOsEvent;

static inline bool makhos_os_event_is_valid(MakhosOsEvent e) {
    return e != NULL;
}

static inline bool makhos_os_event_init(MakhosOsEvent *e, bool manual_reset) {
    *e = CreateEventA(NULL, manual_reset ? TRUE : FALSE, FALSE, NULL);
    return *e != NULL;
}

static inline void makhos_os_event_destroy(MakhosOsEvent *e) {
    if (*e != NULL) {
        CloseHandle(*e);
        *e = NULL;
    }
}

static inline bool makhos_os_event_set(MakhosOsEvent *e) {
    return *e != NULL && SetEvent(*e) != 0;
}

static inline bool makhos_os_event_wait(MakhosOsEvent *e) {
    return *e != NULL && WaitForSingleObject(*e, INFINITE) == WAIT_OBJECT_0;
}

/* Returns 1 if signaled, 0 on timeout, -1 on error. */
static inline int makhos_os_event_wait_ms(MakhosOsEvent *e, uint32_t timeout_ms) {
    if (*e == NULL) return -1;
    DWORD r = WaitForSingleObject(*e, (DWORD)timeout_ms);
    if (r == WAIT_OBJECT_0) return 1;
    if (r == WAIT_TIMEOUT) return 0;
    return -1;
}

/* ---------------- Call-Once (Win32 INIT_ONCE) ---------------- */
typedef INIT_ONCE MakhosOsOnce;
#define MAKHOS_OS_ONCE_INIT INIT_ONCE_STATIC_INIT
#define MAKHOS_OS_DEFINE_ONCE_FN(cb_name, body_fn)                                                 \
    static MAKHOS_OS_UNUSED BOOL CALLBACK cb_name(PINIT_ONCE _makhos_once, PVOID _makhos_param,    \
                                                  PVOID *_makhos_ctx) {                            \
        (void)_makhos_once;                                                                        \
        (void)_makhos_param;                                                                       \
        (void)_makhos_ctx;                                                                         \
        body_fn();                                                                                 \
        return TRUE;                                                                               \
    }
#define makhos_os_call_once(once_ptr, cb_name)                                                     \
    ((void)InitOnceExecuteOnce((once_ptr), (cb_name), NULL, NULL))

/* ---------------- Monotonic High-Res Clock (Win32 QPC) ---------------- */
static MAKHOS_OS_UNUSED MakhosOsOnce makhos_os_qpc_once = MAKHOS_OS_ONCE_INIT;
static MAKHOS_OS_UNUSED int64_t makhos_os_qpc_freq_val = 0;
static MAKHOS_OS_UNUSED double makhos_os_qpc_inv_freq_val = 0.0;

static MAKHOS_OS_UNUSED void makhos_os_qpc_init_body(void) {
    LARGE_INTEGER frequency;
    if (QueryPerformanceFrequency(&frequency) != 0 && frequency.QuadPart > 0) {
        makhos_os_qpc_freq_val = (int64_t)frequency.QuadPart;
        makhos_os_qpc_inv_freq_val = 1.0 / (double)frequency.QuadPart;
    }
}

MAKHOS_OS_DEFINE_ONCE_FN(makhos_os_qpc_once_cb, makhos_os_qpc_init_body)

static inline void makhos_os_monotonic_init(void) {
    makhos_os_call_once(&makhos_os_qpc_once, makhos_os_qpc_once_cb);
}

static inline int64_t makhos_os_monotonic_freq(void) {
    return makhos_os_qpc_freq_val;
}

static inline double makhos_os_monotonic_inv_freq(void) {
    return makhos_os_qpc_inv_freq_val;
}

static inline int64_t makhos_os_monotonic_ticks(void) {
    LARGE_INTEGER counter;
    if (QueryPerformanceCounter(&counter) != 0) {
        return (int64_t)counter.QuadPart;
    }
    return 0;
}

static inline double makhos_os_monotonic_seconds(void) {
    makhos_os_monotonic_init();
    if (makhos_os_qpc_freq_val > 0) {
        LARGE_INTEGER counter;
        if (QueryPerformanceCounter(&counter) != 0) {
            return (double)counter.QuadPart * makhos_os_qpc_inv_freq_val;
        }
    }
    return (double)clock() / (double)CLOCKS_PER_SEC;
}

static inline int64_t makhos_os_deadline_ticks(int64_t now_ticks, int time_ms) {
    if (makhos_os_qpc_freq_val <= 0 || time_ms <= 0) return 0;
    int64_t q = makhos_os_qpc_freq_val / 1000;
    int64_t r = makhos_os_qpc_freq_val % 1000;
    int64_t delta = (int64_t)time_ms * q + ((int64_t)time_ms * r) / 1000;
    return now_ticks + delta;
}

/* ---------------- Module Path Discovery (Win32 GetModuleFileNameA) ---------------- */
static inline size_t makhos_os_module_path(const void *symbol_addr, char *out, size_t out_cap) {
    if (out == NULL || out_cap == 0U) return 0U;
    HMODULE module = NULL;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)symbol_addr, &module)) {
        return 0U;
    }
    DWORD cap = out_cap > (size_t)MAX_PATH ? (DWORD)MAX_PATH : (DWORD)out_cap;
    DWORD length = GetModuleFileNameA(module, out, cap);
    if (length == 0 || length >= cap) return 0U;
    out[length] = '\0';
    return (size_t)length;
}

#else /* POSIX (Linux / macOS / BSD) */

#include <errno.h>
#include <pthread.h>
#include <unistd.h>
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__) ||   \
    defined(_GNU_SOURCE) || defined(__USE_GNU)
#include <dlfcn.h>
#define MAKHOS_OS_HAS_DLADDR 1
#else
#define MAKHOS_OS_HAS_DLADDR 0
#endif

/* ---------------- Mutex (POSIX pthread_mutex_t) ---------------- */
typedef pthread_mutex_t MakhosOsMutex;
#define MAKHOS_OS_MUTEX_INIT PTHREAD_MUTEX_INITIALIZER

static inline void makhos_os_mutex_init(MakhosOsMutex *m) {
    (void)pthread_mutex_init(m, NULL);
}

static inline void makhos_os_mutex_destroy(MakhosOsMutex *m) {
    (void)pthread_mutex_destroy(m);
}

static inline void makhos_os_mutex_lock(MakhosOsMutex *m) {
    (void)pthread_mutex_lock(m);
}

static inline void makhos_os_mutex_unlock(MakhosOsMutex *m) {
    (void)pthread_mutex_unlock(m);
}

/* ---------------- Condition Variable (POSIX pthread_cond_t) ---------------- */
typedef pthread_cond_t MakhosOsCond;

static inline void makhos_os_cond_init(MakhosOsCond *c) {
    (void)pthread_cond_init(c, NULL);
}

static inline void makhos_os_cond_destroy(MakhosOsCond *c) {
    (void)pthread_cond_destroy(c);
}

static inline void makhos_os_cond_wait(MakhosOsCond *c, MakhosOsMutex *m) {
    (void)pthread_cond_wait(c, m);
}

static inline void makhos_os_cond_signal(MakhosOsCond *c) {
    (void)pthread_cond_signal(c);
}

static inline void makhos_os_cond_broadcast(MakhosOsCond *c) {
    (void)pthread_cond_broadcast(c);
}

/* ---------------- Thread (POSIX pthread_t) ---------------- */
typedef struct {
    pthread_t handle;
    bool valid;
} MakhosOsThread;
#define MAKHOS_OS_THREAD_RET void *
#define MAKHOS_OS_THREAD_RETURN_ZERO return NULL
typedef void *(*MakhosOsThreadFn)(void *);

static inline bool makhos_os_thread_is_valid(MakhosOsThread t) {
    return t.valid;
}

static inline bool makhos_os_thread_create(MakhosOsThread *out, MakhosOsThreadFn fn, void *arg) {
    out->valid = false;
    pthread_attr_t attr;
    bool have_attr = (pthread_attr_init(&attr) == 0);
    if (have_attr) {
        /* macOS defaults secondary thread stacks to 512 KiB; search recurses up to 96 plies. */
        (void)pthread_attr_setstacksize(&attr, (size_t)4U * 1024U * 1024U);
    }
    int rc = pthread_create(&out->handle, have_attr ? &attr : NULL, fn, arg);
    if (rc != 0 && have_attr) {
        rc = pthread_create(&out->handle, NULL, fn, arg);
    }
    if (have_attr) {
        (void)pthread_attr_destroy(&attr);
    }
    if (rc != 0) {
        return false;
    }
    out->valid = true;
    return true;
}

static inline bool makhos_os_thread_join(MakhosOsThread *t) {
    if (!t->valid) return true;
    bool ok = pthread_join(t->handle, NULL) == 0;
    t->valid = false;
    return ok;
}

/* ---------------- Event (POSIX mutex + cond: auto-reset or manual-reset) ---------------- */
typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    bool manual_reset;
    bool signaled;
    bool initialized;
} MakhosOsEvent;

static inline bool makhos_os_event_is_valid(MakhosOsEvent e) {
    return e.initialized;
}

static inline bool makhos_os_event_init(MakhosOsEvent *e, bool manual_reset) {
    e->manual_reset = manual_reset;
    e->signaled = false;
    e->initialized = false;
    if (pthread_mutex_init(&e->mutex, NULL) != 0) return false;
    if (pthread_cond_init(&e->cond, NULL) != 0) {
        (void)pthread_mutex_destroy(&e->mutex);
        return false;
    }
    e->initialized = true;
    return true;
}

static inline void makhos_os_event_destroy(MakhosOsEvent *e) {
    if (!e->initialized) return;
    (void)pthread_cond_destroy(&e->cond);
    (void)pthread_mutex_destroy(&e->mutex);
    e->initialized = false;
    e->signaled = false;
}

static inline bool makhos_os_event_set(MakhosOsEvent *e) {
    if (!e->initialized) return false;
    (void)pthread_mutex_lock(&e->mutex);
    e->signaled = true;
    if (e->manual_reset) {
        (void)pthread_cond_broadcast(&e->cond);
    } else {
        (void)pthread_cond_signal(&e->cond);
    }
    (void)pthread_mutex_unlock(&e->mutex);
    return true;
}

static inline bool makhos_os_event_wait(MakhosOsEvent *e) {
    if (!e->initialized) return false;
    (void)pthread_mutex_lock(&e->mutex);
    while (!e->signaled) {
        if (pthread_cond_wait(&e->cond, &e->mutex) != 0) {
            (void)pthread_mutex_unlock(&e->mutex);
            return false;
        }
    }
    if (!e->manual_reset) {
        e->signaled = false;
    }
    (void)pthread_mutex_unlock(&e->mutex);
    return true;
}

/* Returns 1 if signaled, 0 on timeout, -1 on error. */
static inline int makhos_os_event_wait_ms(MakhosOsEvent *e, uint32_t timeout_ms) {
    if (!e->initialized) return -1;
    struct timespec deadline;
    if (clock_gettime(CLOCK_REALTIME, &deadline) != 0) return -1;
    deadline.tv_sec += (time_t)(timeout_ms / 1000U);
    deadline.tv_nsec += (long)(timeout_ms % 1000U) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec += 1;
        deadline.tv_nsec -= 1000000000L;
    }
    (void)pthread_mutex_lock(&e->mutex);
    int rc = 0;
    while (!e->signaled) {
        rc = pthread_cond_timedwait(&e->cond, &e->mutex, &deadline);
        if (rc == ETIMEDOUT) break;
        if (rc != 0) {
            (void)pthread_mutex_unlock(&e->mutex);
            return -1;
        }
    }
    if (e->signaled) {
        if (!e->manual_reset) e->signaled = false;
        (void)pthread_mutex_unlock(&e->mutex);
        return 1;
    }
    (void)pthread_mutex_unlock(&e->mutex);
    return 0;
}

/* ---------------- Call-Once (POSIX pthread_once_t) ---------------- */
typedef pthread_once_t MakhosOsOnce;
#define MAKHOS_OS_ONCE_INIT PTHREAD_ONCE_INIT
#define MAKHOS_OS_DEFINE_ONCE_FN(cb_name, body_fn)                                                 \
    static MAKHOS_OS_UNUSED void cb_name(void) {                                                   \
        body_fn();                                                                                 \
    }
#define makhos_os_call_once(once_ptr, cb_name) ((void)pthread_once((once_ptr), (cb_name)))

/* ---------------- Monotonic High-Res Clock (POSIX CLOCK_MONOTONIC ns) ---------------- */
static inline void makhos_os_monotonic_init(void) {
}

static inline int64_t makhos_os_monotonic_freq(void) {
    return INT64_C(1000000000);
}

static inline double makhos_os_monotonic_inv_freq(void) {
    return 1e-9;
}

static inline int64_t makhos_os_monotonic_ticks(void) {
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) == 0) {
        return (int64_t)value.tv_sec * INT64_C(1000000000) + (int64_t)value.tv_nsec;
    }
    return 0;
}

static inline double makhos_os_monotonic_seconds(void) {
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) == 0) {
        return (double)value.tv_sec + (double)value.tv_nsec * 1e-9;
    }
    return (double)clock() / (double)CLOCKS_PER_SEC;
}

static inline int64_t makhos_os_deadline_ticks(int64_t now_ticks, int time_ms) {
    if (time_ms <= 0) return 0;
    return now_ticks + (int64_t)time_ms * INT64_C(1000000);
}

/* ---------------- Module Path Discovery (POSIX dladdr + /proc fallback) ---------------- */
static inline size_t makhos_os_module_path(const void *symbol_addr, char *out, size_t out_cap) {
    if (out == NULL || out_cap == 0U) return 0U;
#if MAKHOS_OS_HAS_DLADDR
    Dl_info info;
    if (dladdr(symbol_addr, &info) != 0 && info.dli_fname != NULL && info.dli_fname[0] != '\0') {
        size_t len = strlen(info.dli_fname);
        if (len > 0U && len < out_cap) {
            memcpy(out, info.dli_fname, len + 1U);
            return len;
        }
    }
#endif
#if defined(__linux__)
    FILE *maps = fopen("/proc/self/maps", "r");
    if (maps != NULL) {
        uintptr_t target = (uintptr_t)symbol_addr;
        char line[1024];
        while (fgets(line, sizeof(line), maps) != NULL) {
            unsigned long long start = 0, end = 0;
            int offset = 0;
            if (sscanf(line, "%llx-%llx %*4s %*x %*x:%*x %*u %n", &start, &end, &offset) >= 2) {
                if (target >= (uintptr_t)start && target < (uintptr_t)end && offset > 0) {
                    const char *p = line + offset;
                    while (*p == ' ' || *p == '\t')
                        ++p;
                    size_t len = strlen(p);
                    while (len > 0U && (p[len - 1U] == '\n' || p[len - 1U] == '\r'))
                        --len;
                    if (len > 0U && p[0] == '/' && len < out_cap) {
                        memcpy(out, p, len);
                        out[len] = '\0';
                        fclose(maps);
                        return len;
                    }
                    break;
                }
            }
        }
        fclose(maps);
    }
#else
    (void)symbol_addr;
#endif
    return 0U;
}

#endif /* _WIN32 */

#endif /* MAKHOS_OS_SYNC_H */
