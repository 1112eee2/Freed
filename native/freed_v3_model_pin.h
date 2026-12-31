/*
 * Freed V3.1.0 Champion NNUE Model Pin (MKNNUE9 B=8 FT=384, 508.1 KB L2-fit).
 *
 * Distilled from Triple-FT512 teacher ensemble on 49.46M positions (including 6M
 * Gen-17 natural-draw games) with surgical clock hydration (rows 129..136, 0-bit
 * clk0 drift) and Bucket-0 (2..6p) no-TB project-rules specialist head (600k real
 * 2..6p rows, 0/870,645 integer diffs on B1..B7). Verified by K9 1T (+7.18 +- 3.63
 * Elo, LLR +7.22 vs V4.1-SearchBase b17), K9 12T (+2.89 Elo), and project no-TB
 * (+31.35 +- 15.51 Elo, 62:26 WD:LD, 0 forfeits).
 */
#ifndef FREED_V3_MODEL_PIN_H
#define FREED_V3_MODEL_PIN_H

#ifndef MAKHOS_NNUE_MODEL_PINNED
#define MAKHOS_NNUE_MODEL_PINNED 1
#define MAKHOS_NNUE_PIN_MODEL_SHA256                                                               \
    {                                                                                              \
        0xc3, 0x49, 0x6d, 0xe6, 0xd5, 0x06, 0x7a, 0xcd, 0x37, 0x17, 0x7d, \
        0xf0, 0x25, 0xb8, 0x23, 0x74, 0x9d, 0xf4, 0x5e, 0x17, 0x9a, 0x48, \
        0x07, 0x46, 0xd4, 0x87, 0x20, 0xb4, 0x7e, 0x1e, 0x82, 0x0c}
#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256                                                        \
    {                                                                                              \
        0x3b, 0xfb, 0xe9, 0x5e, 0x9e, 0xe1, 0xa0, 0x2e, 0x08, 0x0d, 0x81, \
        0xe9, 0xcf, 0x38, 0x9a, 0xeb, 0x55, 0x03, 0x58, 0x54, 0x2b, 0xd9, \
        0x5c, 0x02, 0x24, 0x89, 0x9a, 0x90, 0x4b, 0x00, 0x5c, 0x2a}
#define MAKHOS_NNUE_PIN_MODEL_SHA256_TEXT                                                          \
    "C3496DE6D5067ACD37177DF025B823749DF45E179A480746D48720B47E1E820C"
#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256_TEXT                                                   \
    "3BFBE95E9EE1A02E080D81E9CF389AEB550358542BD95C0224899A904B005C2A"
#endif

#endif /* FREED_V3_MODEL_PIN_H */
