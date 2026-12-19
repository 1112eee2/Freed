/*
 * Freed V3 Standalone ISA-Tier Translation Unit.
 *
 * Compiled once per ISA tier (x86-64, sse41-popcnt, avx2, bmi2, avxvnni,
 * avx512vnni) with tier-specific -march/-m* flags and linked statically into
 * the single `freed` / `freed.exe` binary.
 */
#define _CRT_SECURE_NO_WARNINGS
#define MAKHOS_NO_MAIN 1
#define MAKHOS_STATIC_DISPATCH 1
#define MAKHOS_API static
#ifndef MAKHOS_NNUE_SEARCH_CANDIDATE
#define MAKHOS_NNUE_SEARCH_CANDIDATE 0
#endif

#if MAKHOS_NNUE_SEARCH_CANDIDATE
#define MAKHOS_NNUE_RUNTIME_INCLUDED 1
#include "makhos_nnue_avx2_update.c"
#endif

#include "makhos_native.c"
#include "freed_dispatch.h"
#include "freed_dispatch_export.inl"
