# Freed — Thai Makhos Engine (C17 + Multi-ISA NNUE + Persistent-Pool Lazy SMP)
# POSIX / Linux / macOS / MSYS2 Makefile (Windows native builds use tools/build/build_universal.ps1)

CC        ?= clang
PYTHON    ?= python3
ARCH      ?= native
BUILD_DIR ?= build
EXT       ?=
SHLIB_EXT ?= .so

UNAME_S := $(shell uname -s 2>/dev/null || echo Unknown)
ifeq ($(UNAME_S),Darwin)
  SHLIB_EXT := .dylib
endif
ifneq (,$(findstring MINGW,$(UNAME_S))$(findstring MSYS,$(UNAME_S))$(findstring CYGWIN,$(UNAME_S)))
  EXT       := .exe
  SHLIB_EXT := .dll
endif

# Architecture flags matching Freed's 6-tier Universal ISA hierarchy
ifeq ($(ARCH),native)
  ARCH_FLAGS := -march=native
else ifeq ($(ARCH),x86-64)
  ARCH_FLAGS := -march=x86-64
else ifeq ($(ARCH),sse41-popcnt)
  ARCH_FLAGS := -march=x86-64 -msse4.1 -mpopcnt
else ifeq ($(ARCH),avx2)
  ARCH_FLAGS := -march=x86-64 -mavx2 -mfma -mpopcnt -mbmi
else ifeq ($(ARCH),bmi2)
  ARCH_FLAGS := -march=x86-64 -mavx2 -mfma -mpopcnt -mbmi -mbmi2
else ifeq ($(ARCH),avxvnni)
  ARCH_FLAGS := -march=x86-64 -mavx2 -mfma -mpopcnt -mbmi -mbmi2 -mavxvnni
else ifeq ($(ARCH),avx512vnni)
  ARCH_FLAGS := -march=x86-64 -mavx512f -mavx512bw -mavx512dq -mavx512vl -mavx512vnni -mpopcnt -mbmi -mbmi2
else ifeq ($(ARCH),znver3)
  ARCH_FLAGS := -march=znver3
else
  $(error Unsupported ARCH='$(ARCH)'. Use: native, x86-64, sse41-popcnt, avx2, bmi2, avxvnni, avx512vnni, znver3)
endif

BASE_CFLAGS := -std=c17 -Wall -Wextra -Werror -Wno-unused-function -D_GNU_SOURCE
OPT_CFLAGS  := -O3 $(ARCH_FLAGS)
SAN_CFLAGS  := -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
LDFLAGS     := -lpthread -ldl -lm
SAN_FLAGS   := -DMAKHOS_SPEEDPACK_V3=1 -DMAKHOS_SPEEDPACK_V3B=1 -DMAKHOS_PERSISTENT_SMP_POOL=1 \
               -DMAKHOS_NATIVE_LAZY_SMP=1 -DMAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH=1 \
               -DMAKHOS_SHARED_TT=1 -DMAKHOS_LOCKLESS_TT=1 -DMAKHOS_TT_CLUSTER16=1 \
               -DMAKHOS_BITBOARD_FAST_CAPTURE=1 -DMAKHOS_BITBOARD_FAST_QUIET=1 \
               -DMAKHOS_QSEARCH_CAPTURE_ONLY=1 -DMAKHOS_QSEARCH_NO_REDUNDANT_LEGAL=1 \
               -DMAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY=1 \
               -DMAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY=1 \
               -DMAKHOS_QSEARCH_FAST_SEE=1 -DMAKHOS_QSEARCH_SKIP_ROOT_TT=1 \
               -DMAKHOS_FAST_SEARCH_MOVEGEN=1

NATIVE_BIN  := $(BUILD_DIR)/makhos_native$(EXT)
NATIVE_LIB  := $(BUILD_DIR)/makhos_native$(SHLIB_EXT)
SAN_BIN     := $(BUILD_DIR)/makhos_native_san$(EXT)
SAN_NNUE    := $(BUILD_DIR)/makhos_nnue_scalar_san$(SHLIB_EXT)

.PHONY: all build perft verify sanitize universal test check-nnue clean help

all: build

help:
	@echo "Freed Thai Makhos Engine — Makefile targets:"
	@echo ""
	@echo "  make build [ARCH=...]     Build native CLI + shared library (default ARCH=native)"
	@echo "                            ARCH: native | x86-64 | sse41-popcnt | avx2 | bmi2 | avxvnni | avx512vnni | znver3"
	@echo "  make perft                Build and verify Perft(1..10) == 861842812"
	@echo "  make verify               Differential movegen verification against makhos/core.py"
	@echo "  make sanitize             ASan + UBSan build and Perft(8) + NNUE scalar smoke"
	@echo "  make universal            Build 6-tier Universal Multi-ISA bundle (tools/build/build_universal.sh)"
	@echo "  make test                 Run Python & native unittest suite"
	@echo "  make check-nnue           Verify generated NNUE SHA-256 header"
	@echo "  make clean                Remove build/ artifacts created by this Makefile"

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(NATIVE_BIN): native/makhos_native.c | $(BUILD_DIR)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) native/makhos_native.c -o $@ $(LDFLAGS)

$(NATIVE_LIB): native/makhos_native.c | $(BUILD_DIR)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) -shared -fPIC -DMAKHOS_NO_MAIN=1 native/makhos_native.c -o $@ $(LDFLAGS)

build: $(NATIVE_BIN) $(NATIVE_LIB)

perft: $(NATIVE_BIN)
	@./$(NATIVE_BIN) perft 10 | tee $(BUILD_DIR)/perft10.txt
	@grep -Fx "depth 10: 861842812" $(BUILD_DIR)/perft10.txt > /dev/null
	@echo "Perft(10) PASS: 861842812"

verify: $(NATIVE_BIN)
	$(PYTHON) -B -m makhos verify-native --executable $(NATIVE_BIN)

sanitize: | $(BUILD_DIR)
	$(CC) $(SAN_CFLAGS) $(BASE_CFLAGS) $(SAN_FLAGS) native/makhos_native.c -o $(SAN_BIN) $(LDFLAGS)
	UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 \
		./$(SAN_BIN) perft 8 | tee $(BUILD_DIR)/perft8_san.txt
	@grep -Fx "depth 8: 14533014" $(BUILD_DIR)/perft8_san.txt > /dev/null
	$(CC) $(SAN_CFLAGS) $(BASE_CFLAGS) -shared -fPIC native/makhos_nnue_scalar.c -o $(SAN_NNUE) -lm
	@echo "Sanitizer smoke PASS"

universal:
	bash tools/build/build_universal.sh \
		--output $(BUILD_DIR)/universal \
		--cc $(CC) \
		--speedpack-v3b \
		--persistent-smp-pool

check-nnue:
	$(PYTHON) -B tools/nnue2/gen_nnue_sha_header.py --check

test:
	$(PYTHON) -B -m unittest discover -s tests -p "test_*.py" -v

clean:
	rm -f $(NATIVE_BIN) $(NATIVE_LIB) $(SAN_BIN) $(SAN_NNUE) $(BUILD_DIR)/perft10.txt $(BUILD_DIR)/perft8_san.txt
	rm -rf $(BUILD_DIR)/universal
