static const int8_t fast_search_king_rays[4][32][7] = {
    {{-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1},
     {-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1}, {0, -1, -1, -1, -1, -1, -1},
     {1, -1, -1, -1, -1, -1, -1},  {2, -1, -1, -1, -1, -1, -1},  {4, -1, -1, -1, -1, -1, -1},
     {5, 0, -1, -1, -1, -1, -1},   {6, 1, -1, -1, -1, -1, -1},   {7, 2, -1, -1, -1, -1, -1},
     {-1, -1, -1, -1, -1, -1, -1}, {8, 4, -1, -1, -1, -1, -1},   {9, 5, 0, -1, -1, -1, -1},
     {10, 6, 1, -1, -1, -1, -1},   {12, -1, -1, -1, -1, -1, -1}, {13, 8, 4, -1, -1, -1, -1},
     {14, 9, 5, 0, -1, -1, -1},    {15, 10, 6, 1, -1, -1, -1},   {-1, -1, -1, -1, -1, -1, -1},
     {16, 12, -1, -1, -1, -1, -1}, {17, 13, 8, 4, -1, -1, -1},   {18, 14, 9, 5, 0, -1, -1},
     {20, -1, -1, -1, -1, -1, -1}, {21, 16, 12, -1, -1, -1, -1}, {22, 17, 13, 8, 4, -1, -1},
     {23, 18, 14, 9, 5, 0, -1},    {-1, -1, -1, -1, -1, -1, -1}, {24, 20, -1, -1, -1, -1, -1},
     {25, 21, 16, 12, -1, -1, -1}, {26, 22, 17, 13, 8, 4, -1}},
    {{-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1},
     {-1, -1, -1, -1, -1, -1, -1}, {0, -1, -1, -1, -1, -1, -1},  {1, -1, -1, -1, -1, -1, -1},
     {2, -1, -1, -1, -1, -1, -1},  {3, -1, -1, -1, -1, -1, -1},  {5, 1, -1, -1, -1, -1, -1},
     {6, 2, -1, -1, -1, -1, -1},   {7, 3, -1, -1, -1, -1, -1},   {-1, -1, -1, -1, -1, -1, -1},
     {8, 5, 1, -1, -1, -1, -1},    {9, 6, 2, -1, -1, -1, -1},    {10, 7, 3, -1, -1, -1, -1},
     {11, -1, -1, -1, -1, -1, -1}, {13, 9, 6, 2, -1, -1, -1},    {14, 10, 7, 3, -1, -1, -1},
     {15, 11, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1}, {16, 13, 9, 6, 2, -1, -1},
     {17, 14, 10, 7, 3, -1, -1},   {18, 15, 11, -1, -1, -1, -1}, {19, -1, -1, -1, -1, -1, -1},
     {21, 17, 14, 10, 7, 3, -1},   {22, 18, 15, 11, -1, -1, -1}, {23, 19, -1, -1, -1, -1, -1},
     {-1, -1, -1, -1, -1, -1, -1}, {24, 21, 17, 14, 10, 7, 3},   {25, 22, 18, 15, 11, -1, -1},
     {26, 23, 19, -1, -1, -1, -1}, {27, -1, -1, -1, -1, -1, -1}},
    {{4, -1, -1, -1, -1, -1, -1},  {5, 8, 12, -1, -1, -1, -1},   {6, 9, 13, 16, 20, -1, -1},
     {7, 10, 14, 17, 21, 24, 28},  {-1, -1, -1, -1, -1, -1, -1}, {8, 12, -1, -1, -1, -1, -1},
     {9, 13, 16, 20, -1, -1, -1},  {10, 14, 17, 21, 24, 28, -1}, {12, -1, -1, -1, -1, -1, -1},
     {13, 16, 20, -1, -1, -1, -1}, {14, 17, 21, 24, 28, -1, -1}, {15, 18, 22, 25, 29, -1, -1},
     {-1, -1, -1, -1, -1, -1, -1}, {16, 20, -1, -1, -1, -1, -1}, {17, 21, 24, 28, -1, -1, -1},
     {18, 22, 25, 29, -1, -1, -1}, {20, -1, -1, -1, -1, -1, -1}, {21, 24, 28, -1, -1, -1, -1},
     {22, 25, 29, -1, -1, -1, -1}, {23, 26, 30, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1},
     {24, 28, -1, -1, -1, -1, -1}, {25, 29, -1, -1, -1, -1, -1}, {26, 30, -1, -1, -1, -1, -1},
     {28, -1, -1, -1, -1, -1, -1}, {29, -1, -1, -1, -1, -1, -1}, {30, -1, -1, -1, -1, -1, -1},
     {31, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1},
     {-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1}},
    {{5, 9, 14, 18, 23, 27, -1},   {6, 10, 15, 19, -1, -1, -1},  {7, 11, -1, -1, -1, -1, -1},
     {-1, -1, -1, -1, -1, -1, -1}, {8, 13, 17, 22, 26, 31, -1},  {9, 14, 18, 23, 27, -1, -1},
     {10, 15, 19, -1, -1, -1, -1}, {11, -1, -1, -1, -1, -1, -1}, {13, 17, 22, 26, 31, -1, -1},
     {14, 18, 23, 27, -1, -1, -1}, {15, 19, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1},
     {16, 21, 25, 30, -1, -1, -1}, {17, 22, 26, 31, -1, -1, -1}, {18, 23, 27, -1, -1, -1, -1},
     {19, -1, -1, -1, -1, -1, -1}, {21, 25, 30, -1, -1, -1, -1}, {22, 26, 31, -1, -1, -1, -1},
     {23, 27, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1}, {24, 29, -1, -1, -1, -1, -1},
     {25, 30, -1, -1, -1, -1, -1}, {26, 31, -1, -1, -1, -1, -1}, {27, -1, -1, -1, -1, -1, -1},
     {29, -1, -1, -1, -1, -1, -1}, {30, -1, -1, -1, -1, -1, -1}, {31, -1, -1, -1, -1, -1, -1},
     {-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1},
     {-1, -1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1, -1}}};

static const int8_t v3b_king_step1[4][32] = {
    {-1, -1, -1, -1, -1, 0,  1,  2,  4,  5,  6,  7,  -1, 8,  9,  10,
     12, 13, 14, 15, -1, 16, 17, 18, 20, 21, 22, 23, -1, 24, 25, 26},
    {-1, -1, -1, -1, 0,  1,  2,  3,  5,  6,  7,  -1, 8,  9,  10, 11,
     13, 14, 15, -1, 16, 17, 18, 19, 21, 22, 23, -1, 24, 25, 26, 27},
    {4,  5,  6,  7,  -1, 8,  9,  10, 12, 13, 14, 15, -1, 16, 17, 18,
     20, 21, 22, 23, -1, 24, 25, 26, 28, 29, 30, 31, -1, -1, -1, -1},
    {5,  6,  7,  -1, 8,  9,  10, 11, 13, 14, 15, -1, 16, 17, 18, 19,
     21, 22, 23, -1, 24, 25, 26, 27, 29, 30, 31, -1, -1, -1, -1, -1}};

static const int8_t v3b_man_land_step[4][32] = {
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0,  1,  2,  -1, 4,  5,  6,
     -1, 8,  9,  10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22},
    {-1, -1, -1, -1, -1, -1, -1, -1, 1,  2,  3,  -1, 5,  6,  7,  -1,
     9,  10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1},
    {-1, 8,  9,  10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22,
     -1, 24, 25, 26, -1, 28, 29, 30, -1, -1, -1, -1, -1, -1, -1, -1},
    {9,  10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1,
     25, 26, 27, -1, 29, 30, 31, -1, -1, -1, -1, -1, -1, -1, -1, -1}};

static const uint32_t v3b_man_quiet_red[32] = {
    UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000C0), UINT32_C(0x00000080),
    UINT32_C(0x00000100), UINT32_C(0x00000300), UINT32_C(0x00000600), UINT32_C(0x00000C00),
    UINT32_C(0x00003000), UINT32_C(0x00006000), UINT32_C(0x0000C000), UINT32_C(0x00008000),
    UINT32_C(0x00010000), UINT32_C(0x00030000), UINT32_C(0x00060000), UINT32_C(0x000C0000),
    UINT32_C(0x00300000), UINT32_C(0x00600000), UINT32_C(0x00C00000), UINT32_C(0x00800000),
    UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0C000000),
    UINT32_C(0x30000000), UINT32_C(0x60000000), UINT32_C(0xC0000000), UINT32_C(0x80000000),
    UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000)};

static const uint32_t v3b_man_quiet_black[32] = {
    UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000), UINT32_C(0x00000000),
    UINT32_C(0x00000001), UINT32_C(0x00000003), UINT32_C(0x00000006), UINT32_C(0x0000000C),
    UINT32_C(0x00000030), UINT32_C(0x00000060), UINT32_C(0x000000C0), UINT32_C(0x00000080),
    UINT32_C(0x00000100), UINT32_C(0x00000300), UINT32_C(0x00000600), UINT32_C(0x00000C00),
    UINT32_C(0x00003000), UINT32_C(0x00006000), UINT32_C(0x0000C000), UINT32_C(0x00008000),
    UINT32_C(0x00010000), UINT32_C(0x00030000), UINT32_C(0x00060000), UINT32_C(0x000C0000),
    UINT32_C(0x00300000), UINT32_C(0x00600000), UINT32_C(0x00C00000), UINT32_C(0x00800000),
    UINT32_C(0x01000000), UINT32_C(0x03000000), UINT32_C(0x06000000), UINT32_C(0x0C000000)};

#if MAKHOS_USE_PEXT
static const uint32_t v3b_king_main_mask[32] = {
    UINT32_C(0x08844220), UINT32_C(0x00088440), UINT32_C(0x00000880), UINT32_C(0x00000000),
    UINT32_C(0x84422100), UINT32_C(0x08844201), UINT32_C(0x00088402), UINT32_C(0x00000804),
    UINT32_C(0x84422010), UINT32_C(0x08844021), UINT32_C(0x00088042), UINT32_C(0x00000084),
    UINT32_C(0x42210000), UINT32_C(0x84420110), UINT32_C(0x08840221), UINT32_C(0x00080442),
    UINT32_C(0x42201000), UINT32_C(0x84402110), UINT32_C(0x08804221), UINT32_C(0x00008442),
    UINT32_C(0x21000000), UINT32_C(0x42011000), UINT32_C(0x84022110), UINT32_C(0x08044221),
    UINT32_C(0x20100000), UINT32_C(0x40211000), UINT32_C(0x80422110), UINT32_C(0x00844221),
    UINT32_C(0x00000000), UINT32_C(0x01100000), UINT32_C(0x02211000), UINT32_C(0x04422110)};
static const uint16_t v3b_king_main_off[32] = {0U,   64U,  80U,  84U,  85U,  149U, 213U,  229U,
                                               233U, 297U, 361U, 377U, 381U, 397U, 461U,  525U,
                                               541U, 557U, 621U, 685U, 701U, 705U, 721U,  785U,
                                               849U, 853U, 869U, 933U, 997U, 998U, 1002U, 1018U};
static const uint32_t v3b_king_anti_mask[32] = {
    UINT32_C(0x00000010), UINT32_C(0x00001120), UINT32_C(0x00112240), UINT32_C(0x11224480),
    UINT32_C(0x00000001), UINT32_C(0x00001102), UINT32_C(0x00112204), UINT32_C(0x11224408),
    UINT32_C(0x00001022), UINT32_C(0x00112044), UINT32_C(0x11224088), UINT32_C(0x22448000),
    UINT32_C(0x00000122), UINT32_C(0x00110244), UINT32_C(0x11220488), UINT32_C(0x22440800),
    UINT32_C(0x00102244), UINT32_C(0x11204488), UINT32_C(0x22408800), UINT32_C(0x44800000),
    UINT32_C(0x00012244), UINT32_C(0x11024488), UINT32_C(0x22048800), UINT32_C(0x44080000),
    UINT32_C(0x10224488), UINT32_C(0x20448800), UINT32_C(0x40880000), UINT32_C(0x80000000),
    UINT32_C(0x01224488), UINT32_C(0x02448800), UINT32_C(0x04880000), UINT32_C(0x08000000)};
static const uint16_t v3b_king_anti_off[32] = {
    1082U, 1084U, 1092U, 1124U, 1252U, 1254U, 1262U, 1294U, 1422U, 1430U, 1462U,
    1590U, 1622U, 1630U, 1662U, 1790U, 1822U, 1854U, 1982U, 2014U, 2022U, 2054U,
    2182U, 2214U, 2222U, 2350U, 2382U, 2390U, 2392U, 2520U, 2552U, 2560U};
static uint32_t v3b_king_quiet_tbl[2562];
static uint32_t v3b_king_cap_tbl[2562];

static inline uint32_t v3b_king_main_idx(int sq, uint32_t occ) {
    return (uint32_t)v3b_king_main_off[sq] + _pext_u32(occ, v3b_king_main_mask[sq]);
}

static inline uint32_t v3b_king_anti_idx(int sq, uint32_t occ) {
    return (uint32_t)v3b_king_anti_off[sq] + _pext_u32(occ, v3b_king_anti_mask[sq]);
}
#else
typedef struct {
    uint32_t mask;
    uint32_t magic;
    uint16_t off;
    uint8_t shift;
    uint8_t pad;
} V3bKingMagic;

static const V3bKingMagic v3b_king_main_magic[32] = {
    {UINT32_C(0x08844220), UINT32_C(0x06C050A9), 0U, 25U, 0U},
    {UINT32_C(0x00088440), UINT32_C(0x6A85083B), 128U, 28U, 0U},
    {UINT32_C(0x00000880), UINT32_C(0xBB6948A7), 144U, 30U, 0U},
    {UINT32_C(0x00000000), UINT32_C(0x00000000), 148U, 31U, 0U},
    {UINT32_C(0x84422100), UINT32_C(0x61620443), 149U, 26U, 0U},
    {UINT32_C(0x08844201), UINT32_C(0xD6E60163), 213U, 25U, 0U},
    {UINT32_C(0x00088402), UINT32_C(0x9E26F53D), 341U, 28U, 0U},
    {UINT32_C(0x00000804), UINT32_C(0x71B0E3B1), 357U, 30U, 0U},
    {UINT32_C(0x84422010), UINT32_C(0xE4049063), 361U, 26U, 0U},
    {UINT32_C(0x08844021), UINT32_C(0x089159A7), 425U, 25U, 0U},
    {UINT32_C(0x00088042), UINT32_C(0xE20E6C25), 553U, 28U, 0U},
    {UINT32_C(0x00000084), UINT32_C(0x60D5BA19), 569U, 30U, 0U},
    {UINT32_C(0x42210000), UINT32_C(0xBE6E5413), 573U, 28U, 0U},
    {UINT32_C(0x84420110), UINT32_C(0x9C091045), 589U, 26U, 0U},
    {UINT32_C(0x08840221), UINT32_C(0x81204821), 653U, 26U, 0U},
    {UINT32_C(0x00080442), UINT32_C(0x1DB6EF1D), 717U, 28U, 0U},
    {UINT32_C(0x42201000), UINT32_C(0x7EE1BB3D), 733U, 28U, 0U},
    {UINT32_C(0x84402110), UINT32_C(0x12098103), 749U, 26U, 0U},
    {UINT32_C(0x08804221), UINT32_C(0x207AAD93), 813U, 25U, 0U},
    {UINT32_C(0x00008442), UINT32_C(0xFE056DB5), 941U, 28U, 0U},
    {UINT32_C(0x21000000), UINT32_C(0xDC9C5CD5), 957U, 30U, 0U},
    {UINT32_C(0x42011000), UINT32_C(0xEF452141), 961U, 28U, 0U},
    {UINT32_C(0x84022110), UINT32_C(0x1FE942D3), 977U, 26U, 0U},
    {UINT32_C(0x08044221), UINT32_C(0xFE05BBBD), 1041U, 26U, 0U},
    {UINT32_C(0x20100000), UINT32_C(0x5FC7BDAD), 1105U, 30U, 0U},
    {UINT32_C(0x40211000), UINT32_C(0x4C986485), 1109U, 28U, 0U},
    {UINT32_C(0x80422110), UINT32_C(0x0391FA81), 1125U, 26U, 0U},
    {UINT32_C(0x00844221), UINT32_C(0xE0E0E021), 1189U, 26U, 0U},
    {UINT32_C(0x00000000), UINT32_C(0x00000000), 1253U, 31U, 0U},
    {UINT32_C(0x01100000), UINT32_C(0x4222E94D), 1254U, 30U, 0U},
    {UINT32_C(0x02211000), UINT32_C(0x9C0C35B1), 1258U, 28U, 0U},
    {UINT32_C(0x04422110), UINT32_C(0x42C2C063), 1274U, 25U, 0U}};

static const V3bKingMagic v3b_king_anti_magic[32] = {
    {UINT32_C(0x00000010), UINT32_C(0x691A351D), 1402U, 31U, 0U},
    {UINT32_C(0x00001120), UINT32_C(0xC58EF8B5), 1404U, 29U, 0U},
    {UINT32_C(0x00112240), UINT32_C(0xC541420B), 1412U, 27U, 0U},
    {UINT32_C(0x11224480), UINT32_C(0xFE301103), 1444U, 24U, 0U},
    {UINT32_C(0x00000001), UINT32_C(0xC568927F), 1700U, 31U, 0U},
    {UINT32_C(0x00001102), UINT32_C(0xF3C87E29), 1702U, 29U, 0U},
    {UINT32_C(0x00112204), UINT32_C(0x9C41C20D), 1710U, 27U, 0U},
    {UINT32_C(0x11224408), UINT32_C(0x6F5FFAC3), 1742U, 24U, 0U},
    {UINT32_C(0x00001022), UINT32_C(0x3404528F), 1998U, 29U, 0U},
    {UINT32_C(0x00112044), UINT32_C(0x61030909), 2006U, 27U, 0U},
    {UINT32_C(0x11224088), UINT32_C(0x012840B9), 2038U, 24U, 0U},
    {UINT32_C(0x22448000), UINT32_C(0x6F826023), 2294U, 27U, 0U},
    {UINT32_C(0x00000122), UINT32_C(0x7B3A1E79), 2326U, 29U, 0U},
    {UINT32_C(0x00110244), UINT32_C(0x6A40E40B), 2334U, 27U, 0U},
    {UINT32_C(0x11220488), UINT32_C(0x52C7E0C5), 2366U, 24U, 0U},
    {UINT32_C(0x22440800), UINT32_C(0x764D30C1), 2622U, 27U, 0U},
    {UINT32_C(0x00102244), UINT32_C(0xFF412683), 2654U, 27U, 0U},
    {UINT32_C(0x11204488), UINT32_C(0x64F06EFF), 2686U, 24U, 0U},
    {UINT32_C(0x22408800), UINT32_C(0x444B81C1), 2942U, 27U, 0U},
    {UINT32_C(0x44800000), UINT32_C(0x34EA56E1), 2974U, 29U, 0U},
    {UINT32_C(0x00012244), UINT32_C(0x7EF085A3), 2982U, 27U, 0U},
    {UINT32_C(0x11024488), UINT32_C(0x1FF83D4D), 3014U, 24U, 0U},
    {UINT32_C(0x22048800), UINT32_C(0x3A1E10C1), 3270U, 27U, 0U},
    {UINT32_C(0x44080000), UINT32_C(0xE8F63721), 3302U, 29U, 0U},
    {UINT32_C(0x10224488), UINT32_C(0x60DAE477), 3310U, 24U, 0U},
    {UINT32_C(0x20448800), UINT32_C(0xF01050C3), 3566U, 27U, 0U},
    {UINT32_C(0x40880000), UINT32_C(0x555B10C3), 3598U, 29U, 0U},
    {UINT32_C(0x80000000), UINT32_C(0x6B100D31), 3606U, 31U, 0U},
    {UINT32_C(0x01224488), UINT32_C(0xED52ABFB), 3608U, 24U, 0U},
    {UINT32_C(0x02448800), UINT32_C(0xBEBF5361), 3864U, 27U, 0U},
    {UINT32_C(0x04880000), UINT32_C(0x5419CB33), 3896U, 29U, 0U},
    {UINT32_C(0x08000000), UINT32_C(0x93116E9F), 3904U, 31U, 0U}};

static uint32_t v3b_king_quiet_tbl[3906];
static uint32_t v3b_king_cap_tbl[3906];

static inline uint32_t v3b_king_main_idx(int sq, uint32_t occ) {
    const V3bKingMagic *m = &v3b_king_main_magic[sq];
    return (uint32_t)m->off + (((occ & m->mask) * m->magic) >> m->shift);
}

static inline uint32_t v3b_king_anti_idx(int sq, uint32_t occ) {
    const V3bKingMagic *m = &v3b_king_anti_magic[sq];
    return (uint32_t)m->off + (((occ & m->mask) * m->magic) >> m->shift);
}
#endif

static void v3b_compute_king_diag_state(int sq, uint32_t occ, int d_neg, int d_pos,
                                        uint32_t *quiet_out, uint32_t *cap_out) {
    uint32_t q = 0U;
    uint32_t c = 0U;
    int dirs[2] = {d_neg, d_pos};
    for (int di = 0; di < 2; ++di) {
        int d = dirs[di];
        for (int step = 0; step < 7; ++step) {
            int s = (int)fast_search_king_rays[d][sq][step];
            if (s < 0) break;
            uint32_t sbit = bit_at(s);
            if ((occ & sbit) == 0U) {
                q |= sbit;
            } else {
                if (step < 6) {
                    int next_s = (int)fast_search_king_rays[d][sq][step + 1];
                    if (next_s >= 0 && (occ & bit_at(next_s)) == 0U) {
                        c |= sbit;
                    }
                }
                break;
            }
        }
    }
    *quiet_out = q;
    *cap_out = c;
}

static void v3b_init_king_tables_body(void) {
    for (int sq = 0; sq < 32; ++sq) {
        for (int kind = 0; kind < 2; ++kind) {
            int d_neg = kind == 0 ? 0 : 1;
            int d_pos = kind == 0 ? 3 : 2;
#if MAKHOS_USE_PEXT
            uint32_t mask = kind == 0 ? v3b_king_main_mask[sq] : v3b_king_anti_mask[sq];
            uint32_t base =
                kind == 0 ? (uint32_t)v3b_king_main_off[sq] : (uint32_t)v3b_king_anti_off[sq];
#else
            const V3bKingMagic *meta =
                kind == 0 ? &v3b_king_main_magic[sq] : &v3b_king_anti_magic[sq];
            uint32_t mask = meta->mask;
#endif
            int bits[8];
            int n = 0;
            uint32_t tmp = mask;
            while (tmp != 0U) {
                bits[n++] = pop_lsb(&tmp);
            }
            uint32_t limit = UINT32_C(1) << n;
            for (uint32_t st = 0U; st < limit; ++st) {
                uint32_t occ = 0U;
                for (int i = 0; i < n; ++i) {
                    if (((st >> i) & 1U) != 0U) {
                        occ |= bit_at(bits[i]);
                    }
                }
                uint32_t q = 0U;
                uint32_t c = 0U;
                v3b_compute_king_diag_state(sq, occ, d_neg, d_pos, &q, &c);
#if MAKHOS_USE_PEXT
                uint32_t idx = base + st;
#else
                uint32_t idx = (uint32_t)meta->off + (((occ & mask) * meta->magic) >> meta->shift);
#endif
                v3b_king_quiet_tbl[idx] = q;
                v3b_king_cap_tbl[idx] = c;
            }
        }
    }
}

static MakhosOsOnce v3b_king_init_once = MAKHOS_OS_ONCE_INIT;
MAKHOS_OS_DEFINE_ONCE_FN(v3b_init_king_tables_cb, v3b_init_king_tables_body)
static inline void v3b_ensure_king_tables(void) {
    makhos_os_call_once(&v3b_king_init_once, v3b_init_king_tables_cb);
}

#if (defined(__clang__) || defined(__GNUC__)) && !defined(MAKHOS_STATIC_DISPATCH)
__attribute__((constructor)) static void v3b_king_tables_ctor(void) {
    v3b_ensure_king_tables();
}
#endif

static inline uint32_t v3b_fast_capturers_bitboard_ptr(const Position *position) {
    uint8_t player = position->turn;
    uint32_t own = player == RED ? position->red : position->black;
    uint32_t enemy = player == RED ? position->black : position->red;
    uint32_t occ = position->red | position->black;
    uint32_t empty = ~occ;
    uint32_t capturers = 0U;
    uint32_t men = own & ~position->kings;
    if (men != 0U) {
        if (player == RED) {
            uint32_t t_dl =
                (((empty & UINT32_C(0xF0F0F0F0)) >> 4) | ((empty & UINT32_C(0x07070700)) >> 3)) &
                enemy;
            capturers |=
                (((t_dl & UINT32_C(0xF0F0F0F0)) >> 4) | ((t_dl & UINT32_C(0x07070700)) >> 3)) & men;
            uint32_t t_dr =
                (((empty & UINT32_C(0xE0E0E0E0)) >> 5) | ((empty & UINT32_C(0x0F0F0F00)) >> 4)) &
                enemy;
            capturers |=
                (((t_dr & UINT32_C(0xE0E0E0E0)) >> 5) | ((t_dr & UINT32_C(0x0F0F0F00)) >> 4)) & men;
        } else {
            uint32_t t_ul =
                (((empty & UINT32_C(0x00F0F0F0)) << 4) | ((empty & UINT32_C(0x07070707)) << 5)) &
                enemy;
            capturers |=
                (((t_ul & UINT32_C(0x00F0F0F0)) << 4) | ((t_ul & UINT32_C(0x07070707)) << 5)) & men;
            uint32_t t_ur =
                (((empty & UINT32_C(0x00E0E0E0)) << 3) | ((empty & UINT32_C(0x0F0F0F0F)) << 4)) &
                enemy;
            capturers |=
                (((t_ur & UINT32_C(0x00E0E0E0)) << 3) | ((t_ur & UINT32_C(0x0F0F0F0F)) << 4)) & men;
        }
    }
    uint32_t kings = own & position->kings;
    while (kings != 0U) {
        int sq = pop_lsb(&kings);
        uint32_t caps = v3b_king_cap_tbl[v3b_king_main_idx(sq, occ)] |
                        v3b_king_cap_tbl[v3b_king_anti_idx(sq, occ)];
        if ((caps & enemy) != 0U) {
            capturers |= bit_at(sq);
        }
    }
    return capturers;
}

static inline bool fast_has_capture_bitboard_ptr(const Position *position) {
    uint8_t player = position->turn;
    uint32_t own = player == RED ? position->red : position->black;
    uint32_t enemy = player == RED ? position->black : position->red;
    uint32_t occ = position->red | position->black;
    uint32_t empty = ~occ;
    uint32_t men = own & ~position->kings;
    if (men != 0U) {
        if (player == RED) {
            uint32_t dl =
                (((men & UINT32_C(0x0f0f0f0f)) << 4) | ((men & UINT32_C(0x00e0e0e0)) << 3)) & enemy;
            if (((((dl & UINT32_C(0x0f0f0f0f)) << 4) | ((dl & UINT32_C(0x00e0e0e0)) << 3)) &
                 empty) != 0U)
                return true;
            uint32_t dr =
                (((men & UINT32_C(0x07070707)) << 5) | ((men & UINT32_C(0x00f0f0f0)) << 4)) & enemy;
            if (((((dr & UINT32_C(0x07070707)) << 5) | ((dr & UINT32_C(0x00f0f0f0)) << 4)) &
                 empty) != 0U)
                return true;
        } else {
            uint32_t ul =
                (((men & UINT32_C(0x0f0f0f00)) >> 4) | ((men & UINT32_C(0xe0e0e0e0)) >> 5)) & enemy;
            if (((((ul & UINT32_C(0x0f0f0f00)) >> 4) | ((ul & UINT32_C(0xe0e0e0e0)) >> 5)) &
                 empty) != 0U)
                return true;
            uint32_t ur =
                (((men & UINT32_C(0x07070700)) >> 3) | ((men & UINT32_C(0xf0f0f0f0)) >> 4)) & enemy;
            if (((((ur & UINT32_C(0x07070700)) >> 3) | ((ur & UINT32_C(0xf0f0f0f0)) >> 4)) &
                 empty) != 0U)
                return true;
        }
    }
    uint32_t kings = own & position->kings;
    while (kings != 0U) {
        int sq = pop_lsb(&kings);
        uint32_t caps = v3b_king_cap_tbl[v3b_king_main_idx(sq, occ)] |
                        v3b_king_cap_tbl[v3b_king_anti_idx(sq, occ)];
        if ((caps & enemy) != 0U) return true;
    }
    return false;
}

static inline bool fast_has_quiet_move_bitboard_ptr(const Position *position) {
    uint8_t player = position->turn;
    uint32_t own = player == RED ? position->red : position->black;
    uint32_t empty = ~(position->red | position->black);
    uint32_t kings = own & position->kings;
    uint32_t red_movers = player == RED ? own : kings;
    uint32_t black_movers = player == BLACK ? own : kings;
    uint32_t targets = 0U;
    if (red_movers != 0U) {
        targets |= ((red_movers & UINT32_C(0x0f0f0f0f)) << 4) |
                   ((red_movers & UINT32_C(0x00e0e0e0)) << 3) |
                   ((red_movers & UINT32_C(0x07070707)) << 5) |
                   ((red_movers & UINT32_C(0x00f0f0f0)) << 4);
    }
    if (black_movers != 0U) {
        targets |= ((black_movers & UINT32_C(0x0f0f0f00)) >> 4) |
                   ((black_movers & UINT32_C(0xe0e0e0e0)) >> 5) |
                   ((black_movers & UINT32_C(0x07070700)) >> 3) |
                   ((black_movers & UINT32_C(0xf0f0f0f0)) >> 4);
    }
    return (targets & empty) != 0U;
}

static inline bool fast_has_capture_bitboard(Position position) {
    return fast_has_capture_bitboard_ptr(&position);
}

static inline bool fast_has_quiet_move_bitboard(Position position) {
    return fast_has_quiet_move_bitboard_ptr(&position);
}

static inline bool v3b_append_capture_move(Move *MAKHOS_RESTRICT out_moves,
                                           uint32_t *MAKHOS_RESTRICT out_count, uint32_t out_cap,
                                           const Move *MAKHOS_RESTRICT partial,
                                           const Position *MAKHOS_RESTRICT terminal_position) {
    uint32_t idx = *out_count;
    if (MAKHOS_UNLIKELY(idx >= out_cap)) {
        return false;
    }
    Move *dst = &out_moves[idx];
    *dst = *partial;
    dst->next = *terminal_position;
    dst->next.turn = other(terminal_position->turn);
    *out_count = idx + 1U;
    return true;
}

static void v3b_capture_recursive(const Position *position, int square, bool king,
                                  Move *MAKHOS_RESTRICT partial, Move *MAKHOS_RESTRICT out_moves,
                                  uint32_t *MAKHOS_RESTRICT out_count, uint32_t out_cap,
                                  bool *MAKHOS_RESTRICT overflow) {
    bool continued = false;
    uint8_t player = position->turn;
    uint32_t enemy = player == RED ? position->black : position->red;
    uint32_t occ = position->red | position->black;

    if (!king) {
        int begin = player == RED ? 2 : 0;
        int end = player == RED ? 4 : 2;
        for (int d = begin; d < end; ++d) {
            int captured = (int)v3b_king_step1[d][square];
            int landing = (int)v3b_man_land_step[d][square];
            if (captured < 0 || landing < 0 || (enemy & bit_at(captured)) == 0U ||
                (occ & bit_at(landing)) != 0U) {
                continue;
            }
            continued = true;
            bool promotes = player == RED ? landing >= 28 : landing < 4;
            Position next =
                move_and_capture(*position, player, square, landing, captured, false, promotes);
            if (MAKHOS_UNLIKELY(partial->path_len >= MAKHOS_MAX_PATH ||
                                partial->capture_count >= MAKHOS_MAX_PATH - 1)) {
                *overflow = true;
                return;
            }
            uint8_t saved_promotes = partial->promotes;
            partial->path[partial->path_len++] = (uint8_t)landing;
            partial->captured[partial->capture_count++] = (uint8_t)captured;
            partial->promotes = promotes ? 1 : 0;
            if (promotes) {
                if (MAKHOS_UNLIKELY(
                        !v3b_append_capture_move(out_moves, out_count, out_cap, partial, &next))) {
                    *overflow = true;
                }
            } else {
                v3b_capture_recursive(&next, landing, false, partial, out_moves, out_count, out_cap,
                                      overflow);
            }
            --partial->path_len;
            --partial->capture_count;
            partial->path[partial->path_len] = 0;
            partial->captured[partial->capture_count] = 0;
            partial->promotes = saved_promotes;
            if (MAKHOS_UNLIKELY(*overflow)) return;
        }
    } else {
        uint32_t tm = v3b_king_cap_tbl[v3b_king_main_idx(square, occ)] & enemy;
        uint32_t ta = v3b_king_cap_tbl[v3b_king_anti_idx(square, occ)] & enemy;
        if ((tm | ta) != 0U) {
            uint32_t lt_mask = (UINT32_C(1) << square) - 1U;
            uint32_t gt_mask = ~(lt_mask | (UINT32_C(1) << square));
            uint32_t dir_bits[4] = {tm & lt_mask, ta & lt_mask, ta & gt_mask, tm & gt_mask};
            for (int d = 0; d < 4; ++d) {
                if (dir_bits[d] == 0U) continue;
                int captured = ctz_u32(dir_bits[d]);
                int landing = (int)v3b_king_step1[d][captured];
                continued = true;
                Position next =
                    move_and_capture(*position, player, square, landing, captured, true, false);
                if (MAKHOS_UNLIKELY(partial->path_len >= MAKHOS_MAX_PATH ||
                                    partial->capture_count >= MAKHOS_MAX_PATH - 1)) {
                    *overflow = true;
                    return;
                }
                uint8_t saved_promotes = partial->promotes;
                partial->path[partial->path_len++] = (uint8_t)landing;
                partial->captured[partial->capture_count++] = (uint8_t)captured;
                partial->promotes = 0;
                v3b_capture_recursive(&next, landing, true, partial, out_moves, out_count, out_cap,
                                      overflow);
                --partial->path_len;
                --partial->capture_count;
                partial->path[partial->path_len] = 0;
                partial->captured[partial->capture_count] = 0;
                partial->promotes = saved_promotes;
                if (MAKHOS_UNLIKELY(*overflow)) return;
            }
        }
    }

    if (!continued && partial->capture_count > 0) {
        if (MAKHOS_UNLIKELY(
                !v3b_append_capture_move(out_moves, out_count, out_cap, partial, position))) {
            *overflow = true;
        }
    }
}

static bool v3b_generate_captures_buf(const Position *position, Move *MAKHOS_RESTRICT out_moves,
                                      uint32_t *MAKHOS_RESTRICT out_count, uint32_t out_cap) {
    *out_count = 0U;
    uint32_t remaining = v3b_fast_capturers_bitboard_ptr(position);
    if (remaining == 0U) return true;
    Move partial;
    memset(&partial, 0, sizeof(partial));
    partial.path_len = 1;
    bool overflow = false;
    while (remaining != 0U) {
        int square = pop_lsb(&remaining);
        partial.path[0] = (uint8_t)square;
        bool king = (position->kings & bit_at(square)) != 0U;
        v3b_capture_recursive(position, square, king, &partial, out_moves, out_count, out_cap,
                              &overflow);
        if (MAKHOS_UNLIKELY(overflow)) return false;
    }
    return true;
}

static inline bool v3b_emit_quiet_move(const Position *position, uint8_t player, int square,
                                       int landing, bool king, uint32_t skip_from_to,
                                       Move *MAKHOS_RESTRICT out_moves,
                                       uint32_t *MAKHOS_RESTRICT out_count, uint32_t out_cap) {
    if (MAKHOS_UNLIKELY((((uint32_t)square << 5) | (uint32_t)landing) == skip_from_to)) {
        return true;
    }
    uint32_t idx = *out_count;
    if (MAKHOS_UNLIKELY(idx >= out_cap)) {
        return false;
    }
    bool promotes = !king && (player == RED ? landing >= 28 : landing < 4);
    Move *m = &out_moves[idx];
    m->path[0] = (uint8_t)square;
    m->path[1] = (uint8_t)landing;
    m->path_len = 2;
    m->capture_count = 0;
    m->promotes = promotes ? 1 : 0;
    m->next = quiet_move(*position, player, square, landing, king, promotes);
    *out_count = idx + 1U;
    return true;
}

static bool v3b_generate_quiet_buf(const Position *position, Move *MAKHOS_RESTRICT out_moves,
                                   uint32_t *MAKHOS_RESTRICT out_count, uint32_t out_cap,
                                   uint32_t skip_from_to) {
    uint8_t player = position->turn;
    uint32_t occ = position->red | position->black;
    uint32_t empty = ~occ;
    uint32_t remaining = player == RED ? position->red : position->black;
    const uint32_t *man_targets = player == RED ? v3b_man_quiet_red : v3b_man_quiet_black;
    while (remaining != 0U) {
        int square = pop_lsb(&remaining);
        if ((position->kings & bit_at(square)) == 0U) {
            uint32_t targets = man_targets[square] & empty;
            while (targets != 0U) {
                int landing = pop_lsb(&targets);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(position, player, square, landing, false,
                                                         skip_from_to, out_moves, out_count,
                                                         out_cap))) {
                    return false;
                }
            }
        } else {
            uint32_t mq = v3b_king_quiet_tbl[v3b_king_main_idx(square, occ)];
            uint32_t aq = v3b_king_quiet_tbl[v3b_king_anti_idx(square, occ)];
            uint32_t lt_mask = (UINT32_C(1) << square) - 1U;
            uint32_t gt_mask = ~(lt_mask | (UINT32_C(1) << square));
            uint32_t r0 = mq & lt_mask;
            while (r0 != 0U) {
                int landing = pop_msb(&r0);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(position, player, square, landing, true,
                                                         skip_from_to, out_moves, out_count,
                                                         out_cap)))
                    return false;
            }
            uint32_t r1 = aq & lt_mask;
            while (r1 != 0U) {
                int landing = pop_msb(&r1);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(position, player, square, landing, true,
                                                         skip_from_to, out_moves, out_count,
                                                         out_cap)))
                    return false;
            }
            uint32_t r2 = aq & gt_mask;
            while (r2 != 0U) {
                int landing = pop_lsb(&r2);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(position, player, square, landing, true,
                                                         skip_from_to, out_moves, out_count,
                                                         out_cap)))
                    return false;
            }
            uint32_t r3 = mq & gt_mask;
            while (r3 != 0U) {
                int landing = pop_lsb(&r3);
                if (MAKHOS_UNLIKELY(!v3b_emit_quiet_move(position, player, square, landing, true,
                                                         skip_from_to, out_moves, out_count,
                                                         out_cap)))
                    return false;
            }
        }
    }
    return true;
}

static inline bool v3b_decode_quiet_tt_move(const Position *position, uint16_t sig,
                                            Move *out_move) {
    if (sig == 0U || ((sig >> 10) & 7U) != 0U) return false;
    uint32_t h = (uint32_t)(sig >> 13);
    if (h > 1U) return false;
    int from = (int)(sig & 31U);
    int to = (int)((sig >> 5) & 31U);
    if (from == to) return false;
    uint8_t player = position->turn;
    uint32_t from_bit = bit_at(from);
    uint32_t to_bit = bit_at(to);
    uint32_t own = player == RED ? position->red : position->black;
    uint32_t occ = position->red | position->black;
    if ((own & from_bit) == 0U || (occ & to_bit) != 0U) return false;
    bool king = (position->kings & from_bit) != 0U;
    bool promotes = (h == 1U);
    if (!king) {
        uint32_t legal = player == RED ? v3b_man_quiet_red[from] : v3b_man_quiet_black[from];
        if ((legal & to_bit) == 0U) return false;
        bool exp_promo = player == RED ? to >= 28 : to < 4;
        if (promotes != exp_promo) return false;
    } else {
        if (promotes) return false;
        uint32_t legal = v3b_king_quiet_tbl[v3b_king_main_idx(from, occ)] |
                         v3b_king_quiet_tbl[v3b_king_anti_idx(from, occ)];
        if ((legal & to_bit) == 0U) return false;
    }
    out_move->path[0] = (uint8_t)from;
    out_move->path[1] = (uint8_t)to;
    out_move->path_len = 2;
    out_move->capture_count = 0;
    out_move->promotes = promotes ? 1 : 0;
    out_move->next = quiet_move(*position, player, from, to, king, promotes);
    return true;
}

static inline bool v3b_ensure_move_arena(NativeSearchContext *context) {
    if (MAKHOS_LIKELY(context->move_arena != NULL)) return true;
    context->move_arena = makhos_aligned_calloc64(MAX_MOVES, sizeof(Move));
    if (MAKHOS_UNLIKELY(context->move_arena == NULL)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    ++context->workspace_count;
    return true;
}

static bool v3b_generate_moves_arena(NativeSearchContext *context, const Position *position,
                                     int ply, bool has_cap, const Move *prefilled_first,
                                     uint32_t skip_from_to, Move **out_moves, uint32_t *out_count) {
    if (!v3b_ensure_move_arena(context)) return false;
    if (MAKHOS_LIKELY(context->move_arena_top <= MAX_MOVES - 256U)) {
        Move *buf = &context->move_arena[context->move_arena_top];
        uint32_t cap = MAX_MOVES - context->move_arena_top;
        uint32_t count = 0U;
        bool ok;
        if (has_cap) {
            ok = v3b_generate_captures_buf(position, buf, &count, cap);
        } else {
            if (prefilled_first != NULL) {
                buf[0] = *prefilled_first;
                count = 1U;
            }
            ok = v3b_generate_quiet_buf(position, buf, &count, cap, skip_from_to);
        }
        if (MAKHOS_LIKELY(ok)) {
            context->move_arena_top += count;
            *out_moves = buf;
            *out_count = count;
            return true;
        }
    }
    if (context->workspace[ply] == NULL) {
        context->workspace[ply] = malloc(sizeof(*context->workspace[ply]));
        if (context->workspace[ply] == NULL) {
            context->allocation_failed = true;
            context->stopped = true;
            return false;
        }
        ++context->workspace_count;
    }
    Move *buf = context->workspace[ply]->moves;
    uint32_t count = 0U;
    bool ok;
    if (has_cap) {
        ok = v3b_generate_captures_buf(position, buf, &count, MAX_MOVES);
    } else {
        if (prefilled_first != NULL) {
            buf[0] = *prefilled_first;
            count = 1U;
        }
        ok = v3b_generate_quiet_buf(position, buf, &count, MAX_MOVES, skip_from_to);
    }
    if (MAKHOS_UNLIKELY(!ok)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    context->workspace[ply]->count = count;
    *out_moves = buf;
    *out_count = count;
    return true;
}

static bool generate_moves_fast(Position position, MoveList *MAKHOS_RESTRICT output) {
    if (fast_has_capture_bitboard_ptr(&position)) {
        return v3b_generate_captures_buf(&position, output->moves, &output->count, MAX_MOVES);
    }
    output->count = 0;
    return v3b_generate_quiet_buf(&position, output->moves, &output->count, MAX_MOVES, UINT32_MAX);
}

static bool generate_search_moves(NativeSearchContext *context, Position position, int ply,
                                  MoveList **moves) {
    if (context->workspace[ply] == NULL) {
        context->workspace[ply] = malloc(sizeof(*context->workspace[ply]));
        if (context->workspace[ply] == NULL) {
            context->allocation_failed = true;
            context->stopped = true;
            return false;
        }
        ++context->workspace_count;
    }
    bool generated_ok = generate_moves_fast(position, context->workspace[ply]);
    if (MAKHOS_UNLIKELY(!generated_ok)) {
        context->allocation_failed = true;
        context->stopped = true;
        return false;
    }
    SEARCH_TELEMETRY_INC(context, movegen_calls);
    SEARCH_TELEMETRY_ADD(context, moves_generated, context->workspace[ply]->count);
    *moves = context->workspace[ply];
    return true;
}

/*
 * Determine terminality without materializing every legal move.  A first
 * capture is enough: every capture removes a piece, so its mandatory sequence
 * must eventually end in a complete legal move.  For a flying king, one empty
 * adjacent square is likewise enough to prove that a quiet landing exists.
 * Keep this logic beside the search-only optimization; generate_moves remains
 * the authoritative move generator.
 */
static bool native_has_capture(Position position) {
    static const int directions[4][2] = {{-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
    uint32_t own = pieces_for(position, position.turn);
    uint32_t enemy = pieces_for(position, other(position.turn));
    uint32_t occupancy = occupied(position);
    uint32_t remaining = own;

    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        bool king = (position.kings & bit_at(square)) != 0;
        int row;
        int col;
        index_to_coord(square, &row, &col);
        int begin = king ? 0 : (position.turn == RED ? 2 : 0);
        int end = king ? 4 : (position.turn == RED ? 4 : 2);

        for (int direction_index = begin; direction_index < end; ++direction_index) {
            int dr = directions[direction_index][0];
            int dc = directions[direction_index][1];
            if (!king) {
                int captured = coord_to_index(row + dr, col + dc);
                int landing = coord_to_index(row + 2 * dr, col + 2 * dc);
                if (captured >= 0 && landing >= 0 && (enemy & bit_at(captured)) != 0 &&
                    (occupancy & bit_at(landing)) == 0) {
                    return true;
                }
                continue;
            }

            int scan_row = row + dr;
            int scan_col = col + dc;
            while (true) {
                int target = coord_to_index(scan_row, scan_col);
                if (target < 0) break;
                uint32_t target_bit = bit_at(target);
                if ((occupancy & target_bit) == 0) {
                    scan_row += dr;
                    scan_col += dc;
                    continue;
                }
                if ((enemy & target_bit) != 0) {
                    int landing = coord_to_index(scan_row + dr, scan_col + dc);
                    if (landing >= 0 && (occupancy & bit_at(landing)) == 0) {
                        return true;
                    }
                }
                break;
            }
        }
    }

    return false;
}

/* Qsearch calls capture existence at every captureless leaf.  Preserve the
 * coordinate reference helper above for normal-search terminality; this
 * scoped version replaces only the man coordinate conversion with the same
 * precomputed jump geometry already used by qsearch capture generation.
 * Kings deliberately retain the coordinate scan here until a separately
 * measured, directly differential-tested king-existence implementation exists. */
static bool qsearch_has_capture_fast_man_geometry(Position position) {
    static const int8_t captured_steps[4][32] = {
        {-1, -1, -1, -1, -1, 0,  1,  2,  4,  5,  6,  7,  -1, 8,  9,  10,
         12, 13, 14, 15, -1, 16, 17, 18, 20, 21, 22, 23, -1, 24, 25, 26},
        {-1, -1, -1, -1, 0,  1,  2,  3,  5,  6,  7,  -1, 8,  9,  10, 11,
         13, 14, 15, -1, 16, 17, 18, 19, 21, 22, 23, -1, 24, 25, 26, 27},
        {4,  5,  6,  7,  -1, 8,  9,  10, 12, 13, 14, 15, -1, 16, 17, 18,
         20, 21, 22, 23, -1, 24, 25, 26, 28, 29, 30, 31, -1, -1, -1, -1},
        {5,  6,  7,  -1, 8,  9,  10, 11, 13, 14, 15, -1, 16, 17, 18, 19,
         21, 22, 23, -1, 24, 25, 26, 27, 29, 30, 31, -1, -1, -1, -1, -1}};
    static const int8_t landing_steps[4][32] = {
        {-1, -1, -1, -1, -1, -1, -1, -1, -1, 0,  1,  2,  -1, 4,  5,  6,
         -1, 8,  9,  10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22},
        {-1, -1, -1, -1, -1, -1, -1, -1, 1,  2,  3,  -1, 5,  6,  7,  -1,
         9,  10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1},
        {-1, 8,  9,  10, -1, 12, 13, 14, -1, 16, 17, 18, -1, 20, 21, 22,
         -1, 24, 25, 26, -1, 28, 29, 30, -1, -1, -1, -1, -1, -1, -1, -1},
        {9,  10, 11, -1, 13, 14, 15, -1, 17, 18, 19, -1, 21, 22, 23, -1,
         25, 26, 27, -1, 29, 30, 31, -1, -1, -1, -1, -1, -1, -1, -1, -1}};
    static const int directions[4][2] = {{-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
    uint32_t own = pieces_for(position, position.turn);
    uint32_t enemy = pieces_for(position, other(position.turn));
    uint32_t occupancy = occupied(position);
    uint32_t remaining = own & ~position.kings;
    int begin = position.turn == RED ? 2 : 0;
    int end = position.turn == RED ? 4 : 2;

    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        for (int direction_index = begin; direction_index < end; ++direction_index) {
            int captured = captured_steps[direction_index][square];
            int landing = landing_steps[direction_index][square];
            if (captured >= 0 && landing >= 0 && (enemy & bit_at(captured)) != 0 &&
                (occupancy & bit_at(landing)) == 0) {
                return true;
            }
        }
    }

    remaining = own & position.kings;
    while (remaining != 0) {
        int square = pop_lsb(&remaining);
        int row;
        int col;
        index_to_coord(square, &row, &col);
        for (int direction_index = 0; direction_index < 4; ++direction_index) {
            int dr = directions[direction_index][0];
            int dc = directions[direction_index][1];
            int scan_row = row + dr;
            int scan_col = col + dc;
            while (true) {
                int target = coord_to_index(scan_row, scan_col);
                if (target < 0) break;
                uint32_t target_bit = bit_at(target);
                if ((occupancy & target_bit) == 0) {
                    scan_row += dr;
                    scan_col += dc;
                    continue;
                }
                if ((enemy & target_bit) != 0) {
                    int landing = coord_to_index(scan_row + dr, scan_col + dc);
                    if (landing >= 0 && (occupancy & bit_at(landing)) == 0) {
                        return true;
                    }
                }
                break;
            }
        }
    }

    return false;
}

static bool native_has_legal_move(Position position) {
    return fast_has_quiet_move_bitboard(position) || fast_has_capture_bitboard(position);
}

/* Qsearch's capture-only path has already proved that no capture exists.
 * Check only quiet mobility before declaring a terminal loss; rescanning all
 * capture rays here would duplicate the work just performed by the capture
 * generator.  This helper is intentionally search-only and does not replace
 * the authoritative full move generator. */
static bool native_has_quiet_move(Position position) {
    return fast_has_quiet_move_bitboard(position);
}

static void pack_move(MakhosPackedMove *output, const Move *move) {
    memset(output, 0, sizeof(*output));
    output->path_len = move->path_len;
    output->capture_count = move->capture_count;
    output->promotes = move->promotes;
    memcpy(output->path, move->path, move->path_len);
    memcpy(output->captured, move->captured, move->capture_count);
}

static void store_native_pv_move(NativePVMove *output, const Move *move) {
    pack_move(output, move);
}

static void pack_native_pv_move(MakhosPackedMove *output, const NativePVMove *move) {
    *output = *move;
}

static uint64_t search_mix64(uint64_t value) {
    value ^= value >> 30;
    value *= UINT64_C(0xbf58476d1ce4e5b9);
    value ^= value >> 27;
    value *= UINT64_C(0x94d049bb133111eb);
    return value ^ (value >> 31);
}

static uint64_t search_position_board_component(Position position) {
    return search_mix64(((uint64_t)position.black << 32) | position.red);
}

static uint64_t search_position_state_component(Position position) {
    return ((uint64_t)position.kings << 17) | ((uint64_t)position.turn << 9) |
           position.reversible_plies;
}

static uint64_t search_position_key_from_components(uint64_t board_component,
                                                    uint64_t state_component) {
    uint64_t key = board_component ^ search_mix64(state_component);
    return key == 0 ? UINT64_C(1) : key;
}

static uint64_t search_position_state_input(uint64_t state) {
    const uint64_t state_salt = UINT64_C(0x9e3779b97f4a7c15);
#if MAKHOS_STRICT_SEARCH_POSITION_KEY
    /* The packed fields must be salted bijectively.  OR would erase every
     * state bit that is also set in the salt, creating deterministic TT
     * aliases between different king masks and reversible clocks. */
    return state ^ state_salt;
#else
    return state | state_salt;
#endif
}

static uint64_t search_position_key(Position position) {
    return search_position_key_from_components(
        search_position_board_component(position),
        search_position_state_input(search_position_state_component(position)));
}

#if MAKHOS_TT_CLOCKLESS_KEY
/* Clock-off state: the line clock is reduced to "zero or not" (the NNUE clock
 * bucket 0 differs from 1; a reversible clock only matters below the 79-ply
 * line horizon and for the repetition scan bound, neither of which is stored
 * as a score).  The flag sits at bit 8 and a marker at bit 56: the clocked
 * state never sets either (clock bits 0-7, turn bit 9, kings bits 17-48), so
 * a clockless key never equals a clocked key of another rule set that shares
 * the table, and the salt of every key mode (OR, XOR, compat) leaves both
 * bits intact, unlike bit 0, which the legacy OR salt erases. */
static uint64_t search_position_state_component_clockless(Position position) {
    return ((uint64_t)position.kings << 17) | ((uint64_t)position.turn << 9) | (UINT64_C(1) << 56) |
           (position.reversible_plies != 0 ? UINT64_C(1) << 8 : UINT64_C(0));
}

static uint64_t search_position_state_component_for(bool clock_off, Position position) {
    return clock_off ? search_position_state_component_clockless(position)
                     : search_position_state_component(position);
}

static uint64_t search_position_key_for(bool clock_off, Position position) {
    if (!clock_off) return search_position_key(position);
    return search_position_key_from_components(
        search_position_board_component(position),
        search_position_state_input(search_position_state_component_clockless(position)));
}
#define SEARCH_KEY_FOR(clock_off, position) search_position_key_for((clock_off), (position))
#define SEARCH_STATE_FOR(clock_off, position)                                                      \
    search_position_state_component_for((clock_off), (position))
#else
#define SEARCH_KEY_FOR(clock_off, position) search_position_key(position)
#define SEARCH_STATE_FOR(clock_off, position) search_position_state_component(position)
#endif

static uint64_t search_repetition_key(uint32_t red, uint32_t black, uint32_t kings, uint8_t turn) {
    uint64_t key = search_mix64(((uint64_t)black << 32) | red);
    key ^= search_mix64(((uint64_t)kings << 17) | ((uint64_t)turn << 9) |
                        UINT64_C(0xd1b54a32d192ed03));
    return key == 0 ? UINT64_C(1) : key;
}

static bool same_history_entry(const MakhosHistoryEntry *entry, Position position) {
    return entry->red == position.red && entry->black == position.black &&
           entry->kings == position.kings && entry->turn == position.turn;
}

static void prepare_history_lookup(NativeSearchContext *context) {
    context->history_lookup_ready = false;
    if (context->repetition_limit == 0 || context->initial_history == NULL ||
        context->initial_history_count < 32) {
        return;
    }
#if SIZE_MAX / 2 < UINT32_MAX
    if ((size_t)context->initial_history_count > SIZE_MAX / 2) return;
#endif
    size_t wanted = 16;
    while (wanted < (size_t)context->initial_history_count * 2) {
        if (wanted > SIZE_MAX / 2) return;
        wanted *= 2;
    }
    if (wanted > SIZE_MAX / sizeof(*context->history_lookup)) return;
    if (context->history_lookup_capacity < wanted) {
        NativeHistoryLookupEntry *resized =
            realloc(context->history_lookup, wanted * sizeof(*resized));
        if (resized == NULL) return;
        context->history_lookup = resized;
        context->history_lookup_capacity = wanted;
    }
    memset(context->history_lookup, 0,
           context->history_lookup_capacity * sizeof(*context->history_lookup));
    size_t mask = context->history_lookup_capacity - 1;
    for (uint32_t index = 0; index < context->initial_history_count; ++index) {
        MakhosHistoryEntry entry = context->initial_history[index];
        uint64_t key = search_repetition_key(entry.red, entry.black, entry.kings, entry.turn);
        size_t slot = (size_t)key & mask;
        while (context->history_lookup[slot].key != 0) {
            const MakhosHistoryEntry *stored = &context->history_lookup[slot].entry;
            if (stored->red == entry.red && stored->black == entry.black &&
                stored->kings == entry.kings && stored->turn == entry.turn) {
                /* Preserve the original first-match behavior for duplicates. */
                key = 0;
                break;
            }
            slot = (slot + 1) & mask;
        }
        if (key != 0) {
            context->history_lookup[slot].key = key;
            context->history_lookup[slot].entry = entry;
        }
    }
    context->history_lookup_ready = true;
}

static int search_repetition_count(const NativeSearchContext *context, Position position, int ply
#if MAKHOS_REPETITION_CENSUS
                                   ,
                                   bool qsearch
#endif
) {
    int count = 0;
#if MAKHOS_REPETITION_CENSUS
    NativeSearchContext *mutable_context = (NativeSearchContext *)context;
    MakhosRepetitionCensusTelemetry *census = &mutable_context->repetition_census_telemetry;
    ++census->calls;
    if (qsearch) {
        ++census->qsearch_calls;
    } else {
        ++census->normal_calls;
    }
#endif
    if (context->history_lookup_ready) {
#if MAKHOS_REPETITION_CENSUS
        ++census->initial_hash_calls;
#endif
        uint64_t key =
            search_repetition_key(position.red, position.black, position.kings, position.turn);
        size_t mask = context->history_lookup_capacity - 1;
        size_t slot = (size_t)key & mask;
        while (context->history_lookup[slot].key != 0) {
#if MAKHOS_REPETITION_CENSUS
            ++census->initial_hash_probes;
#endif
            const MakhosHistoryEntry *entry = &context->history_lookup[slot].entry;
            if (same_history_entry(entry, position)) {
                count += entry->count;
#if MAKHOS_REPETITION_CENSUS
                ++census->initial_hits;
#endif
                break;
            }
            slot = (slot + 1) & mask;
        }
    } else if (context->initial_history != NULL) {
#if MAKHOS_REPETITION_CENSUS
        ++census->initial_linear_calls;
#endif
        for (uint32_t index = 0; index < context->initial_history_count; ++index) {
#if MAKHOS_REPETITION_CENSUS
            ++census->initial_linear_entries;
#endif
            const MakhosHistoryEntry *entry = &context->initial_history[index];
            if (same_history_entry(entry, position)) {
                count += entry->count;
#if MAKHOS_REPETITION_CENSUS
                ++census->initial_hits;
#endif
                break;
            }
        }
    }
    int line_begin = context->initial_history != NULL ? 1 : 0;
    int earliest = ply - (int)position.reversible_plies;
    if (earliest < line_begin) earliest = line_begin;
#if MAKHOS_REPETITION_CENSUS
    uint64_t line_entries = 0;
#endif
    for (int index = ply; index >= earliest; index -= 2) {
#if MAKHOS_REPETITION_CENSUS
        ++line_entries;
#endif
        if (same_search_position(context->line[index], position)) {
            ++count;
#if MAKHOS_REPETITION_CENSUS
            ++census->line_matches;
#endif
        }
    }
#if MAKHOS_REPETITION_CENSUS
    census->line_entries += line_entries;
    if (line_entries == 0) {
        ++census->span_zero;
    } else if (line_entries <= 4) {
        ++census->span_1_4;
    } else if (line_entries <= 16) {
        ++census->span_5_16;
    } else {
        ++census->span_17_plus;
    }
    if (count >= context->repetition_limit) {
        ++census->draw_hits;
    }
#endif
    return count;
}

static void prepare_history_lookup_from(NativeSearchContext *context,
                                        const MakhosHistoryEntry *entries, uint32_t entry_count) {
    context->history_lookup_ready = false;
    if (context->repetition_limit == 0 || entries == NULL || entry_count < 32U) {
        return;
    }
#if SIZE_MAX / 2 < UINT32_MAX
    if ((size_t)entry_count > SIZE_MAX / 2U) return;
#endif
    size_t wanted = 16U;
    while (wanted < (size_t)entry_count * 2U) {
        if (wanted > SIZE_MAX / 2U) return;
        wanted *= 2U;
    }
    if (wanted > SIZE_MAX / sizeof(*context->history_lookup)) return;
    if (context->history_lookup_capacity < wanted) {
        NativeHistoryLookupEntry *resized =
            realloc(context->history_lookup, wanted * sizeof(*resized));
        if (resized == NULL) return;
        context->history_lookup = resized;
        context->history_lookup_capacity = wanted;
    }
    memset(context->history_lookup, 0,
           context->history_lookup_capacity * sizeof(*context->history_lookup));
    size_t mask = context->history_lookup_capacity - 1U;
    for (uint32_t index = 0U; index < entry_count; ++index) {
        MakhosHistoryEntry entry = entries[index];
        uint64_t key = search_repetition_key(entry.red, entry.black, entry.kings, entry.turn);
        size_t slot = (size_t)key & mask;
        while (context->history_lookup[slot].key != 0U) {
            const MakhosHistoryEntry *stored = &context->history_lookup[slot].entry;
            if (stored->red == entry.red && stored->black == entry.black &&
                stored->kings == entry.kings && stored->turn == entry.turn) {
                key = 0U;
                break;
            }
            slot = (slot + 1U) & mask;
        }
        if (key != 0U) {
            context->history_lookup[slot].key = key;
            context->history_lookup[slot].entry = entry;
        }
    }
    context->history_lookup_ready = true;
}

static void prepare_root_history_filter(NativeSearchContext *context, const Position *root) {
    context->filtered_history_count = 0U;
    context->has_sub_root_history = false;
    context->filtered_history_ready = false;
    if (context->repetition_limit == 0U) return;
    if (context->initial_history == NULL || context->initial_history_count == 0U) {
        context->history_lookup_ready = false;
        context->filtered_history_ready = true;
        return;
    }
    if ((size_t)context->initial_history_count > context->filtered_history_capacity) {
#if SIZE_MAX <= UINT32_MAX
        if ((size_t)context->initial_history_count >
            SIZE_MAX / sizeof(*context->filtered_history)) {
            return;
        }
#endif
        MakhosHistoryEntry *resized = realloc(
            context->filtered_history, (size_t)context->initial_history_count * sizeof(*resized));
        if (resized == NULL) return;
        context->filtered_history = resized;
        context->filtered_history_capacity = (size_t)context->initial_history_count;
    }
    int r_red = native_count_bits(root->red);
    int r_black = native_count_bits(root->black);
    int r_rmen = native_count_bits(root->red & ~root->kings);
    int r_bmen = native_count_bits(root->black & ~root->kings);
    uint32_t kept = 0U;
    bool sub_root = false;
    for (uint32_t index = 0U; index < context->initial_history_count; ++index) {
        const MakhosHistoryEntry *h = &context->initial_history[index];
        int h_red = native_count_bits(h->red);
        int h_black = native_count_bits(h->black);
        int h_rmen = native_count_bits(h->red & ~h->kings);
        int h_bmen = native_count_bits(h->black & ~h->kings);
        if (h_red <= r_red && h_black <= r_black && h_rmen <= r_rmen && h_bmen <= r_bmen) {
            context->filtered_history[kept++] = *h;
            if (h_red < r_red || h_black < r_black || h_rmen < r_rmen || h_bmen < r_bmen) {
                sub_root = true;
            }
        }
    }
    context->filtered_history_count = kept;
    context->has_sub_root_history = sub_root;
    prepare_history_lookup_from(context, context->filtered_history, kept);
    context->filtered_history_ready = true;
}

static inline int search_repetition_count_ptr(const NativeSearchContext *context,
                                              const Position *position, int ply
#if MAKHOS_REPETITION_CENSUS
                                              ,
                                              bool qsearch
#endif
) {
#if MAKHOS_REPETITION_CENSUS
    return search_repetition_count(context, *position, ply, qsearch);
#else
    if (MAKHOS_LIKELY(context->filtered_history_ready)) {
        /* Catch #1 safe: reversible_plies < ply strictly proves a post-root
         * capture or promotion even under MAKHOS_NO_PROGRESS_OFF (clock-off). */
        if (ply >= 1 && !context->has_sub_root_history && (int)position->reversible_plies < ply) {
            if (position->reversible_plies < 2) return 1;
            int count = 1;
            int earliest = ply - (int)position->reversible_plies;
            for (int index = ply - 2; index >= earliest; index -= 2) {
                if (same_search_position_ptr(&context->line[index], position)) {
                    ++count;
                }
            }
            return count;
        }
        int count = 0;
        if (context->filtered_history_count > 0U) {
            if (context->history_lookup_ready) {
                uint64_t key = search_repetition_key(position->red, position->black,
                                                     position->kings, position->turn);
                size_t mask = context->history_lookup_capacity - 1U;
                size_t slot = (size_t)key & mask;
                while (context->history_lookup[slot].key != 0U) {
                    const MakhosHistoryEntry *entry = &context->history_lookup[slot].entry;
                    if (same_history_entry_ptr(entry, position)) {
                        count += entry->count;
                        break;
                    }
                    slot = (slot + 1U) & mask;
                }
            } else {
                for (uint32_t index = 0U; index < context->filtered_history_count; ++index) {
                    const MakhosHistoryEntry *entry = &context->filtered_history[index];
                    if (same_history_entry_ptr(entry, position)) {
                        count += entry->count;
                        break;
                    }
                }
            }
        }
        int line_begin = context->initial_history != NULL ? 1 : 0;
        int earliest = ply - (int)position->reversible_plies;
        if (earliest < line_begin) earliest = line_begin;
        if (ply >= earliest) {
            ++count;
            for (int index = ply - 2; index >= earliest; index -= 2) {
                if (same_search_position_ptr(&context->line[index], position)) {
                    ++count;
                }
            }
        }
        return count;
    }
    return search_repetition_count(context, *position, ply);
#endif
}

static inline void makhos_ensure_qpc_freq(void) {
    makhos_os_monotonic_init();
}

static inline int64_t search_now_ticks(void) {
    return makhos_os_monotonic_ticks();
}

static inline int64_t search_deadline_ticks_from_now(int64_t now_ticks, int time_ms) {
    return makhos_os_deadline_ticks(now_ticks, time_ms);
}

static double search_now_seconds(void) {
    return makhos_os_monotonic_seconds();
}

static inline bool search_deadline_reached(const NativeSearchContext *context) {
    if (MAKHOS_LIKELY(makhos_os_monotonic_freq() > 0)) {
        return search_now_ticks() >= context->deadline_ticks;
    }
    return search_now_seconds() >= context->deadline;
}

static bool search_time_expired(NativeSearchContext *context) {
#if MAKHOS_PERSISTENT_SMP_POOL
    if (MAKHOS_UNLIKELY(context->stopped)) return true;
    if (MAKHOS_UNLIKELY((context->nodes & UINT64_C(1023)) == 0)) {
        if (MAKHOS_UNLIKELY(context->max_nodes != 0U && context->nodes >= context->max_nodes)) {
            context->stopped = true;
#if MAKHOS_NATIVE_LAZY_SMP
            if (context->lazy_smp_control != NULL) {
                atomic_store_explicit(&context->lazy_smp_control->stop, true, memory_order_release);
            }
#endif
            return true;
        }
        if (MAKHOS_UNLIKELY(atomic_load_explicit(&context->external_stop, memory_order_relaxed))) {
            context->stopped = true;
#if MAKHOS_NATIVE_LAZY_SMP
            if (context->lazy_smp_control != NULL) {
                atomic_store_explicit(&context->lazy_smp_control->stop, true, memory_order_release);
            }
#endif
            return true;
        }
#if MAKHOS_NATIVE_LAZY_SMP
        if (context->lazy_smp_control != NULL) {
            if (atomic_load_explicit(&context->lazy_smp_control->stop, memory_order_relaxed)) {
                context->stopped = true;
                return true;
            }
            if (context->lazy_worker_index == 0U && context->has_deadline &&
                search_deadline_reached(context)) {
                context->stopped = true;
                atomic_store_explicit(&context->lazy_smp_control->stop, true, memory_order_release);
                return true;
            }
            return false;
        }
#endif
        if (context->has_deadline && search_deadline_reached(context)) {
            context->stopped = true;
            return true;
        }
    }
    return false;
#else
    if (context->stopped) return true;
    if ((context->nodes & UINT64_C(1023)) == 0 && context->max_nodes != 0U &&
        context->nodes >= context->max_nodes) {
        context->stopped = true;
#if MAKHOS_NATIVE_LAZY_SMP
        if (context->lazy_smp_control != NULL) {
            atomic_store_explicit(&context->lazy_smp_control->stop, true, memory_order_release);
        }
#endif
        return true;
    }
    if ((context->nodes & UINT64_C(1023)) == 0 &&
        atomic_load_explicit(&context->external_stop, memory_order_relaxed)) {
        context->stopped = true;
#if MAKHOS_NATIVE_LAZY_SMP
        if (context->lazy_smp_control != NULL) {
            atomic_store_explicit(&context->lazy_smp_control->stop, true, memory_order_release);
        }
#endif
        return true;
    }
#if MAKHOS_NATIVE_LAZY_SMP
    if (context->lazy_smp_control != NULL &&
        atomic_load_explicit(&context->lazy_smp_control->stop, memory_order_acquire)) {
        context->stopped = true;
        return true;
    }
#endif
    if (context->has_deadline && (context->nodes & UINT64_C(1023)) == 0 &&
        search_deadline_reached(context)) {
        context->stopped = true;
#if MAKHOS_NATIVE_LAZY_SMP
        if (context->lazy_smp_control != NULL) {
            atomic_store_explicit(&context->lazy_smp_control->stop, true, memory_order_release);
        }
#endif
    }
    return context->stopped;
#endif
}
