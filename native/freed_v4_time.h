/*
 * Shared Freed V3.1.0 Time-Management & Clock-Guard Configuration.
 *
 * Included by both native/freed_config.h (tier TUs) and native/freed_uci.c
 * (host TU) so host clock-reserve logic and tier polling never drift.
 */
#ifndef FREED_V4_TIME_H
#define FREED_V4_TIME_H

/* Shared upper bound for single-move search time budgets (matches validate_native_search_inputs). */
#define MAKHOS_MAX_SEARCH_TIME_MS 3600000

/* 64-node timed poll + strict host clock-reserve ceiling + 1ms zero-clock clamp. */
#ifndef MAKHOS_V4_CLOCK_GUARD
#define MAKHOS_V4_CLOCK_GUARD 1
#endif

/* ET2K clockless-TB time allocation (mandatory in Freed 3.1.0). */
#ifndef MAKHOS_EARLY_TIME
#define MAKHOS_EARLY_TIME 1
#endif
#ifndef MAKHOS_EARLY_TIME_V2
#define MAKHOS_EARLY_TIME_V2 1
#endif
#if !MAKHOS_EARLY_TIME_V2
#error "Freed 3.1.0 requires ET2K (MAKHOS_EARLY_TIME_V2=1)"
#endif
#ifndef MAKHOS_V4_DEPTH90
#define MAKHOS_V4_DEPTH90 1
#endif

#endif /* FREED_V4_TIME_H */
