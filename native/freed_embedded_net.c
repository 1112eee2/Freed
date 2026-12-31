/* One baseline host object, never LTO bitcode or profile-instrumented. */
#include "freed_embedded_net.h"

#ifdef FREED_EMBED_PATH
#if defined(__APPLE__)
#define NET_SECTION ".section __TEXT,__const\n"
#define NET_PREFIX "_"
#define NET_KEEP ".no_dead_strip _freed_net_bytes\n.no_dead_strip _freed_net_length\n"
#elif defined(_WIN32)
#define NET_SECTION ".section .rdata,\"dr\"\n"
#define NET_PREFIX ""
#define NET_KEEP ""
#elif defined(__ELF__) || defined(__linux__)
#define NET_SECTION ".section .rodata\n"
#define NET_PREFIX ""
#define NET_KEEP ""
#else
#error "Unsupported object format for FREED_EMBED_PATH"
#endif

/* Local labels measure the bytes before alignment padding, entirely in asm. */
// clang-format off
__asm__(NET_SECTION
        ".p2align 6\n"
        ".globl " NET_PREFIX "freed_net_bytes\n"
        NET_PREFIX "freed_net_bytes:\n"
        "1:\n"
        ".incbin \"" FREED_EMBED_PATH "\"\n"
        "2:\n"
        ".p2align 3\n"
        ".globl " NET_PREFIX "freed_net_length\n"
        NET_PREFIX "freed_net_length:\n"
        ".quad 2b - 1b\n"
        NET_KEEP
        ".text\n");
// clang-format on

extern const uint8_t freed_net_bytes[];
extern const uint64_t freed_net_length;
#endif

const uint8_t *freed_embedded_net_data(void) {
#ifdef FREED_EMBED_PATH
    return freed_net_bytes;
#else
    return NULL;
#endif
}

size_t freed_embedded_net_size(void) {
#ifdef FREED_EMBED_PATH
    return (size_t)freed_net_length;
#else
    return 0;
#endif
}
