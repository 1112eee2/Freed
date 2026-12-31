/*
 * Shared baseline-safe x86-64 CPUID + XGETBV detection header for Freed.
 *
 * Every function here is annotated with MAKHOS_NO_AVX_TARGET so it executes
 * strictly using baseline x86-64 instructions even when compiled inside an
 * AVX2 / AVX-VNNI / AVX-512 VNNI translation unit (preventing SIGILL before
 * the runtime feature check returns 0).
 */
#ifndef MAKHOS_CPUID_INLINE_H
#define MAKHOS_CPUID_INLINE_H

#include <stddef.h>
#include <stdint.h>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif
#if (defined(__aarch64__) || defined(_M_ARM64)) && defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif (defined(__aarch64__) || defined(_M_ARM64)) && defined(__APPLE__)
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#include <sys/sysctl.h>
#elif (defined(__aarch64__) || defined(_M_ARM64)) && defined(__linux__)
#include <sys/auxv.h>
#endif

#if (defined(__clang__) || defined(__GNUC__)) &&                                                   \
    (defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86))
#define MAKHOS_NO_AVX_TARGET                                                                       \
    __attribute__((target("no-avx,no-avx2,no-avx512f,no-bmi,no-bmi2,no-fma,no-popcnt,no-lzcnt,no-" \
                          "movbe,no-sse4.1,no-sse4.2")))
#define MAKHOS_CPUID_NOINLINE __attribute__((noinline))
#define MAKHOS_CPUID_UNUSED __attribute__((unused))
#elif defined(__clang__) || defined(__GNUC__)
#define MAKHOS_NO_AVX_TARGET
#define MAKHOS_CPUID_NOINLINE __attribute__((noinline))
#define MAKHOS_CPUID_UNUSED __attribute__((unused))
#elif defined(_MSC_VER)
#define MAKHOS_NO_AVX_TARGET
#define MAKHOS_CPUID_NOINLINE __declspec(noinline)
#define MAKHOS_CPUID_UNUSED
#else
#define MAKHOS_NO_AVX_TARGET
#define MAKHOS_CPUID_NOINLINE
#define MAKHOS_CPUID_UNUSED
#endif

/* Hardware + OS-validated feature bits (ABI-stable with makhos_cpuid.dll). */
enum {
    MAKHOS_CPU_FEAT_SSE41 = 1u << 0,
    MAKHOS_CPU_FEAT_POPCNT = 1u << 1,
    MAKHOS_CPU_FEAT_V2_MISC = 1u << 2, /* SSE3 + SSSE3 + SSE4.2 + CMPXCHG16B + LAHF_LM */
    MAKHOS_CPU_FEAT_AVX = 1u << 3,
    MAKHOS_CPU_FEAT_FMA = 1u << 4,
    MAKHOS_CPU_FEAT_AVX2 = 1u << 5,
    MAKHOS_CPU_FEAT_BMI1 = 1u << 6,
    MAKHOS_CPU_FEAT_BMI2 = 1u << 7,
    MAKHOS_CPU_FEAT_FAST_BMI2 = 1u << 8, /* BMI2 and not AMD slow-PEXT (family < 0x19) */
    MAKHOS_CPU_FEAT_LZCNT = 1u << 9,
    MAKHOS_CPU_FEAT_MOVBE = 1u << 10,
    MAKHOS_CPU_FEAT_AVXVNNI = 1u << 11,
    MAKHOS_CPU_FEAT_AVX512F = 1u << 12,
    MAKHOS_CPU_FEAT_AVX512DQ = 1u << 13,
    MAKHOS_CPU_FEAT_AVX512CD = 1u << 14,
    MAKHOS_CPU_FEAT_AVX512BW = 1u << 15,
    MAKHOS_CPU_FEAT_AVX512VL = 1u << 16,
    MAKHOS_CPU_FEAT_AVX512VNNI = 1u << 17,
    MAKHOS_CPU_FEAT_AMD_SLOW_PEXT = 1u << 18,
    MAKHOS_CPU_FEAT_NEON = 1u << 19,
    MAKHOS_CPU_FEAT_ARM_DOTPROD = 1u << 20
};

enum {
    MAKHOS_CPU_REQ_SSE41_POPCNT =
        MAKHOS_CPU_FEAT_SSE41 | MAKHOS_CPU_FEAT_POPCNT | MAKHOS_CPU_FEAT_V2_MISC,

    MAKHOS_CPU_REQ_AVX2 = MAKHOS_CPU_REQ_SSE41_POPCNT | MAKHOS_CPU_FEAT_AVX | MAKHOS_CPU_FEAT_FMA |
                          MAKHOS_CPU_FEAT_AVX2 | MAKHOS_CPU_FEAT_BMI1 | MAKHOS_CPU_FEAT_LZCNT |
                          MAKHOS_CPU_FEAT_MOVBE,

    /* Hardware ISA capability for BMI2 (no SIGILL even if forced on Zen 1/2). */
    MAKHOS_CPU_REQ_BMI2_ISA = MAKHOS_CPU_REQ_AVX2 | MAKHOS_CPU_FEAT_BMI2,

    /* Auto-dispatch requirement for BMI2 (guards against Zen 1/+/2 slow PEXT). */
    MAKHOS_CPU_REQ_BMI2 = MAKHOS_CPU_REQ_BMI2_ISA | MAKHOS_CPU_FEAT_FAST_BMI2,

    MAKHOS_CPU_REQ_AVXVNNI_ISA = MAKHOS_CPU_REQ_BMI2_ISA | MAKHOS_CPU_FEAT_AVXVNNI,

    MAKHOS_CPU_REQ_AVXVNNI = MAKHOS_CPU_REQ_BMI2 | MAKHOS_CPU_FEAT_AVXVNNI,

    MAKHOS_CPU_REQ_AVX512VNNI_ISA = MAKHOS_CPU_REQ_BMI2_ISA | MAKHOS_CPU_FEAT_AVX512F |
                                    MAKHOS_CPU_FEAT_AVX512DQ | MAKHOS_CPU_FEAT_AVX512CD |
                                    MAKHOS_CPU_FEAT_AVX512BW | MAKHOS_CPU_FEAT_AVX512VL |
                                    MAKHOS_CPU_FEAT_AVX512VNNI,

    MAKHOS_CPU_REQ_AVX512VNNI = MAKHOS_CPU_REQ_BMI2 | MAKHOS_CPU_FEAT_AVX512F |
                                MAKHOS_CPU_FEAT_AVX512DQ | MAKHOS_CPU_FEAT_AVX512CD |
                                MAKHOS_CPU_FEAT_AVX512BW | MAKHOS_CPU_FEAT_AVX512VL |
                                MAKHOS_CPU_FEAT_AVX512VNNI
};

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)

static inline MAKHOS_NO_AVX_TARGET void makhos_cpuid_query(uint32_t leaf, uint32_t subleaf,
                                                           uint32_t out[4]) {
#if defined(_MSC_VER) && !defined(__clang__)
    int regs[4];
    __cpuidex(regs, (int)leaf, (int)subleaf);
    out[0] = (uint32_t)regs[0];
    out[1] = (uint32_t)regs[1];
    out[2] = (uint32_t)regs[2];
    out[3] = (uint32_t)regs[3];
#else
    uint32_t eax = 0u, ebx = 0u, ecx = 0u, edx = 0u;
    __asm__ __volatile__("cpuid"
                         : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                         : "a"(leaf), "c"(subleaf));
    out[0] = eax;
    out[1] = ebx;
    out[2] = ecx;
    out[3] = edx;
#endif
}

static inline MAKHOS_NO_AVX_TARGET uint64_t makhos_cpuid_read_xcr0(void) {
#if defined(_MSC_VER) && !defined(__clang__)
    return _xgetbv(0u);
#else
    uint32_t eax = 0u, edx = 0u;
    __asm__ __volatile__("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0u));
    return ((uint64_t)edx << 32) | (uint64_t)eax;
#endif
}

static MAKHOS_CPUID_NOINLINE MAKHOS_CPUID_UNUSED MAKHOS_NO_AVX_TARGET uint32_t
makhos_cpuid_detect_features(void) {
    uint32_t regs[4] = {0u, 0u, 0u, 0u};
    uint32_t features = 0u;

    makhos_cpuid_query(0u, 0u, regs);
    uint32_t max_leaf = regs[0];
    int is_amd = (regs[1] == 0x68747541u) && /* "Auth" */
                 (regs[3] == 0x69746E65u) && /* "enti" */
                 (regs[2] == 0x444D4163u); /* "cAMD" */

    uint32_t display_family = 0u;
    int os_avx = 0;
    int os_avx512 = 0;
    int has_sse3 = 0;
    int has_ssse3 = 0;
    int has_sse42 = 0;
    int has_cmpxchg16b = 0;
    int has_lahf_lm = 0;

    if (max_leaf >= 1u) {
        makhos_cpuid_query(1u, 0u, regs);
        uint32_t eax1 = regs[0];
        uint32_t ecx1 = regs[2];

        uint32_t base_family = (eax1 >> 8) & 0xFu;
        uint32_t ext_family = (eax1 >> 20) & 0xFFu;
        display_family = (base_family == 0xFu) ? (base_family + ext_family) : base_family;

        has_sse3 = (ecx1 & (1u << 0)) != 0u;
        has_ssse3 = (ecx1 & (1u << 9)) != 0u;
        has_cmpxchg16b = (ecx1 & (1u << 13)) != 0u;
        has_sse42 = (ecx1 & (1u << 20)) != 0u;

        if ((ecx1 & (1u << 19)) != 0u) features |= MAKHOS_CPU_FEAT_SSE41;
        if ((ecx1 & (1u << 22)) != 0u) features |= MAKHOS_CPU_FEAT_MOVBE;
        if ((ecx1 & (1u << 23)) != 0u) features |= MAKHOS_CPU_FEAT_POPCNT;

        int has_osxsave = (ecx1 & (1u << 27)) != 0u;
        int has_avx = (ecx1 & (1u << 28)) != 0u;
        if (has_osxsave) {
            uint64_t xcr0 = makhos_cpuid_read_xcr0();
            os_avx = ((xcr0 & 0x06ULL) == 0x06ULL);
            os_avx512 = ((xcr0 & 0xE6ULL) == 0xE6ULL);
        }
        if (has_avx && os_avx) {
            features |= MAKHOS_CPU_FEAT_AVX;
            if ((ecx1 & (1u << 12)) != 0u) features |= MAKHOS_CPU_FEAT_FMA;
        }
    }

    makhos_cpuid_query(0x80000000u, 0u, regs);
    uint32_t max_ext_leaf = regs[0];
    if (max_ext_leaf >= 0x80000001u) {
        makhos_cpuid_query(0x80000001u, 0u, regs);
        uint32_t ecx_ext = regs[2];
        has_lahf_lm = (ecx_ext & (1u << 0)) != 0u;
        if ((ecx_ext & (1u << 5)) != 0u) features |= MAKHOS_CPU_FEAT_LZCNT;
    }

    if (has_sse3 && has_ssse3 && has_sse42 && has_cmpxchg16b && has_lahf_lm) {
        features |= MAKHOS_CPU_FEAT_V2_MISC;
    }

    if (max_leaf >= 7u) {
        makhos_cpuid_query(7u, 0u, regs);
        uint32_t max_subleaf7 = regs[0];
        uint32_t ebx7 = regs[1];
        uint32_t ecx7 = regs[2];

        if ((ebx7 & (1u << 3)) != 0u) features |= MAKHOS_CPU_FEAT_BMI1;
        if ((ebx7 & (1u << 5)) != 0u && os_avx) features |= MAKHOS_CPU_FEAT_AVX2;
        if ((ebx7 & (1u << 8)) != 0u) {
            features |= MAKHOS_CPU_FEAT_BMI2;
            /* AMD Family 15h (Excavator) and 17h (Zen 1 / Zen+ / Zen 2) have
             * slow microcoded PEXT/PDEP (~18 cycles). Zen 3+ (family >= 0x19)
             * and Intel Haswell+ have fast hardware PEXT/PDEP. */
            if (is_amd && display_family < 0x19u) {
                features |= MAKHOS_CPU_FEAT_AMD_SLOW_PEXT;
            } else {
                features |= MAKHOS_CPU_FEAT_FAST_BMI2;
            }
        }
        if (os_avx512) {
            if ((ebx7 & (1u << 16)) != 0u) features |= MAKHOS_CPU_FEAT_AVX512F;
            if ((ebx7 & (1u << 17)) != 0u) features |= MAKHOS_CPU_FEAT_AVX512DQ;
            if ((ebx7 & (1u << 28)) != 0u) features |= MAKHOS_CPU_FEAT_AVX512CD;
            if ((ebx7 & (1u << 30)) != 0u) features |= MAKHOS_CPU_FEAT_AVX512BW;
            if ((ebx7 & (1u << 31)) != 0u) features |= MAKHOS_CPU_FEAT_AVX512VL;
            if ((ecx7 & (1u << 11)) != 0u) features |= MAKHOS_CPU_FEAT_AVX512VNNI;
        }
        if (max_subleaf7 >= 1u && os_avx) {
            makhos_cpuid_query(7u, 1u, regs);
            if ((regs[0] & (1u << 4)) != 0u) features |= MAKHOS_CPU_FEAT_AVXVNNI;
        }
    }

    return features;
}

#elif defined(__aarch64__) || defined(_M_ARM64)

static MAKHOS_CPUID_NOINLINE MAKHOS_CPUID_UNUSED uint32_t makhos_cpuid_detect_features(void) {
    uint32_t features = MAKHOS_CPU_FEAT_NEON;
#if defined(__ARM_FEATURE_DOTPROD)
    features |= MAKHOS_CPU_FEAT_ARM_DOTPROD;
#elif defined(_WIN32)
#ifndef PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE
#define PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE 43
#endif
    if (IsProcessorFeaturePresent(PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE) != 0) {
        features |= MAKHOS_CPU_FEAT_ARM_DOTPROD;
    }
#elif defined(__APPLE__)
    int val = 0;
    size_t sz = sizeof(val);
    if (sysctlbyname("hw.optional.arm.FEAT_DotProd", &val, &sz, NULL, 0) == 0 && val != 0) {
        features |= MAKHOS_CPU_FEAT_ARM_DOTPROD;
    }
#elif defined(__linux__)
#ifndef AT_HWCAP
#define AT_HWCAP 16
#endif
#ifndef HWCAP_ASIMDDP
#define HWCAP_ASIMDDP (1UL << 20)
#endif
    if ((getauxval(AT_HWCAP) & HWCAP_ASIMDDP) != 0UL) {
        features |= MAKHOS_CPU_FEAT_ARM_DOTPROD;
    }
#endif
    return features;
}

#else

static MAKHOS_CPUID_NOINLINE MAKHOS_CPUID_UNUSED uint32_t makhos_cpuid_detect_features(void) {
    return 0u;
}

#endif

static inline MAKHOS_NO_AVX_TARGET const char *makhos_cpuid_tier_from_features(uint32_t features) {
#if defined(__aarch64__) || defined(_M_ARM64)
    if ((features & MAKHOS_CPU_FEAT_ARM_DOTPROD) != 0u) return "arm64-dotprod";
    return "arm64-neon";
#else
    if ((features & MAKHOS_CPU_REQ_AVX512VNNI) == MAKHOS_CPU_REQ_AVX512VNNI) return "avx512vnni";
    if ((features & MAKHOS_CPU_REQ_AVXVNNI) == MAKHOS_CPU_REQ_AVXVNNI) return "avxvnni";
    if ((features & MAKHOS_CPU_REQ_BMI2) == MAKHOS_CPU_REQ_BMI2) return "bmi2";
    if ((features & MAKHOS_CPU_REQ_AVX2) == MAKHOS_CPU_REQ_AVX2) return "avx2";
    if ((features & MAKHOS_CPU_REQ_SSE41_POPCNT) == MAKHOS_CPU_REQ_SSE41_POPCNT)
        return "sse41-popcnt";
    return "x86-64";
#endif
}

static inline MAKHOS_NO_AVX_TARGET int makhos_cpuid_tier_id_supported(uint32_t features,
                                                                      int tier_id) {
    switch (tier_id) {
    case 0:
        return 1;
    case 1:
        return (features & MAKHOS_CPU_REQ_SSE41_POPCNT) == MAKHOS_CPU_REQ_SSE41_POPCNT;
    case 2:
        return (features & MAKHOS_CPU_REQ_AVX2) == MAKHOS_CPU_REQ_AVX2;
    case 3:
        return (features & MAKHOS_CPU_REQ_BMI2_ISA) == MAKHOS_CPU_REQ_BMI2_ISA;
    case 4:
        return (features & MAKHOS_CPU_REQ_AVXVNNI_ISA) == MAKHOS_CPU_REQ_AVXVNNI_ISA;
    case 5:
        return (features & MAKHOS_CPU_REQ_AVX512VNNI_ISA) == MAKHOS_CPU_REQ_AVX512VNNI_ISA;
    case 10:
        return (features & MAKHOS_CPU_FEAT_NEON) != 0u;
    case 11:
        return (features & MAKHOS_CPU_FEAT_ARM_DOTPROD) != 0u;
    default:
        return 0;
    }
}

#endif /* MAKHOS_CPUID_INLINE_H */
