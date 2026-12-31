/* Single-threaded pin, decode and publication tests. Compile with -include synth_pin.h. */
#define _CRT_SECURE_NO_WARNINGS
#define MAKHOS_NO_MAIN 1
#define MAKHOS_API static
#define MAKHOS_NNUE_SEARCH_CANDIDATE 1
#define MAKHOS_NNUE_RUNTIME_INCLUDED 1

#include "freed_config.h"
#ifdef TEST_WRONG_SOURCE_PIN
/* Full binary pin still matches, but the source identity in the header must fail. */
#undef MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256
#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256 {0}
#endif
#include "makhos_nnue_avx2_update.c"
#include "makhos_native.c"

#define CHECK(expr)                                                                                \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            fprintf(stderr, "FAIL %s: %s\n", #expr, makhos_search_nnue_last_error());              \
            free(data);                                                                            \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main(int argc, char **argv) {
    uint8_t *data = NULL;
    size_t length = 0;
    CHECK(argc == 2 && read_file(argv[1], &data, &length) && length > HEADER_BYTES);
    CHECK(makhos_search_nnue_load_model_memory(NULL, length) == 1);
    CHECK(makhos_search_nnue_load_model_memory(data, 0) == 1);
    CHECK(makhos_search_nnue_load_model_memory(data, length - 1) == 3);
    data[0] ^= 1;
    CHECK(makhos_search_nnue_load_model_memory(data, length) == 3);
    CHECK(makhos_nnue_scalar_load_memory(data, length, native_nnue_source_model_sha256) == NULL);
    data[0] ^= 1;
    data[HEADER_BYTES] ^= 1;
    CHECK(makhos_search_nnue_load_model_memory(data, length) == 3);
    CHECK(makhos_nnue_incremental_load_memory(data, length, native_nnue_source_model_sha256) ==
          NULL);
    data[HEADER_BYTES] ^= 1;
    CHECK(!makhos_search_nnue_ready());
#ifdef TEST_WRONG_SOURCE_PIN
    CHECK(makhos_search_nnue_load_model_memory(data, length) == 4);
    CHECK(!makhos_search_nnue_ready());
    puts("PASS matching SHA / incompatible source header: 4, no publication");
#else
    CHECK(makhos_search_nnue_load_model_memory(data, length) == 0);
    CHECK(makhos_search_nnue_ready());
    const void *active = native_nnue_model;
    CHECK(makhos_search_nnue_load_model(argv[1]) == 0);
    data[0] ^= 1;
    CHECK(makhos_search_nnue_load_model_memory(data, length) == 3);
    CHECK(makhos_search_nnue_ready() && native_nnue_model == active);
    puts("PASS null/empty: 1; truncated/header/payload: 3; immutable publication");
#endif
    free(data);
    return 0;
}
