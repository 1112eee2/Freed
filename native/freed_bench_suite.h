/*
 * Shared locked multi-phase benchmark suite (version 1) for Freed CLI & PGO.
 */
#ifndef FREED_BENCH_SUITE_H
#define FREED_BENCH_SUITE_H

#define FREED_BENCH_DEFAULT_DEPTH 16
#define FREED_BENCH_HASH_POWER 18

typedef struct {
    const char *label;
    const char *position;
} FreedBenchCase;

static const FreedBenchCase FREED_BENCH_CASES[] = {
    {"startpos", "B:BM25,26,27,28,29,30,31,32:RM1,2,3,4,5,6,7,8"},
    {"opening", "B:BM23,24,25,28,29,30,31,32:RM1,2,3,4,6,8,9,10"},
    {"middlegame_a", "R:BM13,14,26,27,28,29,32:RM1,4,6,7,8,15,19"},
    {"middlegame_b", "B:BM21,22,24,25,30,31,32:RM1,2,4,6,10,14,16"},
    {"tactical_king", "R:BM12,17,20,22,25,26,30:RM1,3,4,7,9:RK24"},
    {"promotion_race", "B:BM18,21,26,30,32:RM1,2,9,10,13"},
    {"pre_tb_7", "B:BM22,27:BK16:RM10,13,14:RK8"},
    {"king_endgame_6", "R:BK2,19:BM27:RK8,29:RM13"},
};

#endif /* FREED_BENCH_SUITE_H */
