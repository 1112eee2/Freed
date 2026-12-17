/*
 * Baseline x86-64 CPUID + XGETBV runtime ISA detector DLL for Freed.
 *
 * Always compiled at -O2 -march=x86-64 so it safely executes on every x86-64
 * CPU before Python loads an ISA-specialized search or endgame DLL.
 * Keeps zero non-KERNEL32 static imports on Windows.
 */
#include "makhos_cpuid_inline.h"

#if defined(_WIN32)
#define MAKHOS_CPUID_API __declspec(dllexport)
#else
#define MAKHOS_CPUID_API __attribute__((visibility("default")))
#endif

MAKHOS_CPUID_API uint32_t makhos_cpu_features(void) {
    return makhos_cpuid_detect_features();
}

MAKHOS_CPUID_API int makhos_cpuid_api_version(void) {
    return 1;
}

MAKHOS_CPUID_API const char *makhos_detect_isa_tier_from_features(uint32_t features) {
    return makhos_cpuid_tier_from_features(features);
}

MAKHOS_CPUID_API const char *makhos_detect_isa_tier(void) {
    return makhos_cpuid_tier_from_features(makhos_cpuid_detect_features());
}
