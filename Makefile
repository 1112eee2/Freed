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
NNUE_FT         ?= 256
NNUE_H          ?= 32
NNUE_BUCKETS    ?= 2
STANDALONE_NNUE ?= 0
MODEL_PIN       ?=
CLANG_FORMAT    ?= clang-format
LLVM_PROFDATA   ?= llvm-profdata
BENCH_DEPTH     ?= 16
EXTRA_CFLAGS    ?=
EXTRA_LDFLAGS   ?=

UNAME_S      := $(shell uname -s 2>/dev/null || echo Unknown)
UNAME_M      := $(shell uname -m 2>/dev/null || echo x86_64)
IS_ARM64     := $(filter arm64 aarch64,$(UNAME_M))
EXT          :=
SHLIB_EXT    := .so
OS_CFLAGS    := -D_GNU_SOURCE
SHLIB_CFLAGS := -shared -fPIC
LDFLAGS      := -lpthread -ldl -lm
NNUE_LDFLAGS := -lm

ifeq ($(UNAME_S),Darwin)
  SHLIB_EXT := .dylib
  OS_CFLAGS := -D_DARWIN_C_SOURCE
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
else ifeq ($(ARCH),armv8)
  ARCH_FLAGS := -march=armv8-a
else ifeq ($(ARCH),armv8-dotprod)
  ARCH_FLAGS := -march=armv8.2-a+dotprod
else ifeq ($(ARCH),apple-silicon)
  ARCH_FLAGS := -mcpu=apple-m1
else
  $(error Unsupported ARCH='$(ARCH)'. Use: native, x86-64, sse41-popcnt, avx2, bmi2, avxvnni, avx512vnni, znver3, armv8, armv8-dotprod, apple-silicon)
endif

BASE_CFLAGS := $(strip -std=c17 -Wall -Wextra -Werror -Wno-unused-function $(OS_CFLAGS) $(EXTRA_CFLAGS))
OPT_CFLAGS  := -O3 $(ARCH_FLAGS)
SAN_CFLAGS  := -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
V2_CFLAGS   := -DMAKHOS_SHARED_TT=1 -DMAKHOS_LOCKLESS_TT=1 -DMAKHOS_TT_CLUSTER16=1 \
               -DMAKHOS_NATIVE_LAZY_SMP=1 -DMAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH=1 \
               -DMAKHOS_PERSISTENT_SMP_POOL=1

ifeq ($(PROFILE),v2)
  PROFILE_CFLAGS := $(V2_CFLAGS)
else ifeq ($(PROFILE),baseline)
  PROFILE_CFLAGS :=
else
  $(error Unsupported PROFILE='$(PROFILE)'. Use: v2, baseline)
endif

NATIVE_SRC  := native/makhos_native.c
NATIVE_DEPS := $(NATIVE_SRC) $(wildcard native/core/*.h native/core/*.c) \
               native/makhos_types.h native/makhos_format.h \
               native/makhos_os_sync.h native/makhos_endgame_tb.h native/makhos_tbc_probe.c
NNUE_SRC    := native/makhos_nnue_scalar.c
NNUE_DEPS   := $(NNUE_SRC) native/makhos_nnue_known_hashes.h

NATIVE_BIN  := $(BUILD_DIR)/makhos_native$(EXT)
NATIVE_LIB  := $(BUILD_DIR)/makhos_native$(SHLIB_EXT)
FREED_BIN   := $(BUILD_DIR)/freed$(EXT)
FREED_OBJ_DIR := $(BUILD_DIR)/freed_objs
SAN_BIN     := $(BUILD_DIR)/makhos_native_san$(EXT)
SAN_NNUE    := $(BUILD_DIR)/makhos_nnue_scalar_san$(SHLIB_EXT)
SAN_FREED   := $(BUILD_DIR)/freed_san$(EXT)
PGO_DIR     := $(BUILD_DIR)/pgo
PIC_FLAG    := $(filter -fPIC,$(SHLIB_CFLAGS))
IS_CLANG    := $(findstring clang,$(shell $(CC) --version 2>/dev/null | head -n 1))

STANDALONE_BASE_CFLAGS := $(BASE_CFLAGS) -Inative
STANDALONE_TIER_COMMON := $(STANDALONE_BASE_CFLAGS) $(V2_CFLAGS) \
                          -DMAKHOS_STRICT_SEARCH_POSITION_KEY=1 \
                          -DMAKHOS_SEARCH_TB_DRAW=1 -DMAKHOS_SEARCH_TB_WDL=1 \
                          -DMAKHOS_SEARCH_TB_CLOCKLESS=1 -DMAKHOS_NULL_EVAL_GUARD=1 \
                          -DMAKHOS_LMR_LOG=1 -DMAKHOS_HISTORY_GRAVITY=1 \
                          -DMAKHOS_HISTORY_MALUS=1 -DMAKHOS_SINGULAR=1 \
                          -DMAKHOS_NULL_VERIFY=1 -DMAKHOS_TT_CLOCKLESS_KEY=1 \
                          -DMAKHOS_TUNABLE=1 -DMAKHOS_SMART_TIME=1 -DMAKHOS_SMART_TIME_V2=1 \
                          -DMAKHOS_SMP_FRONTIER_VOTE=1 -DMAKHOS_NMP_TAINT_VERIFY=1 \
                          -DMAKHOS_NMP_TAINT_SMP_ONLY=1 -DMAKHOS_QSEARCH_CAPTURE_ONLY=1 \
                          -DMAKHOS_FAST_QUIET_MOBILITY=1 \
                          -DMAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY=1 \
                          -DMAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY=1 \
                          -DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS=1 \
                          -DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY=1 \
                          -DMAKHOS_FAST_SEARCH_MOVEGEN=1 -DMAKHOS_TT_PREFETCH=1 \
                          -DMAKHOS_SPEEDPACK_V3=1 -DMAKHOS_SPEEDPACK_V3B=1

ifeq ($(STANDALONE_NNUE),1)
  STANDALONE_TIER_COMMON += -DMAKHOS_NNUE_SEARCH_CANDIDATE=1 -DMAKHOS_NNUE_FAST_AVX2=1 \
                            -DMAKHOS_NNUE_U2=1 -DMAKHOS_NNUE_U3=1 -DMAKHOS_NNUE_SPARSE_L1=1 \
                            -DMAKHOS_NNUE_BUCKETS=$(NNUE_BUCKETS) \
                            -DMAKHOS_NNUE_FEATURE_WIDTH=$(NNUE_FT) \
                            -DMAKHOS_NNUE_HIDDEN_WIDTH=$(NNUE_H)
  ifneq ($(MODEL_PIN),)
    STANDALONE_TIER_COMMON += -include $(MODEL_PIN)
  endif
else
  STANDALONE_TIER_COMMON += -DMAKHOS_NNUE_SEARCH_CANDIDATE=0
endif

STANDALONE_HOST_OBJS := $(FREED_OBJ_DIR)/freed_inflate.o \
                        $(FREED_OBJ_DIR)/freed_book.o \
                        $(FREED_OBJ_DIR)/freed_uci.o \
                        $(FREED_OBJ_DIR)/freed_main.o
ifneq ($(IS_ARM64),)
  STANDALONE_TIER_OBJS     := $(FREED_OBJ_DIR)/tier_arm64-neon.o \
                              $(FREED_OBJ_DIR)/tier_arm64-dotprod.o
  STANDALONE_DISPATCH_DEFS := -DFREED_HAS_TIER_ARM64_NEON=1 -DFREED_HAS_TIER_ARM64_DOTPROD=1
  STANDALONE_HOST_ARCH     := -march=armv8-a
else
  STANDALONE_TIER_OBJS     := $(FREED_OBJ_DIR)/tier_x86-64.o \
                              $(FREED_OBJ_DIR)/tier_sse41-popcnt.o \
                              $(FREED_OBJ_DIR)/tier_avx2.o \
                              $(FREED_OBJ_DIR)/tier_bmi2.o \
                              $(FREED_OBJ_DIR)/tier_avxvnni.o \
                              $(FREED_OBJ_DIR)/tier_avx512vnni.o
  STANDALONE_DISPATCH_DEFS := -DFREED_HAS_TIER_X86_64=1 -DFREED_HAS_TIER_SSE41_POPCNT=1 \
                              -DFREED_HAS_TIER_AVX2=1 -DFREED_HAS_TIER_BMI2=1 \
                              -DFREED_HAS_TIER_AVXVNNI=1 -DFREED_HAS_TIER_AVX512VNNI=1
  STANDALONE_HOST_ARCH     := -march=x86-64
endif
STANDALONE_DEPS := $(NATIVE_DEPS) $(wildcard native/freed_*.c native/freed_*.h native/freed_*.inl native/simd/*.inl) \
                   native/makhos_cpuid_inline.h
ifeq ($(STANDALONE_NNUE),1)
  STANDALONE_DEPS += native/makhos_nnue_scalar.c native/makhos_nnue_incremental.c \
                     native/makhos_nnue_avx2.c native/makhos_nnue_avx2_update.c \
                     native/makhos_nnue_known_hashes.h
endif

# Exclude auto-generated and SHA-256 provenance-bound files from clang-format
FORMAT_EXCLUDE := native/makhos_nnue_known_hashes.h \
                  native/makhos_native.c \
                  native/makhos_tb4.c \
                  native/makhos_tb5.c \
                  native/makhos_tb6.c \
                  native/makhos_tb_clockless.c \
                  native/makhos_types.h \
                  native/makhos_format.h
FORMAT_FILES   := $(filter-out $(FORMAT_EXCLUDE),$(sort $(wildcard native/*.c native/*.h native/core/*.c native/core/*.h native/simd/*.inl tests/*.c)))

RUN_BIN = $(if $(findstring /,$(1)),$(1),./$(1))

.PHONY: all build standalone profile-build bench perft verify sanitize nnue-parity universal format format-check test check-nnue clean help

all: build

help:
	@echo "Freed Thai Makhos Engine — Makefile targets:"
	@echo ""
	@echo "  make build [ARCH=...]     Build native CLI + shared library (default ARCH=native, PROFILE=v2)"
	@echo "                            ARCH: native | x86-64 | sse41-popcnt | avx2 | bmi2 | avxvnni | avx512vnni | znver3 | armv8 | armv8-dotprod | apple-silicon"
	@echo "                            PROFILE: v2 (SpeedPackV3B + PersistentSmpPool + Lazy SMP) | baseline (plain HCE)"
	@echo "  make standalone           Build 6-tier static-dispatch standalone UCI binary $(FREED_BIN)"
	@echo "                            (set STANDALONE_NNUE=1 [MODEL_PIN=hdr.h] to include NNUE)"
	@echo "  make profile-build        Build PGO-optimized native CLI + shared library using the fixed bench suite"
	@echo "  make bench [BENCH_DEPTH=] Run the locked multi-phase benchmark suite (default depth $(BENCH_DEPTH))"
	@echo "  make perft                Build and verify Perft(1..10) == 861842812"
	@echo "  make verify               Differential movegen verification against makhos/core.py"
	@echo "  make sanitize             ASan + UBSan build and Perft(8) + NNUE scalar smoke"
	@echo "  make universal            Build 6-tier Universal Multi-ISA bundle (tools/build/build_universal.sh)"
	@echo "  make format               Format eligible C/H sources in place with clang-format"
	@echo "  make format-check         Verify eligible C/H sources match .clang-format"
	@echo "  make test                 Run Python & native unittest suite"
	@echo "  make check-nnue           Verify generated NNUE SHA-256 header"
	@echo "  make clean                Remove build/ artifacts created by this Makefile"
	@echo ""
	@echo "  Variables: CC=$(CC) PYTHON=$(PYTHON) ARCH=$(ARCH) PROFILE=$(PROFILE) NNUE_FT=$(NNUE_FT) NNUE_H=$(NNUE_H) BUILD_DIR=$(BUILD_DIR)"

$(NATIVE_BIN): $(NATIVE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) $(NATIVE_SRC) -o $@ $(LDFLAGS) $(EXTRA_LDFLAGS)

$(NATIVE_LIB): $(NATIVE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) $(SHLIB_CFLAGS) -DMAKHOS_NO_MAIN=1 $(NATIVE_SRC) -o $@ $(LDFLAGS) $(EXTRA_LDFLAGS)

build: $(NATIVE_BIN) $(NATIVE_LIB)

$(FREED_OBJ_DIR)/tier_x86-64.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) -O3 -march=x86-64 $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=0 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=0 -DFREED_TIER_NAME=x86-64 -DFREED_TIER_ENTRY=freed_tier_ops_x86_64 -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_sse41-popcnt.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) -O3 -march=x86-64 -msse4.1 -mpopcnt $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=1 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=1 -DFREED_TIER_NAME=sse41-popcnt -DFREED_TIER_ENTRY=freed_tier_ops_sse41_popcnt -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_avx2.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) -O3 -march=x86-64 -mavx2 -mfma -mpopcnt -mbmi $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=2 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=2 -DFREED_TIER_NAME=avx2 -DFREED_TIER_ENTRY=freed_tier_ops_avx2 -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_bmi2.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) -O3 -march=x86-64 -mavx2 -mfma -mpopcnt -mbmi -mbmi2 $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=3 -DMAKHOS_USE_PEXT=1 -DFREED_TIER_ID=3 -DFREED_TIER_NAME=bmi2 -DFREED_TIER_ENTRY=freed_tier_ops_bmi2 -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_avxvnni.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) -O3 -march=x86-64 -mavx2 -mfma -mpopcnt -mbmi -mbmi2 -mavxvnni $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=4 -DMAKHOS_USE_PEXT=1 -DFREED_TIER_ID=4 -DFREED_TIER_NAME=avxvnni -DFREED_TIER_ENTRY=freed_tier_ops_avxvnni -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_avx512vnni.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) -O3 -march=x86-64 -mavx512f -mavx512bw -mavx512dq -mavx512vl -mavx512vnni -mpopcnt -mbmi -mbmi2 $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=5 -DMAKHOS_USE_PEXT=1 -DFREED_TIER_ID=5 -DFREED_TIER_NAME=avx512vnni -DFREED_TIER_ENTRY=freed_tier_ops_avx512vnni -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_arm64-neon.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) -O3 -march=armv8-a $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=10 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=10 -DFREED_TIER_NAME=arm64-neon -DFREED_TIER_ENTRY=freed_tier_ops_arm64_neon -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_arm64-dotprod.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) -O3 -march=armv8.2-a+dotprod $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=11 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=11 -DFREED_TIER_NAME=arm64-dotprod -DFREED_TIER_ENTRY=freed_tier_ops_arm64_dotprod -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/%.o: native/%.c $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) -O3 $(STANDALONE_HOST_ARCH) $(STANDALONE_BASE_CFLAGS) $(STANDALONE_DISPATCH_DEFS) -c $< -o $@

$(FREED_BIN): $(STANDALONE_TIER_OBJS) $(STANDALONE_HOST_OBJS)
	@mkdir -p $(@D)
	$(CC) $(STANDALONE_TIER_OBJS) $(STANDALONE_HOST_OBJS) -o $@ $(LDFLAGS) $(EXTRA_LDFLAGS)

standalone: $(FREED_BIN)

bench: $(NATIVE_BIN)
	$(call RUN_BIN,$(NATIVE_BIN)) bench $(BENCH_DEPTH)

profile-build: $(NATIVE_DEPS)
	@rm -rf $(PGO_DIR)
	@mkdir -p $(PGO_DIR) $(dir $(NATIVE_BIN)) $(dir $(NATIVE_LIB))
ifneq ($(IS_CLANG),)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) -fprofile-generate=$(PGO_DIR) $(NATIVE_SRC) -o $(PGO_DIR)/makhos_native_pgo_gen$(EXT) $(LDFLAGS) $(EXTRA_LDFLAGS)
	LLVM_PROFILE_FILE="$(PGO_DIR)/freed-%p.profraw" $(call RUN_BIN,$(PGO_DIR)/makhos_native_pgo_gen$(EXT)) bench $(BENCH_DEPTH)
	$(LLVM_PROFDATA) merge -output=$(PGO_DIR)/freed.profdata $(PGO_DIR)/freed-*.profraw
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) -fprofile-use=$(PGO_DIR)/freed.profdata -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date $(NATIVE_SRC) -o $(NATIVE_BIN) $(LDFLAGS) $(EXTRA_LDFLAGS)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) $(SHLIB_CFLAGS) -DMAKHOS_NO_MAIN=1 -fprofile-use=$(PGO_DIR)/freed.profdata -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin $(NATIVE_SRC) -o $(NATIVE_LIB) $(LDFLAGS) $(EXTRA_LDFLAGS)
else
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) $(PIC_FLAG) -fprofile-generate=$(PGO_DIR) -c $(NATIVE_SRC) -o $(PGO_DIR)/makhos_native_pgo.o
	$(CC) $(OPT_CFLAGS) $(PGO_DIR)/makhos_native_pgo.o -fprofile-generate=$(PGO_DIR) -o $(PGO_DIR)/makhos_native_pgo_gen$(EXT) $(LDFLAGS) $(EXTRA_LDFLAGS)
	$(call RUN_BIN,$(PGO_DIR)/makhos_native_pgo_gen$(EXT)) bench $(BENCH_DEPTH)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) $(PIC_FLAG) -fprofile-use=$(PGO_DIR) -fprofile-correction -Wno-missing-profile -c $(NATIVE_SRC) -o $(PGO_DIR)/makhos_native_pgo.o
	$(CC) $(OPT_CFLAGS) $(PGO_DIR)/makhos_native_pgo.o -o $(NATIVE_BIN) $(LDFLAGS) $(EXTRA_LDFLAGS)
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) $(PROFILE_CFLAGS) $(PIC_FLAG) -DMAKHOS_NO_MAIN=1 -fprofile-use=$(PGO_DIR) -fprofile-correction -Wno-missing-profile -c $(NATIVE_SRC) -o $(PGO_DIR)/makhos_native_pgo.o
	$(CC) $(OPT_CFLAGS) $(SHLIB_CFLAGS) $(PGO_DIR)/makhos_native_pgo.o -o $(NATIVE_LIB) $(LDFLAGS) $(EXTRA_LDFLAGS)
endif
	@rm -rf $(PGO_DIR)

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
ifneq ($(IS_ARM64),)
	$(CC) $(SAN_CFLAGS) $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=10 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=10 -DFREED_TIER_NAME=arm64-neon -DFREED_TIER_ENTRY=freed_tier_ops_arm64_neon -c native/freed_tier_tu.c -o $(BUILD_DIR)/freed_san_tier.o
	$(CC) $(SAN_CFLAGS) $(STANDALONE_BASE_CFLAGS) -DFREED_HAS_TIER_ARM64_NEON=1 \
	  $(BUILD_DIR)/freed_san_tier.o native/freed_inflate.c native/freed_book.c native/freed_uci.c native/freed_main.c \
	  -o $(SAN_FREED) $(LDFLAGS) $(EXTRA_LDFLAGS)
else
	$(CC) $(SAN_CFLAGS) $(STANDALONE_TIER_COMMON) -DMAKHOS_ISA_TIER=0 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=0 -DFREED_TIER_NAME=x86-64 -DFREED_TIER_ENTRY=freed_tier_ops_x86_64 -c native/freed_tier_tu.c -o $(BUILD_DIR)/freed_san_tier.o
	$(CC) $(SAN_CFLAGS) $(STANDALONE_BASE_CFLAGS) -DFREED_HAS_TIER_X86_64=1 \
	  $(BUILD_DIR)/freed_san_tier.o native/freed_inflate.c native/freed_book.c native/freed_uci.c native/freed_main.c \
	  -o $(SAN_FREED) $(LDFLAGS) $(EXTRA_LDFLAGS)
endif
	@UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 \
	  $(call RUN_BIN,$(SAN_FREED)) --version
	@UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 \
	  $(call RUN_BIN,$(SAN_FREED)) bench 10 > /dev/null
	@echo "Sanitizer smoke PASS"

nnue-parity: $(STANDALONE_DEPS) tests/test_nnue_simd_parity.c
	@mkdir -p $(BUILD_DIR)
ifneq ($(IS_ARM64),)
	$(CC) -O3 -march=armv8-a $(BASE_CFLAGS) -Inative -DMAKHOS_ISA_TIER=10 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_neon$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_neon$(EXT))
	$(CC) -O3 -march=armv8.2-a+dotprod $(BASE_CFLAGS) -Inative -DMAKHOS_ISA_TIER=11 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_dotprod$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_dotprod$(EXT))
	$(CC) -O3 -march=armv8-a $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_V5=1 -DMAKHOS_ISA_TIER=10 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v5_neon$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v5_neon$(EXT))
	$(CC) -O3 -march=armv8.2-a+dotprod $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_V5=1 -DMAKHOS_ISA_TIER=11 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v5_dotprod$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v5_dotprod$(EXT))
	$(CC) -O3 -march=armv8-a $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=10 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_b8_neon$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_b8_neon$(EXT))
	$(CC) -O3 -march=armv8.2-a+dotprod $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=11 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_b8_dotprod$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_b8_dotprod$(EXT))
	$(CC) -O3 -march=armv8-a $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=12 -DMAKHOS_ISA_TIER=10 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_b12_neon$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_b12_neon$(EXT))
	$(CC) -O3 -march=armv8.2-a+dotprod $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=12 -DMAKHOS_ISA_TIER=11 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_b12_dotprod$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_b12_dotprod$(EXT))
else
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity$(EXT))
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_V5=1 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v5$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v5$(EXT))
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_b8$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_b8$(EXT))
	$(CC) $(OPT_CFLAGS) $(BASE_CFLAGS) -Inative -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=12 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_b12$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_b12$(EXT))
endif

universal:
	bash tools/build/build_universal.sh \
	  --output $(BUILD_DIR)/universal \
	  --cc $(CC) \
	  --tiers $(UNIVERSAL_TIERS) \
	  --feature-width $(NNUE_FT) \
	  --hidden-width $(NNUE_H) \
	  --speedpack-v3b \
	  --persistent-smp-pool

check-nnue:
	$(PYTHON) -B tools/nnue2/gen_nnue_sha_header.py --check

format:
	@test -n "$(FORMAT_FILES)"
	$(CLANG_FORMAT) -i --style=file $(FORMAT_FILES)

format-check:
	@test -n "$(FORMAT_FILES)"
	$(CLANG_FORMAT) --dry-run --Werror --style=file $(FORMAT_FILES)

test:
	$(PYTHON) -B -m unittest discover -s tests -p "test_*.py" -v

clean:
	rm -f $(NATIVE_BIN) $(NATIVE_LIB) $(FREED_BIN) $(SAN_BIN) $(SAN_NNUE) $(SAN_FREED) $(BUILD_DIR)/freed_san_tier.o $(BUILD_DIR)/perft10.txt $(BUILD_DIR)/perft8_san.txt
	rm -rf $(BUILD_DIR)/universal $(PGO_DIR) $(FREED_OBJ_DIR)
