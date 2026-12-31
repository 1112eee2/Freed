# Freed V3.1.0 — Thai Makhos Engine (Pure C17 Multi-ISA MKNNUE9 + Persistent-Pool Lazy SMP)
# Linux / macOS / MSYS2 Makefile (Windows native builds use .\build.ps1)

ifeq ($(origin CC),default)
  CC := clang
endif
PYTHON          ?= python3
BUILD_DIR       ?= build
STANDALONE_NNUE ?= 1
EMBED_MODEL     ?=
ifneq ($(strip $(EMBED_MODEL)),)
  ifeq ($(STANDALONE_NNUE),0)
    $(error EMBED_MODEL requires STANDALONE_NNUE=1)
  endif
endif
export FREED_NET_PATH := $(subst \,/,$(EMBED_MODEL))
MODEL_PIN       ?=
PGO_MODEL       ?= model.mknnue
PGO_DEPTH       ?= 16
BENCH_DEPTH     ?= 16
CLANG_FORMAT    ?= clang-format
SIMD_EMU        ?=
MODEL_URL       ?= https://github.com/1112eee2/Freed/releases/download/net-c3496de6/model.mknnue
MODEL_SHA256    := c3496de6d5067acd37177df025b823749df45e179a480746d48720b47e1e820c
RULESET_SHA256  := 77528addc0e08b17217346c511c7c4084bad4af48789955c3ec85ef76a64871f
EXTRA_CFLAGS    ?=
EXTRA_LDFLAGS   ?=

UNAME_S      := $(shell uname -s 2>/dev/null || echo Unknown)
UNAME_M      := $(shell uname -m 2>/dev/null || echo x86_64)
IS_ARM64     := $(filter arm64 aarch64,$(UNAME_M))
EXT          :=
OS_CFLAGS    := -D_GNU_SOURCE
LDFLAGS      := -lpthread -ldl -lm
NNUE_LDFLAGS := -lm

ifeq ($(UNAME_S),Darwin)
  OS_CFLAGS     := -D_DARWIN_C_SOURCE
  LDFLAGS       := -lpthread -lm
  LLVM_PROFDATA ?= xcrun llvm-profdata
else
  LLVM_PROFDATA ?= llvm-profdata
endif
ifneq (,$(findstring MINGW,$(UNAME_S))$(findstring MSYS,$(UNAME_S))$(findstring CYGWIN,$(UNAME_S)))
  EXT          := .exe
  OS_CFLAGS    :=
  LDFLAGS      :=
  NNUE_LDFLAGS :=
endif

IS_CLANG := $(findstring clang,$(shell $(CC) --version 2>/dev/null | head -n 1))
ifneq ($(IS_CLANG),)
  ALIGN_CFLAGS := $(if $(IS_ARM64),,-mllvm -align-all-functions=5)
else
  ALIGN_CFLAGS := -falign-functions=32
endif

BASE_CFLAGS := $(strip -std=c17 -fno-math-errno -Wall -Wextra -Werror -Wno-unused-function -Inative $(OS_CFLAGS) $(EXTRA_CFLAGS))
OPT_CFLAGS  := -O3 $(ALIGN_CFLAGS)
SAN_CFLAGS  := -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
TSAN_CFLAGS := -O1 -g -fsanitize=thread

FREED_BIN     := $(BUILD_DIR)/freed$(EXT)
FREED_OBJ_DIR := $(BUILD_DIR)/freed_objs
PGO_DIR       := $(BUILD_DIR)/pgo

TIER_COMMON := $(BASE_CFLAGS) -DMAKHOS_NNUE_SEARCH_CANDIDATE=$(STANDALONE_NNUE)
ifneq ($(MODEL_PIN),)
  TIER_COMMON += -include $(MODEL_PIN)
endif

STANDALONE_HOST_OBJS := $(FREED_OBJ_DIR)/freed_inflate.o \
                        $(FREED_OBJ_DIR)/freed_book.o \
                        $(FREED_OBJ_DIR)/freed_uci.o \
                        $(FREED_OBJ_DIR)/freed_main.o \
                        $(FREED_OBJ_DIR)/freed_embedded_net.o

ifneq ($(IS_ARM64),)
  STANDALONE_TIER_OBJS     := $(FREED_OBJ_DIR)/tier_arm64-neon.o \
                              $(FREED_OBJ_DIR)/tier_arm64-dotprod.o
  STANDALONE_DISPATCH_DEFS := -DFREED_HAS_TIER_ARM64_NEON=1 -DFREED_HAS_TIER_ARM64_DOTPROD=1
  STANDALONE_HOST_ARCH     := -march=armv8-a
  HOST_TEST_ARCH           := -march=armv8-a -DMAKHOS_ISA_TIER=10 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1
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
  HOST_TEST_ARCH           := -march=x86-64 -DMAKHOS_ISA_TIER=0 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0
endif

STANDALONE_DEPS := $(wildcard native/*.c native/*.h native/*.inl native/core/*.c native/core/*.h native/simd/*.inl)

FORMAT_EXCLUDE := native/freed_v3_model_pin.h \
                  native/makhos_nnue_known_hashes.h \
                  native/makhos_native.c \
                  native/makhos_types.h \
                  native/makhos_format.h \
                  tests/movegen_golden.h
FORMAT_FILES   := $(filter-out $(FORMAT_EXCLUDE),$(sort $(wildcard native/*.c native/*.h native/core/*.c native/core/*.h native/simd/*.inl tests/*.c tests/*.h)))

RUN_BIN = $(if $(findstring /,$(1)),$(1),./$(1))

.PHONY: all standalone profile-build net bench perft test-movegen nnue-parity sanitize tsan check-ruleset check-pins format format-check test clean help

all: standalone

help:
	@echo "Freed V3.1.0 — Pure C17 Multi-ISA Thai Makhos Engine"
	@echo ""
	@echo "  make standalone           Build multi-ISA standalone UCI binary $(FREED_BIN) (NNUE=1 by default; opt in with EMBED_MODEL=path)"
	@echo "  make profile-build        Build PGO-optimized standalone $(FREED_BIN) (requires PGO_MODEL=<path> when NNUE=1)"
	@echo "  make net                  Download and SHA-256 verify pinned MKNNUE9 model.mknnue"
	@echo "  make bench [BENCH_DEPTH=] Run locked 8-position benchmark (default depth $(BENCH_DEPTH))"
	@echo "  make perft                Verify Perft(1..10) == 861842812"
	@echo "  make test-movegen         Verify LMR 75/223, 256 golden positions, and 1M ref-vs-fast movegen"
	@echo "  make nnue-parity          Verify 0-drift scalar-vs-SIMD NNUE parity across all ISA tiers"
	@echo "  make sanitize             ASan + UBSan on MKNNUE9 search, PARITY_GUARD, 4T SMP, and standalone UCI"
	@echo "  make tsan                 ThreadSanitizer on 4T Lazy SMP V3 with MKNNUE9"
	@echo "  make check-ruleset        Verify RULESET.json SHA-256 contract"
	@echo "  make format               Format eligible C/H sources in place with clang-format"
	@echo "  make format-check         Verify eligible C/H sources match .clang-format"
	@echo "  make test                 Run standalone UCI/CLI smoke test suite"
	@echo "  make clean                Remove $(BUILD_DIR) artifacts"

# x86-64 6-tier translation units
$(FREED_OBJ_DIR)/tier_x86-64.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) -march=x86-64 $(TIER_COMMON) -DMAKHOS_ISA_TIER=0 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=0 -DFREED_TIER_NAME=x86-64 -DFREED_TIER_ENTRY=freed_tier_ops_x86_64 -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_sse41-popcnt.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) -march=x86-64-v2 $(TIER_COMMON) -DMAKHOS_ISA_TIER=1 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=1 -DFREED_TIER_NAME=sse41-popcnt -DFREED_TIER_ENTRY=freed_tier_ops_sse41_popcnt -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_avx2.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) -march=x86-64 -mavx2 -mfma -mpopcnt -mbmi -mlzcnt -mmovbe $(TIER_COMMON) -DMAKHOS_ISA_TIER=2 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=2 -DFREED_TIER_NAME=avx2 -DFREED_TIER_ENTRY=freed_tier_ops_avx2 -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_bmi2.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) -march=x86-64-v3 $(TIER_COMMON) -DMAKHOS_ISA_TIER=3 -DMAKHOS_USE_PEXT=1 -DFREED_TIER_ID=3 -DFREED_TIER_NAME=bmi2 -DFREED_TIER_ENTRY=freed_tier_ops_bmi2 -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_avxvnni.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) -march=x86-64-v3 -mavxvnni $(TIER_COMMON) -DMAKHOS_ISA_TIER=4 -DMAKHOS_USE_PEXT=1 -DFREED_TIER_ID=4 -DFREED_TIER_NAME=avxvnni -DFREED_TIER_ENTRY=freed_tier_ops_avxvnni -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_avx512vnni.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) -march=x86-64-v4 -mavx512vnni $(TIER_COMMON) -DMAKHOS_ISA_TIER=5 -DMAKHOS_USE_PEXT=1 -DFREED_TIER_ID=5 -DFREED_TIER_NAME=avx512vnni -DFREED_TIER_ENTRY=freed_tier_ops_avx512vnni -c native/freed_tier_tu.c -o $@

# ARM64 2-tier translation units
$(FREED_OBJ_DIR)/tier_arm64-neon.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) -march=armv8-a $(TIER_COMMON) -DMAKHOS_ISA_TIER=10 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=10 -DFREED_TIER_NAME=arm64-neon -DFREED_TIER_ENTRY=freed_tier_ops_arm64_neon -c native/freed_tier_tu.c -o $@

$(FREED_OBJ_DIR)/tier_arm64-dotprod.o: $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) -march=armv8.2-a+dotprod $(TIER_COMMON) -DMAKHOS_ISA_TIER=11 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0 -DFREED_TIER_ID=11 -DFREED_TIER_NAME=arm64-dotprod -DFREED_TIER_ENTRY=freed_tier_ops_arm64_dotprod -c native/freed_tier_tu.c -o $@

# Recheck both name and content, even on a switch to an older file or back to
# external-only. Keep the stamp mtime stable on a no-op invocation.
.PHONY: FORCE
FORCE:

$(FREED_OBJ_DIR)/embed.stamp: FORCE
	@mkdir -p $(@D)
	@set -e; \
	digest=none; \
	if [ -n "$$FREED_NET_PATH" ]; then \
	  test -s "$$FREED_NET_PATH" || { echo "Missing or empty EMBED_MODEL"; exit 1; }; \
	  if command -v sha256sum >/dev/null 2>&1; then digest=$$(sha256sum < "$$FREED_NET_PATH"); \
	  else digest=$$(shasum -a 256 < "$$FREED_NET_PATH"); fi; \
	fi; \
	printf '%s\n%s\n' "$$FREED_NET_PATH" "$$digest" > "$@.tmp"; \
	if cmp -s "$@.tmp" "$@"; then rm -f "$@.tmp"; else mv "$@.tmp" "$@"; fi

# Keep the blob out of tier, LTO and PGO objects, including probe and sanitizer links.
NET_CFLAGS := $(STANDALONE_HOST_ARCH) $(filter-out -flto% -fprofile%,$(BASE_CFLAGS))
$(FREED_OBJ_DIR)/freed_embedded_net.o: native/freed_embedded_net.c native/freed_embedded_net.h $(FREED_OBJ_DIR)/embed.stamp
	$(CC) $(NET_CFLAGS) $(if $(strip $(EMBED_MODEL)),-DFREED_EMBED_PATH="\"$$FREED_NET_PATH\"") -c $< -o $@

$(STANDALONE_TIER_OBJS): $(MODEL_PIN)

$(FREED_OBJ_DIR)/%.o: native/%.c $(STANDALONE_DEPS)
	@mkdir -p $(@D)
	$(CC) $(OPT_CFLAGS) $(STANDALONE_HOST_ARCH) $(BASE_CFLAGS) $(STANDALONE_DISPATCH_DEFS) -c $< -o $@

$(FREED_BIN): $(STANDALONE_TIER_OBJS) $(STANDALONE_HOST_OBJS)
	@mkdir -p $(@D)
	$(CC) $(STANDALONE_TIER_OBJS) $(STANDALONE_HOST_OBJS) -o $@ $(LDFLAGS) $(EXTRA_LDFLAGS)

ifneq ($(strip $(EMBED_MODEL)),)
	@set -e; d=$$(mktemp -d); \
	trap 'rm -f "$$d/freed$(EXT)"; rmdir "$$d"' EXIT; \
	cp "$@" "$$d/freed$(EXT)"; \
	(cd "$$d" && ./freed$(EXT) bench 1) || { rm -f "$@"; exit 1; }
endif

standalone: $(FREED_BIN)

net:
	@curl -fsSL "$(MODEL_URL)" -o model.mknnue.tmp
	@if command -v sha256sum >/dev/null 2>&1; then \
	  got=$$(sha256sum model.mknnue.tmp | awk '{print $$1}'); \
	else \
	  got=$$(shasum -a 256 model.mknnue.tmp | awk '{print $$1}'); \
	fi; \
	test "$$got" = "$(MODEL_SHA256)" || { rm -f model.mknnue.tmp; echo "ERROR: model SHA-256 mismatch (got $$got, expected $(MODEL_SHA256))"; exit 1; }
	@mv model.mknnue.tmp model.mknnue
	@echo "Verified model.mknnue ($(MODEL_SHA256))"

profile-build: $(STANDALONE_DEPS)
	@rm -rf $(PGO_DIR) $(FREED_OBJ_DIR)
	@mkdir -p $(PGO_DIR) $(FREED_OBJ_DIR)
	@if [ "$(STANDALONE_NNUE)" = "1" ] && [ ! -f "$(PGO_MODEL)" ]; then \
	  echo "ERROR: PGO_MODEL='$(PGO_MODEL)' not found (pass PGO_MODEL=/path/to/model.mknnue or run make net)"; exit 1; \
	fi
ifneq ($(IS_CLANG),)
	@set -e; \
	MODEL_ARG=""; \
	if [ "$(STANDALONE_NNUE)" = "1" ]; then MODEL_ARG="--nnue-model $(PGO_MODEL)"; fi; \
	if [ -n "$(IS_ARM64)" ]; then \
	  TIERS="arm64-neon:10:freed_tier_ops_arm64_neon:FREED_HAS_TIER_ARM64_NEON:-march=armv8-a -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0|arm64-dotprod:11:freed_tier_ops_arm64_dotprod:FREED_HAS_TIER_ARM64_DOTPROD:-march=armv8.2-a+dotprod -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0"; \
	else \
	  TIERS="x86-64:0:freed_tier_ops_x86_64:FREED_HAS_TIER_X86_64:-march=x86-64 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0|sse41-popcnt:1:freed_tier_ops_sse41_popcnt:FREED_HAS_TIER_SSE41_POPCNT:-march=x86-64-v2 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 -DMAKHOS_USE_PEXT=0|avx2:2:freed_tier_ops_avx2:FREED_HAS_TIER_AVX2:-march=x86-64 -mavx2 -mfma -mpopcnt -mbmi -mlzcnt -mmovbe -DMAKHOS_USE_PEXT=0|bmi2:3:freed_tier_ops_bmi2:FREED_HAS_TIER_BMI2:-march=x86-64-v3 -DMAKHOS_USE_PEXT=1|avxvnni:4:freed_tier_ops_avxvnni:FREED_HAS_TIER_AVXVNNI:-march=x86-64-v3 -mavxvnni -DMAKHOS_USE_PEXT=1|avx512vnni:5:freed_tier_ops_avx512vnni:FREED_HAS_TIER_AVX512VNNI:-march=x86-64-v4 -mavx512vnni -DMAKHOS_USE_PEXT=1"; \
	fi; \
	for src in freed_inflate freed_book freed_uci; do \
	  $(CC) $(OPT_CFLAGS) $(STANDALONE_HOST_ARCH) $(BASE_CFLAGS) -c native/$$src.c -o $(PGO_DIR)/$$src.o; \
	done; \
	$(CC) $(NET_CFLAGS) -c native/freed_embedded_net.c -o $(PGO_DIR)/freed_embedded_net.o; \
	FALLBACK_PROF=""; \
	OLD_IFS="$$IFS"; IFS="|"; \
	for spec in $$TIERS; do \
	  IFS=":"; set -- $$spec; TNAME=$$1; TID=$$2; TSYM=$$3; TDEF=$$4; TARCH=$$5; IFS="$$OLD_IFS"; \
	  TDIR="$(PGO_DIR)/$$TNAME"; mkdir -p "$$TDIR"; \
	  $(CC) $(OPT_CFLAGS) $$TARCH $(TIER_COMMON) -DMAKHOS_ISA_TIER=$$TID -DFREED_TIER_ID=$$TID -DFREED_TIER_NAME=$$TNAME -DFREED_TIER_ENTRY=$$TSYM -fprofile-generate=$$TDIR -mllvm -vp-counters-per-site=6 -c native/freed_tier_tu.c -o "$$TDIR/tier.o"; \
	  $(CC) $(OPT_CFLAGS) $(STANDALONE_HOST_ARCH) $(BASE_CFLAGS) -D$$TDEF=1 -c native/freed_main.c -o "$$TDIR/main.o"; \
	  $(CC) "$$TDIR/tier.o" $(PGO_DIR)/freed_inflate.o $(PGO_DIR)/freed_book.o $(PGO_DIR)/freed_uci.o $(PGO_DIR)/freed_embedded_net.o "$$TDIR/main.o" -fprofile-generate=$$TDIR -o "$$TDIR/probe$(EXT)" $(LDFLAGS); \
	  if "$$TDIR/probe$(EXT)" --isa $$TNAME --version >/dev/null 2>&1; then \
	    LLVM_PROFILE_FILE="$$TDIR/freed_%p.profraw" "$$TDIR/probe$(EXT)" --isa $$TNAME $$MODEL_ARG bench $(PGO_DEPTH) >/dev/null; \
	    $(LLVM_PROFDATA) merge -output="$$TDIR/merged.profdata" "$$TDIR"/freed_*.profraw; \
	    FALLBACK_PROF="$$TDIR/merged.profdata"; \
	  fi; \
	  IFS="|"; \
	done; \
	for spec in $$TIERS; do \
	  IFS=":"; set -- $$spec; TNAME=$$1; TID=$$2; TSYM=$$3; TDEF=$$4; TARCH=$$5; IFS="$$OLD_IFS"; \
	  PFLAGS=""; \
	  if [ -f "$(PGO_DIR)/$$TNAME/merged.profdata" ]; then \
	    PFLAGS="-fprofile-use=$(PGO_DIR)/$$TNAME/merged.profdata -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date"; \
	  elif [ -n "$$FALLBACK_PROF" ]; then \
	    PFLAGS="-fprofile-use=$$FALLBACK_PROF -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin"; \
	  fi; \
	  $(CC) $(OPT_CFLAGS) $$TARCH $(TIER_COMMON) -DMAKHOS_ISA_TIER=$$TID -DFREED_TIER_ID=$$TID -DFREED_TIER_NAME=$$TNAME -DFREED_TIER_ENTRY=$$TSYM $$PFLAGS -c native/freed_tier_tu.c -o "$(FREED_OBJ_DIR)/tier_$$TNAME.o"; \
	  IFS="|"; \
	done; \
	IFS="$$OLD_IFS"
	@$(MAKE) $(STANDALONE_HOST_OBJS) $(FREED_BIN) CC="$(CC)" BUILD_DIR="$(BUILD_DIR)" STANDALONE_NNUE="$(STANDALONE_NNUE)" MODEL_PIN="$(MODEL_PIN)" EXTRA_CFLAGS="$(EXTRA_CFLAGS)" EXTRA_LDFLAGS="$(EXTRA_LDFLAGS)"
else
	@$(MAKE) $(FREED_BIN) CC="$(CC)" BUILD_DIR="$(BUILD_DIR)" STANDALONE_NNUE="$(STANDALONE_NNUE)" MODEL_PIN="$(MODEL_PIN)" EXTRA_CFLAGS="$(EXTRA_CFLAGS)" EXTRA_LDFLAGS="$(EXTRA_LDFLAGS)"
endif
	@rm -rf $(PGO_DIR)

bench: $(FREED_BIN)
	$(call RUN_BIN,$(FREED_BIN)) bench $(BENCH_DEPTH)

perft: $(FREED_BIN)
	@mkdir -p $(BUILD_DIR)
	@rc=0; $(call RUN_BIN,$(FREED_BIN)) perft 10 > $(BUILD_DIR)/perft10.txt || rc=$$?; \
	  cat $(BUILD_DIR)/perft10.txt; \
	  test "$$rc" -eq 0 && \
	  tr -d '\r' < $(BUILD_DIR)/perft10.txt | grep -Fx "depth 10: 861842812" > /dev/null
	@echo "Perft(10) PASS: 861842812"

test-movegen: $(STANDALONE_DEPS) tests/test_movegen_diff.c tests/movegen_golden.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(OPT_CFLAGS) $(HOST_TEST_ARCH) $(BASE_CFLAGS) -Itests tests/test_movegen_diff.c -o $(BUILD_DIR)/test_movegen_diff$(EXT) $(LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_movegen_diff$(EXT)) 1000000

nnue-parity: $(STANDALONE_DEPS) tests/test_nnue_simd_parity.c
	@mkdir -p $(BUILD_DIR)
ifneq ($(IS_ARM64),)
	$(CC) $(OPT_CFLAGS) -march=armv8-a $(BASE_CFLAGS) -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=10 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_neon$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_neon$(EXT))
	$(CC) $(OPT_CFLAGS) -march=armv8.2-a+dotprod $(BASE_CFLAGS) -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=11 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_dotprod$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_dotprod$(EXT))
else
	$(CC) $(OPT_CFLAGS) -march=x86-64 $(BASE_CFLAGS) -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=0 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_x86_64$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_x86_64$(EXT))
	$(CC) $(OPT_CFLAGS) -march=x86-64-v2 $(BASE_CFLAGS) -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=1 -DMAKHOS_NNUE_ALLOW_NON_AVX2=1 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_sse41$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_sse41$(EXT))
	$(CC) $(OPT_CFLAGS) -march=x86-64 -mavx2 -mfma -mpopcnt -mbmi -mlzcnt -mmovbe $(BASE_CFLAGS) -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=2 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_avx2$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_avx2$(EXT))
	$(CC) $(OPT_CFLAGS) -march=x86-64-v3 $(BASE_CFLAGS) -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=3 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_bmi2$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_bmi2$(EXT))
	$(CC) $(OPT_CFLAGS) -march=x86-64-v3 -mavxvnni $(BASE_CFLAGS) -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=4 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_avxvnni$(EXT) $(NNUE_LDFLAGS)
	@if [ -n "$(SIMD_EMU)" ]; then \
	  $(SIMD_EMU) $(BUILD_DIR)/test_nnue_parity_v9_avxvnni$(EXT); \
	elif grep -qw avx_vnni /proc/cpuinfo 2>/dev/null; then \
	  $(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_avxvnni$(EXT)); \
	else \
	  echo "SKIP avxvnni runtime parity (host lacks AVX-VNNI; compile PASS)"; \
	fi
	$(CC) $(OPT_CFLAGS) -march=x86-64-v4 -mavx512vnni $(BASE_CFLAGS) -DMAKHOS_NNUE_V9=1 -DMAKHOS_NNUE_BUCKETS=8 -DMAKHOS_ISA_TIER=5 tests/test_nnue_simd_parity.c -o $(BUILD_DIR)/test_nnue_parity_v9_avx512vnni$(EXT) $(NNUE_LDFLAGS)
	@if [ -n "$(SIMD_EMU)" ]; then \
	  $(SIMD_EMU) $(BUILD_DIR)/test_nnue_parity_v9_avx512vnni$(EXT); \
	elif grep -qw avx512_vnni /proc/cpuinfo 2>/dev/null; then \
	  $(call RUN_BIN,$(BUILD_DIR)/test_nnue_parity_v9_avx512vnni$(EXT)); \
	else \
	  echo "SKIP avx512vnni runtime parity (host lacks AVX-512 VNNI; compile PASS)"; \
	fi
endif

sanitize: $(STANDALONE_DEPS) tests/gen_synth_v9.c tests/test_v3_search_nnue.c tests/test_nnue_memory.c
	@mkdir -p $(BUILD_DIR)/san
	$(CC) -O2 $(BASE_CFLAGS) tests/gen_synth_v9.c -o $(BUILD_DIR)/san/gen_synth_v9$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/san/gen_synth_v9$(EXT)) $(BUILD_DIR)/san/synth.mknnue $(BUILD_DIR)/san/synth_pin.h
	@set -e; for mode in normal wrong_source; do \
	  flag=""; if [ "$$mode" = wrong_source ]; then flag=-DTEST_WRONG_SOURCE_PIN; fi; \
	  $(CC) $(SAN_CFLAGS) $(HOST_TEST_ARCH) $(BASE_CFLAGS) -include $(BUILD_DIR)/san/synth_pin.h $$flag tests/test_nnue_memory.c -o $(BUILD_DIR)/san/test_memory$(EXT) $(LDFLAGS) $(EXTRA_LDFLAGS); \
	  ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 $(call RUN_BIN,$(BUILD_DIR)/san/test_memory$(EXT)) $(BUILD_DIR)/san/synth.mknnue; \
	done
	$(CC) $(SAN_CFLAGS) $(HOST_TEST_ARCH) $(BASE_CFLAGS) -include $(BUILD_DIR)/san/synth_pin.h -DMAKHOS_NNUE_PARITY_GUARD=1 tests/test_v3_search_nnue.c -o $(BUILD_DIR)/san/test_v3_nnue_san$(EXT) $(LDFLAGS) $(EXTRA_LDFLAGS)
	@UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 \
	  $(call RUN_BIN,$(BUILD_DIR)/san/test_v3_nnue_san$(EXT)) $(BUILD_DIR)/san/synth.mknnue $(BUILD_DIR)/san 8
	$(CC) $(SAN_CFLAGS) $(HOST_TEST_ARCH) $(BASE_CFLAGS) -DMAKHOS_NNUE_SEARCH_CANDIDATE=1 -include $(BUILD_DIR)/san/synth_pin.h -DFREED_TIER_ID=$(if $(IS_ARM64),10,0) -DFREED_TIER_NAME=$(if $(IS_ARM64),arm64-neon,x86-64) -DFREED_TIER_ENTRY=$(if $(IS_ARM64),freed_tier_ops_arm64_neon,freed_tier_ops_x86_64) -c native/freed_tier_tu.c -o $(BUILD_DIR)/san/tier_san.o
	$(CC) $(NET_CFLAGS) -c native/freed_embedded_net.c -o $(BUILD_DIR)/san/freed_embedded_net.o
	$(CC) $(SAN_CFLAGS) $(BASE_CFLAGS) -D$(if $(IS_ARM64),FREED_HAS_TIER_ARM64_NEON,FREED_HAS_TIER_X86_64)=1 \
	  $(BUILD_DIR)/san/tier_san.o $(BUILD_DIR)/san/freed_embedded_net.o native/freed_inflate.c native/freed_book.c native/freed_uci.c native/freed_main.c \
	  -o $(BUILD_DIR)/san/freed_san$(EXT) $(LDFLAGS) $(EXTRA_LDFLAGS)
	@UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 \
	  $(call RUN_BIN,$(BUILD_DIR)/san/freed_san$(EXT)) --version
	@UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 \
	  $(call RUN_BIN,$(BUILD_DIR)/san/freed_san$(EXT)) perft 8 | tr -d '\r' | grep -Fx "depth 8: 14533014" > /dev/null
	@UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 \
	  $(call RUN_BIN,$(BUILD_DIR)/san/freed_san$(EXT)) --nnue-model $(BUILD_DIR)/san/synth.mknnue bench 8 > /dev/null
	@echo "Sanitizer (ASan+UBSan+MKNNUE9+PARITY_GUARD+4T SMP) PASS"

tsan: $(STANDALONE_DEPS) tests/gen_synth_v9.c tests/test_v3_search_nnue.c
	@mkdir -p $(BUILD_DIR)/tsan
	$(CC) -O2 $(BASE_CFLAGS) tests/gen_synth_v9.c -o $(BUILD_DIR)/tsan/gen_synth_v9$(EXT) $(NNUE_LDFLAGS)
	$(call RUN_BIN,$(BUILD_DIR)/tsan/gen_synth_v9$(EXT)) $(BUILD_DIR)/tsan/synth.mknnue $(BUILD_DIR)/tsan/synth_pin.h
	$(CC) $(TSAN_CFLAGS) $(HOST_TEST_ARCH) $(BASE_CFLAGS) -include $(BUILD_DIR)/tsan/synth_pin.h tests/test_v3_search_nnue.c -o $(BUILD_DIR)/tsan/test_v3_nnue_tsan$(EXT) $(LDFLAGS) $(EXTRA_LDFLAGS)
	@TSAN_OPTIONS=halt_on_error=1 $(call RUN_BIN,$(BUILD_DIR)/tsan/test_v3_nnue_tsan$(EXT)) $(BUILD_DIR)/tsan/synth.mknnue $(BUILD_DIR)/tsan 7
	@echo "ThreadSanitizer (4T Lazy SMP V3 + MKNNUE9) PASS"

check-ruleset:
	@if command -v sha256sum >/dev/null 2>&1; then \
	  got=$$(sha256sum RULESET.json | awk '{print $$1}'); \
	else \
	  got=$$(shasum -a 256 RULESET.json | awk '{print $$1}'); \
	fi; \
	test "$$got" = "$(RULESET_SHA256)" || { echo "ERROR: RULESET.json SHA-256 mismatch (got $$got, expected $(RULESET_SHA256))"; exit 1; }
	@echo "RULESET.json SHA-256 PASS: $(RULESET_SHA256)"

check-pins:
	$(PYTHON) -B tests/check_pins.py --cc "$(CC)"

format:
	@test -n "$(FORMAT_FILES)"
	$(CLANG_FORMAT) -i --style=file $(FORMAT_FILES)

format-check:
	@test -n "$(FORMAT_FILES)"
	$(CLANG_FORMAT) --dry-run --Werror --style=file $(FORMAT_FILES)

test:
	$(PYTHON) -B -m unittest tests/test_freed_standalone.py -v

clean:
	rm -rf $(BUILD_DIR)
