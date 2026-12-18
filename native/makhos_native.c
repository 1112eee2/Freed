/*
 * Freed — Thai Makhos Engine (C17 Unity Translation Unit)
 *
 * The engine core is organized into focused Stockfish-style modules under
 * native/core/ and compiled as a single unity translation unit so Clang and
 * GCC preserve full cross-module inlining, zero NPS overhead, and 100%
 * bit-exact parity with Freed V2.
 */

#include "core/movegen_ref.c"
#include "core/search_types.h"
#include "core/movegen_fast.c"
#include "core/eval_hce.c"
#include "core/search.c"
#include "core/smp_and_driver.c"
#include "core/api.c"
