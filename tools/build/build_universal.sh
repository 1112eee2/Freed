#!/usr/bin/env bash
# Freed Universal Multi-ISA Build Script (Linux / macOS)
#
# POSIX equivalent of tools/build/build_universal.ps1.
# Builds the baseline x86-64 CPUID helper plus reproducible byte-identical
# (repro_a == repro_b) shared libraries for all requested x86-64 ISA tiers
# (x86-64, sse41-popcnt, avx2, bmi2, avxvnni, avx512vnni[, znver3]) and emits
# universal_manifest.json with uppercase SHA-256 digests.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"

OUTPUT_DIR="build/universal"
CC_ARG=""
TIERS_CSV="x86-64,sse41-popcnt,avx2,bmi2,avxvnni,avx512vnni"
INCLUDE_ZNVER3=0
MODEL_PIN=""
MODEL_V2B=0
MODEL_PATH=""
TUNE_FILE=""
PGO_GENERATE=""
PGO_USE=""
ENABLE_LTO=0
NO_SPEEDPACK_V3=0
SPEEDPACK_V3B=0
PERSISTENT_SMP_POOL=0
SKIP_ENDGAME=0
NNUE_BUCKETS=2
FEATURE_WIDTH=256
HIDDEN_WIDTH=32
VERIFY_ONLY=0

usage() {
    cat <<'EOF'
Usage: tools/build/build_universal.sh [OPTIONS]

Build the Freed Universal Multi-ISA release bundle on Linux/macOS.

Options:
  --output DIR             Output directory (default: build/universal)
  --cc COMPILER            C compiler path or name (auto: $FREED_CC, clang, gcc)
  --tiers CSV              Comma-separated ISA tiers
                           (default: x86-64,sse41-popcnt,avx2,bmi2,avxvnni,avx512vnni)
  --include-znver3         Append local AMD Zen 3 (znver3) tier
  --model-pin HEADER       Pin model SHA-256 via header (-include HEADER)
  --model-v2b              Enable MAKHOS_NNUE_MODEL_V2B=1
  --model FILE             Copy NNUE model file into <output>/model/model.mknnue
  --tune-file FILE         Copy .tune sidecar next to each search library
  --pgo-generate DIR       Build with PGO instrumentation into DIR
  --pgo-use PATH           Build with PGO profile (Clang .profdata or GCC dir)
  --lto                    Enable ThinLTO (Clang) / auto LTO (GCC) for search
  --no-speedpack-v3        Disable SpeedPack v3 Set A optimizations
  --speedpack-v3b          Enable SpeedPack v3 Set B (-DMAKHOS_SPEEDPACK_V3B=1)
  --persistent-smp-pool    Enable persistent SMP worker pool (-DMAKHOS_PERSISTENT_SMP_POOL=1)
  --skip-endgame           Skip endgame_c4 builds
  --nnue-buckets N         NNUE output bucket count (default: 2)
  --feature-width N        NNUE feature accumulator width (default: 256)
  --hidden-width N         NNUE L1 hidden width: 32 or 64 (default: 32)
  --verify-only            Verify toolchain and prerequisites without compiling
  -h, --help               Show this help text
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --output)
            OUTPUT_DIR="$2"
            shift 2
            ;;
        --cc)
            CC_ARG="$2"
            shift 2
            ;;
        --tiers)
            TIERS_CSV="$2"
            shift 2
            ;;
        --include-znver3)
            INCLUDE_ZNVER3=1
            shift
            ;;
        --model-pin)
            MODEL_PIN="$2"
            shift 2
            ;;
        --model-v2b)
            MODEL_V2B=1
            shift
            ;;
        --model)
            MODEL_PATH="$2"
            shift 2
            ;;
        --tune-file)
            TUNE_FILE="$2"
            shift 2
            ;;
        --pgo-generate)
            PGO_GENERATE="$2"
            shift 2
            ;;
        --pgo-use)
            PGO_USE="$2"
            shift 2
            ;;
        --lto)
            ENABLE_LTO=1
            shift
            ;;
        --no-speedpack-v3)
            NO_SPEEDPACK_V3=1
            shift
            ;;
        --speedpack-v3b)
            SPEEDPACK_V3B=1
            shift
            ;;
        --persistent-smp-pool)
            PERSISTENT_SMP_POOL=1
            shift
            ;;
        --skip-endgame)
            SKIP_ENDGAME=1
            shift
            ;;
        --nnue-buckets)
            NNUE_BUCKETS="$2"
            shift 2
            ;;
        --feature-width)
            FEATURE_WIDTH="$2"
            shift 2
            ;;
        --hidden-width)
            HIDDEN_WIDTH="$2"
            shift 2
            ;;
        --verify-only)
            VERIFY_ONLY=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "error: unknown option: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

if [[ "${SPEEDPACK_V3B}" -eq 1 && "${NO_SPEEDPACK_V3}" -eq 1 ]]; then
    echo "error: cannot combine --speedpack-v3b with --no-speedpack-v3" >&2
    exit 2
fi
if [[ -n "${PGO_GENERATE}" && -n "${PGO_USE}" ]]; then
    echo "error: cannot combine --pgo-generate with --pgo-use" >&2
    exit 2
fi

# Resolve Python interpreter for manifest emission and path helpers.
PYTHON_BIN=""
if command -v python3 >/dev/null 2>&1; then
    PYTHON_BIN="$(command -v python3)"
elif command -v python >/dev/null 2>&1; then
    PYTHON_BIN="$(command -v python)"
else
    echo "error: python3 (or python) is required to emit universal_manifest.json" >&2
    exit 1
fi

# Resolve compiler: --cc > $FREED_CC > clang > gcc.
resolve_compiler() {
    if [[ -n "${CC_ARG}" ]]; then
        if [[ -x "${CC_ARG}" ]]; then
            printf '%s\n' "${CC_ARG}"
            return 0
        fi
        if command -v "${CC_ARG}" >/dev/null 2>&1; then
            command -v "${CC_ARG}"
            return 0
        fi
        echo "error: compiler not found: ${CC_ARG}" >&2
        exit 1
    fi
    if [[ -n "${FREED_CC:-}" ]]; then
        if [[ -x "${FREED_CC}" ]]; then
            printf '%s\n' "${FREED_CC}"
            return 0
        fi
        if command -v "${FREED_CC}" >/dev/null 2>&1; then
            command -v "${FREED_CC}"
            return 0
        fi
    fi
    if command -v clang >/dev/null 2>&1; then
        command -v clang
        return 0
    fi
    if command -v gcc >/dev/null 2>&1; then
        command -v gcc
        return 0
    fi
    echo "error: no supported C compiler found (install clang or gcc)" >&2
    exit 1
}

CC_BIN="$(resolve_compiler)"
CC_VERSION="$("${CC_BIN}" --version | head -n 1)"
CC_FAMILY="gcc"
if [[ "${CC_VERSION}" == *[Cc]lang* ]]; then
    CC_FAMILY="clang"
fi

UNAME_S="$(uname -s)"
case "${UNAME_S}" in
    Darwin*)
        PLATFORM_NAME="macos"
        LIB_EXT=".dylib"
        OS_DEFINE_FLAGS=()
        OS_LINK_FLAGS=("-lpthread" "-ldl" "-lm")
        OS_GC_FLAGS=("-ffunction-sections" "-fdata-sections" "-Wl,-dead_strip")
        OS_REPRO_LINK_FLAGS=()
        ;;
    *)
        PLATFORM_NAME="linux"
        LIB_EXT=".so"
        OS_DEFINE_FLAGS=("-D_GNU_SOURCE")
        OS_LINK_FLAGS=("-lpthread" "-ldl" "-lm")
        OS_GC_FLAGS=("-ffunction-sections" "-fdata-sections" "-Wl,--gc-sections")
        OS_REPRO_LINK_FLAGS=("-Wl,--build-id=none")
        ;;
esac

HAS_LLD=0
if [[ "${CC_FAMILY}" == "clang" ]] && command -v ld.lld >/dev/null 2>&1; then
    HAS_LLD=1
fi

abs_path() {
    "${PYTHON_BIN}" -c 'import os, sys; print(os.path.abspath(sys.argv[1]))' "$1"
}

sha256_upper() {
    local target="$1"
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "${target}" | awk '{print toupper($1)}'
    elif command -v shasum >/dev/null 2>&1; then
        shasum -a 256 "${target}" | awk '{print toupper($1)}'
    else
        "${PYTHON_BIN}" -c 'import hashlib, pathlib, sys; print(hashlib.sha256(pathlib.Path(sys.argv[1]).read_bytes()).hexdigest().upper())' "${target}"
    fi
}

if [[ "${OUTPUT_DIR}" = /* ]]; then
    OUT_DIR="$(abs_path "${OUTPUT_DIR}")"
else
    OUT_DIR="$(abs_path "${PROJECT_ROOT}/${OUTPUT_DIR}")"
fi

if [[ -n "${MODEL_PIN}" ]]; then MODEL_PIN="$(abs_path "${MODEL_PIN}")"; fi
if [[ -n "${MODEL_PATH}" ]]; then MODEL_PATH="$(abs_path "${MODEL_PATH}")"; fi
if [[ -n "${TUNE_FILE}" ]]; then TUNE_FILE="$(abs_path "${TUNE_FILE}")"; fi
if [[ -n "${PGO_GENERATE}" ]]; then PGO_GENERATE="$(abs_path "${PGO_GENERATE}")"; fi
if [[ -n "${PGO_USE}" ]]; then PGO_USE="$(abs_path "${PGO_USE}")"; fi

PINNED_MODEL_SHA256="07B9AB0F83E253CB74B2ACD2BD5291F5F91EB086E042790F33EA0A8C0914164C"
if [[ "${MODEL_V2B}" -eq 1 ]]; then
    PINNED_MODEL_SHA256="BC2B36CF5FB04942CC63CE5D0C2E95FA18FCE2CADF88558920901C5DC65A0D42"
fi
if [[ -n "${MODEL_PIN}" ]]; then
    if [[ ! -f "${MODEL_PIN}" ]]; then
        echo "error: model pin header not found: ${MODEL_PIN}" >&2
        exit 1
    fi
    PINNED_MODEL_SHA256="$("${PYTHON_BIN}" -c '
import pathlib, re, sys
text = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8")
m = re.search(r"#define MAKHOS_NNUE_PIN_MODEL_SHA256_TEXT \"([0-9A-F]{64})\"", text)
if not m:
    sys.exit(1)
print(m.group(1))
' "${MODEL_PIN}")" || {
        echo "error: model pin header names no model SHA-256: ${MODEL_PIN}" >&2
        exit 1
    }
fi

IFS=',' read -r -a RAW_TIERS <<< "${TIERS_CSV}"
EFFECTIVE_TIERS=()
for t in "${RAW_TIERS[@]}"; do
    t="${t//[[:space:]]/}"
    [[ -n "${t}" ]] && EFFECTIVE_TIERS+=("${t}")
done
if [[ "${INCLUDE_ZNVER3}" -eq 1 ]]; then
    has_z3=0
    for t in "${EFFECTIVE_TIERS[@]}"; do
        [[ "${t}" == "znver3" ]] && has_z3=1
    done
    [[ "${has_z3}" -eq 0 ]] && EFFECTIVE_TIERS+=("znver3")
fi

# Validate every tier up front.
tier_arch_flags() {
    local tier="$1"
    TIER_ARCH_FLAGS=()
    case "${tier}" in
        x86-64)
            TIER_ARCH_FLAGS=("-march=x86-64" "-DMAKHOS_ISA_TIER=0" "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1")
            ;;
        sse41-popcnt)
            TIER_ARCH_FLAGS=("-march=x86-64-v2" "-DMAKHOS_ISA_TIER=1" "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1")
            ;;
        avx2)
            TIER_ARCH_FLAGS=("-march=x86-64-v3" "-mno-bmi2" "-DMAKHOS_ISA_TIER=2" "-DMAKHOS_USE_PEXT=0")
            ;;
        bmi2)
            TIER_ARCH_FLAGS=("-march=x86-64-v3" "-DMAKHOS_ISA_TIER=3" "-DMAKHOS_USE_PEXT=1")
            ;;
        avxvnni)
            TIER_ARCH_FLAGS=("-march=x86-64-v3" "-mavxvnni" "-DMAKHOS_ISA_TIER=4" "-DMAKHOS_USE_PEXT=1")
            ;;
        avx512vnni)
            TIER_ARCH_FLAGS=("-march=x86-64-v4" "-mavx512vnni" "-DMAKHOS_ISA_TIER=5" "-DMAKHOS_USE_PEXT=1")
            ;;
        znver3)
            TIER_ARCH_FLAGS=("-march=znver3" "-DMAKHOS_ISA_TIER=3" "-DMAKHOS_USE_PEXT=1")
            ;;
        *)
            echo "error: unsupported ISA tier: ${tier}" >&2
            exit 2
            ;;
    esac
}

for tier in "${EFFECTIVE_TIERS[@]}"; do
    tier_arch_flags "${tier}"
done

if [[ "${VERIFY_ONLY}" -eq 1 ]]; then
    echo "[universal] Verified compiler=${CC_BIN} (${CC_FAMILY}: ${CC_VERSION}) platform=${PLATFORM_NAME} ext=${LIB_EXT}"
    echo "[universal] Tiers: ${EFFECTIVE_TIERS[*]}"
    exit 0
fi

build_reproducible() {
    local out_dir="$1"
    local final_name="$2"
    shift 2

    mkdir -p "${out_dir}"
    local repro_a="${out_dir}/repro_a_${final_name}"
    local repro_b="${out_dir}/repro_b_${final_name}"
    local final_path="${out_dir}/${final_name}"
    rm -f "${repro_a}" "${repro_b}"

    "${CC_BIN}" "$@" -o "${repro_a}"
    "${CC_BIN}" "$@" -o "${repro_b}"

    local sha_a sha_b
    sha_a="$(sha256_upper "${repro_a}")"
    sha_b="$(sha256_upper "${repro_b}")"
    if [[ "${sha_a}" != "${sha_b}" ]]; then
        echo "error: reproducible build mismatch for ${final_path}: ${sha_a} != ${sha_b}" >&2
        rm -f "${repro_a}" "${repro_b}"
        exit 1
    fi
    mv -f "${repro_a}" "${final_path}"
    rm -f "${repro_b}"
}

lto_flags() {
    LTO_FLAGS=()
    if [[ "${CC_FAMILY}" == "clang" ]]; then
        if [[ "${HAS_LLD}" -eq 1 ]]; then
            LTO_FLAGS=("-fuse-ld=lld" "-flto=thin")
        else
            LTO_FLAGS=("-flto=thin")
        fi
    else
        LTO_FLAGS=("-flto=auto")
    fi
}

pgo_flags() {
    PGO_FLAGS=()
    if [[ -n "${PGO_GENERATE}" ]]; then
        mkdir -p "${PGO_GENERATE}"
        PGO_FLAGS=("-fprofile-generate=${PGO_GENERATE}")
    elif [[ -n "${PGO_USE}" ]]; then
        if [[ "${CC_FAMILY}" == "clang" ]]; then
            PGO_FLAGS=(
                "-fprofile-use=${PGO_USE}"
                "-Wno-profile-instr-unprofiled"
                "-Wno-profile-instr-out-of-date"
                "-Wno-backend-plugin"
            )
        else
            PGO_FLAGS=("-fprofile-use=${PGO_USE}" "-Wno-missing-profile")
        fi
    fi
}

mkdir -p "${OUT_DIR}"

# 1. Build baseline x86-64 CPUID helper library.
CPUID_DIR="${OUT_DIR}/cpuid"
CPUID_NAME="makhos_cpuid${LIB_EXT}"
echo "[universal] Building cpuid helper -> ${CPUID_DIR}/${CPUID_NAME}"
CPUID_FLAGS=(
    "-O2" "-march=x86-64" "-std=c17"
    "-Wall" "-Wextra" "-Werror"
    "-shared" "-fPIC" "-fvisibility=hidden"
    "-frandom-seed=freed-cpuid"
    ${OS_DEFINE_FLAGS[@]+"${OS_DEFINE_FLAGS[@]}"}
    ${OS_GC_FLAGS[@]+"${OS_GC_FLAGS[@]}"}
    ${OS_REPRO_LINK_FLAGS[@]+"${OS_REPRO_LINK_FLAGS[@]}"}
    "${PROJECT_ROOT}/native/makhos_cpuid.c"
)
build_reproducible "${CPUID_DIR}" "${CPUID_NAME}" "${CPUID_FLAGS[@]}"
CPUID_PATH="${CPUID_DIR}/${CPUID_NAME}"

# 2. Optional model copy.
MODEL_DST=""
if [[ -n "${MODEL_PATH}" ]]; then
    mkdir -p "${OUT_DIR}/model"
    MODEL_DST="${OUT_DIR}/model/model.mknnue"
    cp -f "${MODEL_PATH}" "${MODEL_DST}"
fi

# 3. Build search & endgame_c4 libraries for each requested ISA tier.
SEARCH_BASE_DEFINES=(
    "-DMAKHOS_STRICT_SEARCH_POSITION_KEY=1"
    "-DMAKHOS_SEARCH_TB_DRAW=1"
    "-DMAKHOS_SEARCH_TB_WDL=1"
    "-DMAKHOS_SEARCH_TB_CLOCKLESS=1"
    "-DMAKHOS_NULL_EVAL_GUARD=1"
    "-DMAKHOS_LMR_LOG=1"
    "-DMAKHOS_HISTORY_GRAVITY=1"
    "-DMAKHOS_HISTORY_MALUS=1"
    "-DMAKHOS_SINGULAR=1"
    "-DMAKHOS_NULL_VERIFY=1"
    "-DMAKHOS_TT_CLOCKLESS_KEY=1"
    "-DMAKHOS_TT_CLUSTER16=1"
    "-DMAKHOS_NNUE_FAST_AVX2=1"
    "-DMAKHOS_NNUE_U2=1"
    "-DMAKHOS_NNUE_U3=1"
    "-DMAKHOS_NNUE_BUCKETS=${NNUE_BUCKETS}"
    "-DMAKHOS_NNUE_FEATURE_WIDTH=${FEATURE_WIDTH}"
    "-DMAKHOS_NNUE_HIDDEN_WIDTH=${HIDDEN_WIDTH}"
    "-DMAKHOS_NATIVE_LAZY_SMP=1"
    "-DMAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH=1"
    "-DMAKHOS_SHARED_TT=1"
    "-DMAKHOS_LOCKLESS_TT=1"
    "-DMAKHOS_TUNABLE=1"
    "-DMAKHOS_SMART_TIME=1"
    "-DMAKHOS_SMART_TIME_V2=1"
    "-DMAKHOS_SMP_FRONTIER_VOTE=1"
    "-DMAKHOS_NMP_TAINT_VERIFY=1"
    "-DMAKHOS_NMP_TAINT_SMP_ONLY=1"
    "-DMAKHOS_QSEARCH_CAPTURE_ONLY=1"
    "-DMAKHOS_FAST_QUIET_MOBILITY=1"
    "-DMAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY=1"
    "-DMAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY=1"
    "-DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS=1"
    "-DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY=1"
    "-DMAKHOS_FAST_SEARCH_MOVEGEN=1"
    "-DMAKHOS_TT_PREFETCH=1"
    "-DMAKHOS_NNUE_SPARSE_L1=1"
)
if [[ "${NO_SPEEDPACK_V3}" -eq 0 ]]; then
    SEARCH_BASE_DEFINES+=("-DMAKHOS_SPEEDPACK_V3=1")
fi
if [[ "${SPEEDPACK_V3B}" -eq 1 ]]; then
    SEARCH_BASE_DEFINES+=("-DMAKHOS_SPEEDPACK_V3B=1")
fi
if [[ "${PERSISTENT_SMP_POOL}" -eq 1 ]]; then
    SEARCH_BASE_DEFINES+=("-DMAKHOS_PERSISTENT_SMP_POOL=1")
fi
if [[ "${MODEL_V2B}" -eq 1 ]]; then
    SEARCH_BASE_DEFINES+=("-DMAKHOS_NNUE_MODEL_V2B=1")
fi
if [[ -n "${MODEL_PIN}" ]]; then
    SEARCH_BASE_DEFINES+=("-include" "${MODEL_PIN}")
fi

C4_BASE_DEFINES=(
    "-DMAKHOS_NNUE_FAST_AVX2=1"
    "-DMAKHOS_NNUE_SPARSE_L1=1"
    "-DMAKHOS_NNUE_U2=1"
    "-DMAKHOS_NNUE_U3=1"
    "-DMAKHOS_NNUE_BUCKETS=${NNUE_BUCKETS}"
    "-DMAKHOS_NNUE_FEATURE_WIDTH=${FEATURE_WIDTH}"
    "-DMAKHOS_NNUE_HIDDEN_WIDTH=${HIDDEN_WIDTH}"
)
if [[ "${NO_SPEEDPACK_V3}" -eq 0 ]]; then
    C4_BASE_DEFINES+=("-DMAKHOS_SPEEDPACK_V3=1")
fi
if [[ "${SPEEDPACK_V3B}" -eq 1 ]]; then
    C4_BASE_DEFINES+=("-DMAKHOS_SPEEDPACK_V3B=1")
fi
if [[ "${MODEL_V2B}" -eq 1 ]]; then
    C4_BASE_DEFINES+=("-DMAKHOS_NNUE_MODEL_V2B=1")
fi
if [[ -n "${MODEL_PIN}" ]]; then
    C4_BASE_DEFINES+=("-include" "${MODEL_PIN}")
fi

pgo_flags
SEARCH_LTO_FLAGS=()
if [[ "${ENABLE_LTO}" -eq 1 ]]; then
    lto_flags
    SEARCH_LTO_FLAGS=("${LTO_FLAGS[@]}")
fi
lto_flags
C4_LTO_FLAGS=("${LTO_FLAGS[@]}")

SEARCH_NAME="makhos_native_nnue_candidate_v1${LIB_EXT}"
C4_NAME="makhos_endgame_search_nnue${LIB_EXT}"

for tier in "${EFFECTIVE_TIERS[@]}"; do
    tier_arch_flags "${tier}"
    TIER_SEARCH_DIR="${OUT_DIR}/search/${tier}"
    echo "[universal] Building search tier '${tier}' -> ${TIER_SEARCH_DIR}/${SEARCH_NAME}"
    SEARCH_FLAGS=(
        "-O3"
        "${TIER_ARCH_FLAGS[@]}"
        "-std=c17"
        "-Wall" "-Wextra" "-Werror" "-Wno-unused-function"
        "-shared" "-fPIC" "-fvisibility=hidden"
        "-fno-math-errno"
        "-frandom-seed=freed-search-${tier}"
        ${OS_DEFINE_FLAGS[@]+"${OS_DEFINE_FLAGS[@]}"}
    )
    if [[ "${NO_SPEEDPACK_V3}" -eq 0 ]]; then
        SEARCH_FLAGS+=("-falign-functions=32" ${OS_GC_FLAGS[@]+"${OS_GC_FLAGS[@]}"})
    fi
    SEARCH_FLAGS+=(
        ${OS_REPRO_LINK_FLAGS[@]+"${OS_REPRO_LINK_FLAGS[@]}"}
        ${SEARCH_LTO_FLAGS[@]+"${SEARCH_LTO_FLAGS[@]}"}
        ${PGO_FLAGS[@]+"${PGO_FLAGS[@]}"}
        "${SEARCH_BASE_DEFINES[@]}"
        "-I${PROJECT_ROOT}/native"
        "${PROJECT_ROOT}/native/makhos_native_nnue.c"
        "${OS_LINK_FLAGS[@]}"
    )
    build_reproducible "${TIER_SEARCH_DIR}" "${SEARCH_NAME}" "${SEARCH_FLAGS[@]}"

    if [[ -n "${TUNE_FILE}" ]]; then
        cp -f "${TUNE_FILE}" "${TIER_SEARCH_DIR}/${SEARCH_NAME}.tune"
    fi

    if [[ "${SKIP_ENDGAME}" -eq 0 ]]; then
        TIER_C4_DIR="${OUT_DIR}/endgame_c4/${tier}"
        echo "[universal] Building endgame_c4 tier '${tier}' -> ${TIER_C4_DIR}/${C4_NAME}"
        C4_FLAGS=(
            "-O3"
            "${TIER_ARCH_FLAGS[@]}"
            "-std=c17"
            "-Wall" "-Wextra" "-Werror" "-Wno-unused-function"
            "-shared" "-fPIC" "-fvisibility=hidden"
            "-fno-math-errno"
            "-falign-functions=32"
            "-frandom-seed=freed-c4-${tier}"
            ${OS_DEFINE_FLAGS[@]+"${OS_DEFINE_FLAGS[@]}"}
            ${OS_GC_FLAGS[@]+"${OS_GC_FLAGS[@]}"}
            ${OS_REPRO_LINK_FLAGS[@]+"${OS_REPRO_LINK_FLAGS[@]}"}
            ${C4_LTO_FLAGS[@]+"${C4_LTO_FLAGS[@]}"}
            ${PGO_FLAGS[@]+"${PGO_FLAGS[@]}"}
            "${C4_BASE_DEFINES[@]}"
            "-I${PROJECT_ROOT}/native"
            "${PROJECT_ROOT}/native/makhos_endgame_search_nnue.c"
            "${PROJECT_ROOT}/native/makhos_endgame_tb.c"
            "${OS_LINK_FLAGS[@]}"
        )
        build_reproducible "${TIER_C4_DIR}" "${C4_NAME}" "${C4_FLAGS[@]}"
    fi
done

# 4. Emit universal_manifest.json with exact uppercase SHA-256 digests.
MANIFEST_PATH="${OUT_DIR}/universal_manifest.json"
TIERS_JOINED="$(IFS=,; echo "${EFFECTIVE_TIERS[*]}")"
"${PYTHON_BIN}" - \
    "${PROJECT_ROOT}" \
    "${OUT_DIR}" \
    "${MANIFEST_PATH}" \
    "${CPUID_PATH}" \
    "${SEARCH_NAME}" \
    "${C4_NAME}" \
    "${TIERS_JOINED}" \
    "${CC_BIN}" \
    "${CC_VERSION}" \
    "${PLATFORM_NAME}" \
    "${PINNED_MODEL_SHA256}" \
    "$((1 - NO_SPEEDPACK_V3))" \
    "${SPEEDPACK_V3B}" \
    "${PERSISTENT_SMP_POOL}" \
    "${SKIP_ENDGAME}" \
    "${MODEL_DST}" \
    "${PGO_USE}" <<'PY'
import hashlib
import json
import pathlib
import subprocess
import sys

(
    project_root_s,
    out_dir_s,
    manifest_path_s,
    cpuid_path_s,
    search_name,
    c4_name,
    tiers_csv,
    cc_bin,
    cc_version,
    platform_name,
    pinned_model_sha,
    sp3_flag,
    sp3b_flag,
    pool_flag,
    skip_endgame_flag,
    model_dst_s,
    pgo_use_s,
) = sys.argv[1:]

project_root = pathlib.Path(project_root_s).resolve()
out_dir = pathlib.Path(out_dir_s).resolve()
tiers = [t for t in tiers_csv.split(",") if t]


def rel_path(path: pathlib.Path) -> str:
    resolved = path.resolve()
    try:
        return resolved.relative_to(project_root).as_posix()
    except ValueError:
        return resolved.as_posix()


def file_entry(path: pathlib.Path) -> dict:
    data = path.read_bytes()
    return {
        "path": rel_path(path),
        "sha256": hashlib.sha256(data).hexdigest().upper(),
        "bytes": len(data),
    }


commit = None
dirty = None
try:
    top = subprocess.check_output(
        ["git", "-C", str(project_root), "rev-parse", "--show-toplevel"],
        stderr=subprocess.DEVNULL,
        text=True,
    ).strip()
    if pathlib.Path(top).resolve() == project_root:
        commit = subprocess.check_output(
            ["git", "-C", str(project_root), "rev-parse", "HEAD"],
            stderr=subprocess.DEVNULL,
            text=True,
        ).strip()
        status = subprocess.check_output(
            ["git", "-C", str(project_root), "status", "--porcelain", "--", "native", "tools/build"],
            stderr=subprocess.DEVNULL,
            text=True,
        ).strip()
        dirty = bool(status)
except Exception:
    pass

search_variants = {}
endgame_variants = {}
for tier in tiers:
    search_variants[tier] = file_entry(out_dir / "search" / tier / search_name)
    if skip_endgame_flag == "0":
        endgame_variants[tier] = file_entry(out_dir / "endgame_c4" / tier / c4_name)

manifest = {
    "format": "thai-makhos-universal-build-v1",
    "platform": platform_name,
    "source_commit": commit,
    "source_dirty": dirty,
    "compiler": cc_bin,
    "compiler_version": cc_version,
    "speed_pack_v3": sp3_flag == "1",
    "speed_pack_v3b": sp3b_flag == "1",
    "persistent_smp_pool": pool_flag == "1",
    "tiers": tiers,
    "quantized_model_sha256": pinned_model_sha,
    "cpuid_helper": file_entry(pathlib.Path(cpuid_path_s)),
    "native_library_variants": search_variants,
    "native_endgame_library_variants": endgame_variants,
}

if model_dst_s:
    manifest["nnue_model"] = file_entry(pathlib.Path(model_dst_s))
if pgo_use_s:
    pgo_path = pathlib.Path(pgo_use_s)
    manifest["pgo_profile"] = str(pgo_path)
    if pgo_path.is_file():
        manifest["pgo_profile_sha256"] = hashlib.sha256(pgo_path.read_bytes()).hexdigest().upper()

encoded = json.dumps(manifest, indent=2) + "\n"
pathlib.Path(manifest_path_s).write_text(encoded, encoding="utf-8")
print(f"[universal] Wrote {manifest_path_s}")
PY
