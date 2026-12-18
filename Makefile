# Freed — Thai Makhos Engine (C17 + Multi-ISA NNUE + Persistent-Pool Lazy SMP)
# POSIX / Linux / macOS / MSYS2 Makefile (Windows native builds use tools/build/build_universal.ps1)

ifeq ($(origin CC),default)
  CC := clang
endif
PYTHON          ?= python3
ARCH            ?= native
PROFILE         ?= v2
BUILD_DIR       ?= build
UNIVERSAL_TIERS ?= x86-64,sse41-popcnt,avx2,bmi2,avxvnni,avx512vnni
EXTRA_CFLAGS    ?=
EXTRA_LDFLAGS   ?=

UNAME_S      := $(shell uname -s 2>/dev/null || echo Unknown)
EXT          :=
SHLIB_EXT    := .so
OS_CFLAGS    := -D_GNU_SOURCE
SHLIB_CFLAGS := -shared -fPIC
LDFLAGS      := -lpthread -ldl -lm
NNUE_LDFLAGS := -lm

ifeq ($(UNAME_S),Darwin)
  SHLIB_EXT := .dylib
  OS_CFLAGS :=
  LDFLAGS   := -lpthread -lm
endif
ifneq (,$(findstring MINGW,$(UNAME_S))$(findstring MSYS,$(UNAME_S))$(findstring CYGWIN,$(UNAME_S)))
  EXT          := .exe
  SHLIB_EXT    := .dll
  OS_CFLAGS    :=
  SHLIB_CFLAGS := -shared
  LDFLAGS      := -lm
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

BASE_CFLAGS := $(strip -std=c17 -Wall -Wextra -Werror -Wno-unused-function $(OS_CFLAGS) $(EXTRA_CFLAGS))
OPT_CFLAGS  := -O3 $(ARCH_FLAGS)
SAN_CFLAGS  := -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
V2_CFLAGS   := -DMAKHOS_SPEEDPACK_V3=1 -DMAKHOS_SPEEDPACK_V3B=1 -DMAKHOS_PERSISTENT_SMP_POOL=1 \
               -DMAKHOS_NATIVE_LAZY_SMP=1 -DMAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH=1 \
               -DMAKHOS_SHARED_TT=1 -DMAKHOS_LOCKLESS_TT=1 -DMAKHOS_TT_CLUSTER16=1 \
               -DMAKHOS_BITBOARD_FAST_CAPTURE=1 -DMAKHOS_BITBOARD_FAST_QUIET=1 \
               -DMAKHOS_QSEARCH_CAPTURE_ONLY=1 -DMAKHOS_QSEARCH_NO_REDUNDANT_LEGAL=1 \
               -DMAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY=1 \
               -DMAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY=1 \
               -DMAKHOS_QSEARCH_FAST_SEE=1 -DMAKHOS_QSEARCH_SKIP_ROOT_TT=1 \
               -DMAKHOS_FAST_SEARCH_MOVEGEN=1

ifeq ($(PROFILE),v2)
  PROFILE_CFLAGS := $(V2_CFLAGS)
else ifeq ($(PROFILE),baseline)
  PROFILE_CFLAGS :=
else
  $(error Unsupported PROFILE='$(PROFILE)'. Use: v2, baseline)
endif

NATIVE_SRC  := native/makhos_native.c
NATIVE_DEPS := $(NATIVE_SRC) native/makhos_types.h native/makhos_format.h \
               native/makhos_os_sync.h native/makhos_endgame_tb.h native/makhos_tbc_probe.c
NNUE_SRC    := native/makhos_nnue_scalar.c
NNUE_DEPS   := $(NNUE_SRC) native/makhos_nnue_known_hashes.h

NATIVE_BIN  := $(BUILD_DIR)/makhos_native$(EXT)
NATIVE_LIB  := $(BUILD_DIR)/makhos_native$(SHLIB_EXT)
SAN_BIN     := $(BUILD_DIR)/makhos_native_san$(EXT)
SAN_NNUE    := $(BUILD_DIR)/makhos_nnue_scalar_san$(SHLIB_EXT)

RUN_BIN = $(if $(findstring /,$(1)),$(1),./$(1))

.PHONY: all build perft verify sanitize universal test check-nnue clean help

all: build

help:
	@echo "Freed Thai Makhos Engine — Makefile targets:"
	@echo ""
	@echo "  make build [ARCH=...]     Build native CLI + shared library (default ARCH=native, PROFILE=v2)"
	@echo "                            ARCH: native | x86-64 | sse41-popcnt | avx2 | bmi2 | avxvnni | avx512vnni | znver3"
	@echo "                            PROFILE: v2 (SpeedPackV3B + PersistentSmpPool + Lazy SMP) | baseline (plain HCE)"
	@echo "  make perft                Build and verify Perft(1..10) == 861842812"
	@echo "  make verify               Differential movegen verification against makhos/core.py"
	@echo "  make sanitize             ASan + UBSan build and Perft(8) + NNUE scalar smoke"
	@echo "  make universal            Build 6-tier Universal Multi-ISA bundle (tools/build/build_universal.sh)"
	@echo "  make test                 Run Python & native unittest suite"
	@echo "  make check-nnue           Verify generated NNUE SHA-256 header"
	@echo "  make clean                Remove build/ artifacts created by this Makefile"
	@echo ""
	@echo "  Variables: CC=$(CC) PYTHON=$(PYTHON) ARCH=$(ARCH) PROFILE=$(PROFILE) BUILD_DIR=$(BUILD_DIR)"

$(NATIVE_BIN): $(NATIVE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) $(NATIVE_SRC) -o $@ $(LDFLAGS) $(EXTRA_LDFLAGS)

$(NATIVE_LIB): $(NATIVE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) $(SHLIB_CFLAGS) -DMAKHOS_NO_MAIN=1 $(NATIVE_SRC) -o $@ $(LDFLAGS) $(EXTRA_LDFLAGS)

build: $(NATIVE_BIN) $(NATIVE_LIB)

perft: $(NATIVE_BIN)
	@mkdir -p $(BUILD_DIR)
	@rc=0; $(call RUN_BIN,$(NATIVE_BIN)) perft 10 > $(BUILD_DIR)/perft10.txt || rc=$$?; \
	  cat $(BUILD_DIR)/perft10.txt; \
	  test "$$rc" -eq 0 && \
	  tr -d '\r' < $(BUILD_DIR)/perft10.txt | grep -Fx "depth 10: 861842812" > /dev/null
	@echo "Perft(10) PASS: 861842812"

verify: $(NATIVE_BIN)
	$(PYTHON) -B -m makhos verify-native --executable $(NATIVE_BIN)

sanitize: $(NATIVE_DEPS) $(NNUE_DEPS)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(SAN_CFLAGS) $(BASE_CFLAGS) $(V2_CFLAGS) $(NATIVE_SRC) -o $(SAN_BIN) $(LDFLAGS) $(EXTRA_LDFLAGS)
	@rc=0; UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 \
	  $(call RUN_BIN,$(SAN_BIN)) perft 8 > $(BUILD_DIR)/perft8_san.txt || rc=$$?; \
	  cat $(BUILD_DIR)/perft8_san.txt; \
	  test "$$rc" -eq 0 && \
	  tr -d '\r' < $(BUILD_DIR)/perft8_san.txt | grep -Fx "depth 8: 14533014" > /dev/null
	$(CC) $(SAN_CFLAGS) $(BASE_CFLAGS) $(SHLIB_CFLAGS) $(NNUE_SRC) -o $(SAN_NNUE) $(NNUE_LDFLAGS) $(EXTRA_LDFLAGS)
	@echo "Sanitizer smoke PASS"

universal:
	bash tools/build/build_universal.sh \
	  --output $(BUILD_DIR)/universal \
	  --cc $(CC) \
	  --tiers $(UNIVERSAL_TIERS) \
	  --speedpack-v3b \
	  --persistent-smp-pool

check-nnue:
	$(PYTHON) -B tools/nnue2/gen_nnue_sha_header.py --check

test:
	$(PYTHON) -B -m unittest discover -s tests -p "test_*.py" -v

clean:
	rm -f $(NATIVE_BIN) $(NATIVE_LIB) $(SAN_BIN) $(SAN_NNUE) $(BUILD_DIR)/perft10.txt $(BUILD_DIR)/perft8_san.txt
	rm -rf $(BUILD_DIR)/universal
