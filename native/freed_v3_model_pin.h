/*
 * Freed V3.0.0 Champion NNUE Model Pin (MKNNUE9 B=8 FT=384, 508.1 KB L2-fit).
 *
 * Offline Bucket-0 & clock-row graft from parent model D7A41809475615A2 (verified by
 * Cycle 143 sealed 4,000p/8,000g release proof +99.76 +- 7.61 nElo, 0 LL vs 30 WW vs
 * freed-v2.0.0, and Cycle 144 12T H2H +55.41 nElo & Unseen 12T Cold Exam 78/78).
 * Hydrates untrained <=6p Bucket 0 from Bucket 3 and pins clock rows 129..136 to
 * trained clock-0 row 128 for strong no-TB project-rules play with 0 drift under
 * invincible2 + TB2-6.
 */
#ifndef FREED_V3_MODEL_PIN_H
#define FREED_V3_MODEL_PIN_H

#ifndef MAKHOS_NNUE_MODEL_PINNED
#define MAKHOS_NNUE_MODEL_PINNED 1
#define MAKHOS_NNUE_PIN_MODEL_SHA256                                                               \
    {                                                                                              \
        0x0d, 0x8f, 0x04, 0xa8, 0x39, 0x34, 0x93, 0x5f, 0xfd, 0x2c, 0x85,                          \
        0x25, 0x02, 0xa3, 0xf8, 0x67, 0xef, 0xf7, 0xf6, 0x92, 0x0a, 0x65,                          \
        0xa7, 0xd8, 0x9a, 0xd2, 0x09, 0x72, 0x95, 0x68, 0xe0, 0x24}
#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256                                                        \
    {                                                                                              \
        0x53, 0xc5, 0x8b, 0xf3, 0x77, 0x88, 0xd1, 0x86, 0x82, 0xa6, 0x3d,                          \
        0x16, 0x9b, 0xe1, 0x71, 0x65, 0x84, 0x2c, 0x04, 0xcc, 0x46, 0xf7,                          \
        0x42, 0xde, 0xd2, 0xe9, 0x12, 0x76, 0xc4, 0xad, 0xdf, 0xa7}
#define MAKHOS_NNUE_PIN_MODEL_SHA256_TEXT                                                          \
    "0D8F04A83934935FFD2C852502A3F867EFF7F6920A65A7D89AD209729568E024"
#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256_TEXT                                                   \
    "53C58BF37788D18682A63D169BE17165842C04CC46F742DED2E91276C4ADDFA7"
#endif

#endif /* FREED_V3_MODEL_PIN_H */
