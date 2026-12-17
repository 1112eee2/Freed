"""Portable V2 (U3B2 921-feat + SpeedPackV3B) multi-ISA NNUE matrix & loader tests.

Exercises real C17 compilation, multi-ISA bit-exact parity (including non-x86
scalar, x86-64, sse41-popcnt, avx2, bmi2, and compile/CPUID-gate checks for
avxvnni / avx512vnni), load-time CoAct permutation, lane folding, register-
resident leaf-delta eval, fail-closed corrupt/unsafe .mknnue rejection,
_Thread_local last_error isolation, and generated SHA-256 header round-trip.

Requires zero external .mknnue files and zero hardcoded machine paths so it
runs identically on Windows and Linux CI runners.
"""
from __future__ import annotations

import ctypes
import hashlib
import os
from pathlib import Path
import platform
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import unittest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from makhos.core import (  # noqa: E402
    BLACK_KING,
    BLACK_MAN,
    EMPTY,
    RED,
    RED_KING,
    RED_MAN,
    apply_move,
    initial_state,
    legal_moves,
)
from tools.nnue2 import gen_nnue_sha_header  # noqa: E402

NATIVE_DIR = ROOT / "native"

U3_INPUT_DIMS = 921
U3_FEATURE_WIDTH = 256
U3_HIDDEN_WIDTH = 32
U3_BUCKETS = 2
U3_HEADER_BYTES = 188
U3_PAYLOAD_BYTES = 496144
RED_PERSP = 1
BLACK_PERSP = 2

U3_PAIR_A = (
    0, 0, 1, 1, 2, 2, 3, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11,
    12, 13, 13, 14, 14, 15, 15, 16, 16, 17, 17, 18, 18, 19, 20, 21, 21,
    22, 22, 23, 23, 24, 24, 25, 25, 26, 26, 27,
)
U3_PAIR_B = (
    4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 12, 13, 13, 14, 14, 15,
    15, 16, 16, 17, 17, 18, 18, 19, 20, 21, 21, 22, 22, 23, 23, 24, 24,
    25, 25, 26, 26, 27, 28, 29, 29, 30, 30, 31, 31,
)

HARNESS_C = r"""
#include "makhos_nnue_avx2_update.c"

MAKHOS_API MAKHOS_NO_AVX_TARGET int test_isa_supported(void) {
    return native_nnue_isa_host_supported();
}

MAKHOS_API int32_t test_eval_sparse(
    const void *opaque_model,
    const int16_t *first,
    const int16_t *second,
    size_t bucket,
    int32_t psqt_first,
    int32_t psqt_second
) {
    const MakhosNnueIncrementalModel *m = (const MakhosNnueIncrementalModel *)opaque_model;
    return evaluate_accumulator_sums_sparse_avx2(m, first, second, bucket, psqt_first, psqt_second);
}

MAKHOS_API int32_t test_eval_dense(
    const void *opaque_model,
    const int16_t *first,
    const int16_t *second,
    size_t bucket,
    int32_t psqt_first,
    int32_t psqt_second
) {
    const MakhosNnueIncrementalModel *m = (const MakhosNnueIncrementalModel *)opaque_model;
    return evaluate_accumulator_sums_fast_avx2(&m->scalar, first, second, bucket, psqt_first, psqt_second);
}

MAKHOS_API int32_t test_eval_leaf_delta(
    const void *opaque_model,
    const int16_t *parent_first,
    const int16_t *parent_second,
    const uint16_t *rem_first,
    uint32_t rc_first,
    const uint16_t *add_first,
    uint32_t ac_first,
    const uint16_t *rem_second,
    uint32_t rc_second,
    const uint16_t *add_second,
    uint32_t ac_second,
    size_t bucket,
    int32_t parent_psqt_first,
    int32_t parent_psqt_second
) {
    const MakhosNnueIncrementalModel *m = (const MakhosNnueIncrementalModel *)opaque_model;
    return evaluate_leaf_delta_fast_avx2(
        m,
        parent_first, parent_second,
        rem_first, rc_first, add_first, ac_first,
        rem_second, rc_second, add_second, ac_second,
        bucket,
        parent_psqt_first, parent_psqt_second);
}

MAKHOS_API void test_update_dual(
    const void *opaque_model,
    const int16_t *src_r,
    int16_t *dst_r,
    const int16_t *src_b,
    int16_t *dst_b,
    const uint16_t *rem_r,
    const uint16_t *rem_b,
    uint32_t rc,
    const uint16_t *add_r,
    const uint16_t *add_b,
    uint32_t ac,
    const int32_t *psqt_src_r,
    int32_t *psqt_dst_r,
    const int32_t *psqt_src_b,
    int32_t *psqt_dst_b
) {
    const MakhosNnueIncrementalModel *m = (const MakhosNnueIncrementalModel *)opaque_model;
    update_accumulator_dual_fast_avx2(
        &m->scalar, src_r, dst_r, src_b, dst_b,
        rem_r, rem_b, rc, add_r, add_b, ac,
        psqt_src_r, psqt_dst_r, psqt_src_b, psqt_dst_b);
}

MAKHOS_API void test_get_acc_state(
    const void *opaque_acc,
    int16_t *sums_r_out,
    int16_t *sums_b_out,
    int32_t *psqt_r_out,
    int32_t *psqt_b_out
) {
    const MakhosNnueAccumulator *a = (const MakhosNnueAccumulator *)opaque_acc;
    memcpy(sums_r_out, a->sums[0], sizeof(int16_t) * FEATURE_WIDTH);
    memcpy(sums_b_out, a->sums[1], sizeof(int16_t) * FEATURE_WIDTH);
    memcpy(psqt_r_out, a->psqt[0], sizeof(int32_t) * OUTPUT_BUCKETS);
    memcpy(psqt_b_out, a->psqt[1], sizeof(int32_t) * OUTPUT_BUCKETS);
}

MAKHOS_API size_t test_model_align_ok(const void *opaque_model) {
    const MakhosNnueIncrementalModel *m = (const MakhosNnueIncrementalModel *)opaque_model;
    uintptr_t p0 = (uintptr_t)m;
    uintptr_t p1 = (uintptr_t)&m->scalar.feature_weights[0][0];
    uintptr_t p2 = (uintptr_t)&m->scalar.hidden_bias[0][0];
    uintptr_t p3 = (uintptr_t)&m->scalar.output_weights[0][0];
    uintptr_t p4 = (uintptr_t)&m->hidden_weights_t[0][0][0][0];
    uintptr_t p5 = (uintptr_t)&m->output_weights_perm[0][0];
    return ((p0 | p1 | p2 | p3 | p4 | p5) & 63U) == 0U ? 1U : 0U;
}
"""


def _find_compiler() -> str | None:
    clang = shutil.which("clang")
    if clang:
        return clang
    if sys.platform == "win32":
        win_clang = Path(r"C:\Program Files\LLVM\bin\clang.exe")
        if win_clang.is_file():
            return str(win_clang)
    return shutil.which("gcc")


def _lib_suffix() -> str:
    if sys.platform == "win32":
        return ".dll"
    if sys.platform == "darwin":
        return ".dylib"
    return ".so"


def _is_x86_64() -> bool:
    return platform.machine().lower() in ("amd64", "x86_64", "x64")


def _unload_cdll(lib: ctypes.CDLL) -> None:
    if sys.platform == "win32":
        kernel32 = ctypes.windll.kernel32
        kernel32.FreeLibrary.argtypes = [ctypes.c_void_p]
        kernel32.FreeLibrary.restype = ctypes.c_int
        kernel32.FreeLibrary(ctypes.c_void_p(lib._handle))


def _build_synthetic_u3b2_model(
    seed: int = 20261215,
    *,
    magic: bytes = b"MKNNUE3\x00",
    version: int = 3,
    feature_width: int = U3_FEATURE_WIDTH,
    feature_sha: bytes | None = None,
    ruleset_sha: bytes | None = None,
    source_sha: bytes | None = None,
    extreme_fw: int | None = None,
    extreme_psqt: int | None = None,
) -> tuple[bytes, bytes]:
    """Return (mknnue_bytes, source_sha256) for a valid synthetic MKNNUE3 U3B2 model."""
    hashes = gen_nnue_sha_header.compute_known_hashes(ROOT)
    f_sha = feature_sha if feature_sha is not None else bytes.fromhex(hashes["u3_feature_sha256"])
    r_sha = ruleset_sha if ruleset_sha is not None else bytes.fromhex(hashes["ruleset_sha256"])
    s_sha = source_sha if source_sha is not None else hashlib.sha256(f"synth-u3b2-{seed}".encode()).digest()

    rng = random.Random(seed)
    payload = bytearray()

    # feature_weights[921][256] (int16)
    fw_vals = [rng.randint(-320, 320) for _ in range(U3_INPUT_DIMS * U3_FEATURE_WIDTH)]
    if extreme_fw is not None:
        fw_vals[0] = extreme_fw
    payload += struct.pack(f"<{len(fw_vals)}h", *fw_vals)

    # feature_bias[256] (int16) — biased slightly negative to induce realistic sparsity
    fb_vals = [rng.randint(-420, 260) for _ in range(U3_FEATURE_WIDTH)]
    payload += struct.pack(f"<{len(fb_vals)}h", *fb_vals)

    # Per-bucket hidden_weights[32][256] (int8), hidden_bias[32] (int32),
    # output_weights[32] (int8), output_bias (int32)
    for _b in range(U3_BUCKETS):
        hw_vals = [rng.randint(-64, 64) for _ in range(U3_HIDDEN_WIDTH * U3_FEATURE_WIDTH)]
        hb_vals = [rng.randint(-4096, 4096) for _ in range(U3_HIDDEN_WIDTH)]
        ow_vals = [rng.randint(-64, 64) for _ in range(U3_HIDDEN_WIDTH)]
        ob_val = rng.randint(-1000, 1000)
        payload += struct.pack(f"<{len(hw_vals)}b", *hw_vals)
        payload += struct.pack(f"<{len(hb_vals)}i", *hb_vals)
        payload += struct.pack(f"<{len(ow_vals)}b", *ow_vals)
        payload += struct.pack("<i", ob_val)

    # psqt_weights[921][2] (int32)
    psqt_vals = [rng.randint(-400, 400) for _ in range(U3_INPUT_DIMS * U3_BUCKETS)]
    if extreme_psqt is not None:
        psqt_vals[0] = extreme_psqt
    payload += struct.pack(f"<{len(psqt_vals)}i", *psqt_vals)

    assert len(payload) == U3_PAYLOAD_BYTES
    payload_sha = hashlib.sha256(payload).digest()

    header = bytearray()
    header += magic
    header += struct.pack(
        "<11I",
        version,
        U3_HEADER_BYTES,
        U3_INPUT_DIMS,
        feature_width,
        U3_HIDDEN_WIDTH,
        U3_BUCKETS,
        512,    # FEATURE_SCALE
        128,    # ACTIVATION_SCALE
        128,    # HIDDEN_WEIGHT_SCALE
        128,    # OUTPUT_WEIGHT_SCALE
        30000,  # NONTERMINAL_CP_BOUND
    )
    header += f_sha
    header += r_sha
    header += s_sha
    header += struct.pack("<Q", U3_PAYLOAD_BYTES)
    header += payload_sha
    assert len(header) == U3_HEADER_BYTES

    return bytes(header) + bytes(payload), s_sha


def _extract_u3_features(state) -> tuple[list[int], list[int], int]:
    feats_b: list[int] = []
    feats_r: list[int] = []
    cats = [-1] * 32
    pc = 0
    for sq, p in enumerate(state.board):
        if p == EMPTY:
            continue
        pc += 1
        bc = 0 if p == BLACK_MAN else 1 if p == BLACK_KING else 2 if p == RED_MAN else 3
        cats[sq] = bc
        feats_b.append(bc * 32 + sq)
        feats_r.append((bc ^ 2) * 32 + (31 - sq))
    cb = 128 + (0 if state.reversible_plies == 0 else 1 + state.reversible_plies // 10)
    feats_b.append(cb)
    feats_r.append(cb)
    for e in range(49):
        ca = cats[U3_PAIR_A[e]]
        cb2 = cats[U3_PAIR_B[e]]
        if ca >= 0 and cb2 >= 0:
            feats_b.append(137 + e * 16 + ca * 4 + cb2)
            feats_r.append(137 + (48 - e) * 16 + (cb2 ^ 2) * 4 + (ca ^ 2))
    feats_b.sort()
    feats_r.sort()
    return feats_r, feats_b, pc


def _to_u16(seq: list[int]):
    arr = (ctypes.c_uint16 * max(1, len(seq)))()
    for idx, val in enumerate(seq):
        arr[idx] = val
    return arr, len(seq)


def _bind_scalar(lib: ctypes.CDLL) -> None:
    lib.makhos_nnue_scalar_load.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint8)]
    lib.makhos_nnue_scalar_load.restype = ctypes.c_void_p
    lib.makhos_nnue_scalar_free.argtypes = [ctypes.c_void_p]
    lib.makhos_nnue_scalar_free.restype = None
    lib.makhos_nnue_scalar_eval.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_int32),
    ]
    lib.makhos_nnue_scalar_eval.restype = ctypes.c_int
    lib.makhos_nnue_scalar_last_error.argtypes = []
    lib.makhos_nnue_scalar_last_error.restype = ctypes.c_char_p


def _bind_harness(lib: ctypes.CDLL) -> None:
    _bind_scalar(lib)
    lib.test_isa_supported.argtypes = []
    lib.test_isa_supported.restype = ctypes.c_int
    lib.test_model_align_ok.argtypes = [ctypes.c_void_p]
    lib.test_model_align_ok.restype = ctypes.c_size_t
    lib.makhos_nnue_incremental_load.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint8)]
    lib.makhos_nnue_incremental_load.restype = ctypes.c_void_p
    lib.makhos_nnue_incremental_free_model.argtypes = [ctypes.c_void_p]
    lib.makhos_nnue_incremental_free_model.restype = None
    lib.makhos_nnue_incremental_create_accumulator.argtypes = []
    lib.makhos_nnue_incremental_create_accumulator.restype = ctypes.c_void_p
    lib.makhos_nnue_incremental_free_accumulator.argtypes = [ctypes.c_void_p]
    lib.makhos_nnue_incremental_free_accumulator.restype = None
    lib.makhos_nnue_incremental_refresh.argtypes = [
        ctypes.c_void_p, ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
    ]
    lib.makhos_nnue_incremental_refresh.restype = ctypes.c_int
    lib.makhos_nnue_avx2_update.argtypes = [
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int,
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
    ]
    lib.makhos_nnue_avx2_update.restype = ctypes.c_int
    lib.makhos_nnue_incremental_eval.argtypes = [
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(ctypes.c_int32)
    ]
    lib.makhos_nnue_incremental_eval.restype = ctypes.c_int
    lib.makhos_nnue_avx2_eval.argtypes = [
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(ctypes.c_int32)
    ]
    lib.makhos_nnue_avx2_eval.restype = ctypes.c_int
    lib.test_get_acc_state.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_int16), ctypes.POINTER(ctypes.c_int16),
        ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32),
    ]
    lib.test_get_acc_state.restype = None
    lib.test_eval_sparse.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_int16), ctypes.POINTER(ctypes.c_int16),
        ctypes.c_size_t, ctypes.c_int32, ctypes.c_int32,
    ]
    lib.test_eval_sparse.restype = ctypes.c_int32
    lib.test_eval_dense.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_int16), ctypes.POINTER(ctypes.c_int16),
        ctypes.c_size_t, ctypes.c_int32, ctypes.c_int32,
    ]
    lib.test_eval_dense.restype = ctypes.c_int32
    lib.test_eval_leaf_delta.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_int16), ctypes.POINTER(ctypes.c_int16),
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.c_size_t, ctypes.c_int32, ctypes.c_int32,
    ]
    lib.test_eval_leaf_delta.restype = ctypes.c_int32
    lib.test_update_dual.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_int16), ctypes.POINTER(ctypes.c_int16),
        ctypes.POINTER(ctypes.c_int16), ctypes.POINTER(ctypes.c_int16),
        ctypes.POINTER(ctypes.c_uint16), ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_uint16), ctypes.POINTER(ctypes.c_uint16), ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32),
        ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32),
    ]
    lib.test_update_dual.restype = None


class NnueShaHeaderGenerationTests(unittest.TestCase):
    def test_generated_sha_header_matches_repo_contracts(self) -> None:
        header = NATIVE_DIR / "makhos_nnue_known_hashes.h"
        self.assertTrue(header.is_file(), f"Missing {header}")
        self.assertEqual(gen_nnue_sha_header.main(["--check", "--root", str(ROOT)]), 0)
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "makhos_nnue_known_hashes.h"
            self.assertEqual(
                gen_nnue_sha_header.main(["--root", str(ROOT), "--output", str(out)]),
                0,
            )
            self.assertEqual(
                out.read_text(encoding="utf-8").replace("\r\n", "\n"),
                header.read_text(encoding="utf-8").replace("\r\n", "\n"),
            )
            ruleset_sha = hashlib.sha256((ROOT / "RULESET.json").read_bytes()).hexdigest().upper()
            self.assertIn(ruleset_sha, out.read_text(encoding="utf-8"))


class NativeNnueV2MatrixTests(unittest.TestCase):
    temp_dir: tempfile.TemporaryDirectory | None = None
    build_dir: Path
    model_path: Path
    source_sha: bytes
    scalar_path: Path
    tier_paths: dict[str, Path]

    @classmethod
    def setUpClass(cls) -> None:
        compiler = _find_compiler()
        if compiler is None:
            raise unittest.SkipTest("A C17 compiler (clang or gcc) is required")

        cls.temp_dir = tempfile.TemporaryDirectory(prefix="makhos-nnue-v2-matrix-")
        cls.build_dir = Path(cls.temp_dir.name)
        harness_src = cls.build_dir / "nnue_v2_harness.c"
        harness_src.write_text(HARNESS_C, encoding="utf-8")

        model_bytes, cls.source_sha = _build_synthetic_u3b2_model(seed=20261215)
        cls.model_path = cls.build_dir / "synth_u3b2.mknnue"
        cls.model_path.write_bytes(model_bytes)

        suffix = _lib_suffix()
        u3b2_defs = [
            "-DMAKHOS_NNUE_FAST_AVX2=1",
            "-DMAKHOS_NNUE_U2=1",
            "-DMAKHOS_NNUE_U3=1",
            "-DMAKHOS_NNUE_BUCKETS=2",
            "-DMAKHOS_NNUE_SPARSE_L1=1",
            "-DMAKHOS_NNUE_FEATURE_WIDTH=256",
        ]
        base_flags = [
            "-O2",
            "-std=c17",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-unused-function",
            "-shared",
            f"-I{NATIVE_DIR}",
        ]
        if sys.platform != "win32":
            base_flags += ["-fPIC", "-lm", "-lpthread"]

        def _compile(label: str, src: Path, extra: list[str], out_name: str, optional: bool = False) -> Path | None:
            out_path = cls.build_dir / (out_name + suffix)
            cmd = [compiler, *base_flags, *extra, str(src), "-o", str(out_path)]
            proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
            if proc.returncode != 0:
                if optional:
                    return None
                raise AssertionError(f"Compile failed [{label}]:\n{proc.stderr}")
            return out_path

        # Unpermuted scalar oracle
        scalar_extra = (["-march=x86-64"] if _is_x86_64() else []) + u3b2_defs
        cls.scalar_path = _compile("scalar-oracle", NATIVE_DIR / "makhos_nnue_scalar.c", scalar_extra, "scalar_oracle")  # type: ignore[assignment]

        # Strict v1 oracle compile check (zero warnings without -Wno-unused-function)
        v1_flags = ["-O2", "-std=c17", "-Wall", "-Wextra", "-Werror", "-shared", f"-I{NATIVE_DIR}"]
        if _is_x86_64():
            v1_flags.append("-march=x86-64")
        if sys.platform != "win32":
            v1_flags += ["-fPIC", "-lm", "-lpthread"]
        proc_v1 = subprocess.run(
            [compiler, *v1_flags, str(NATIVE_DIR / "makhos_nnue_avx2_update.c"), "-o", str(cls.build_dir / ("v1_strict" + suffix))],
            capture_output=True, text=True, check=False,
        )
        if proc_v1.returncode != 0:
            raise AssertionError(f"Strict v1 oracle compile failed:\n{proc_v1.stderr}")

        cls.tier_paths = {}
        sp3b_defs = u3b2_defs + ["-DMAKHOS_SPEEDPACK_V3B=1"]

        # Portable non-x86 scalar path (also verified on x86-64 hosts via MAKHOS_NNUE_ARCH_X86=0!)
        non_x86 = _compile(
            "non-x86-scalar",
            harness_src,
            sp3b_defs + ["-DMAKHOS_NNUE_ARCH_X86=0"],
            "harness_non_x86",
        )
        assert non_x86 is not None
        cls.tier_paths["non-x86"] = non_x86

        if _is_x86_64():
            tier_specs: list[tuple[str, list[str], bool]] = [
                ("x86-64", ["-march=x86-64", "-DMAKHOS_ISA_TIER=0", "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1"], False),
                ("sse41-popcnt", ["-march=x86-64-v2", "-DMAKHOS_ISA_TIER=1", "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1"], False),
                ("avx2", ["-march=x86-64-v3", "-mno-bmi2", "-DMAKHOS_ISA_TIER=2", "-DMAKHOS_USE_PEXT=0"], False),
                ("bmi2", ["-march=x86-64-v3", "-DMAKHOS_ISA_TIER=3", "-DMAKHOS_USE_PEXT=1"], False),
                ("avxvnni", ["-march=x86-64-v3", "-mavxvnni", "-DMAKHOS_ISA_TIER=4", "-DMAKHOS_USE_PEXT=1"], True),
                ("avx512vnni", ["-march=x86-64-v4", "-mavx512vnni", "-DMAKHOS_ISA_TIER=5", "-DMAKHOS_USE_PEXT=1"], True),
            ]
            for name, flags, optional in tier_specs:
                built = _compile(name, harness_src, flags + sp3b_defs, f"harness_{name}", optional=optional)
                if built is not None:
                    cls.tier_paths[name] = built

    @classmethod
    def tearDownClass(cls) -> None:
        if cls.temp_dir is not None:
            cls.temp_dir.cleanup()

    def test_u3b2_sp3b_multi_isa_bit_exact_parity(self) -> None:
        # Generate real Thai Makhos games covering both bucket 0 (<=7p) and bucket 1 (>=8p)
        rng = random.Random(20260401)
        games: list[list[tuple[int, list[int], list[int], int]]] = []
        for _ in range(12):
            st = initial_state()
            fr, fb, pc = _extract_u3_features(st)
            seq = [(st.turn, fr, fb, pc)]
            for _ in range(45):
                if st.reversible_plies >= 79:
                    break
                mvs = legal_moves(st)
                if not mvs:
                    break
                nxt = apply_move(st, rng.choice(mvs))
                if nxt.reversible_plies >= 80:
                    break
                nfr, nfb, npc = _extract_u3_features(nxt)
                seq.append((nxt.turn, nfr, nfb, npc))
                st = nxt
            games.append(seq)

        sha_buf = (ctypes.c_uint8 * 32)(*self.source_sha)
        scalar_lib = ctypes.CDLL(str(self.scalar_path))
        _bind_scalar(scalar_lib)
        try:
            s_model = scalar_lib.makhos_nnue_scalar_load(str(self.model_path).encode("utf-8"), sha_buf)
            self.assertTrue(s_model, f"scalar load failed: {scalar_lib.makhos_nnue_scalar_last_error()}")
            truth: list[list[int]] = []
            try:
                for seq in games:
                    g_truth: list[int] = []
                    for turn, fr, fb, _pc in seq:
                        first_f, second_f = (fr, fb) if turn == RED else (fb, fr)
                        a1, n1 = _to_u16(first_f)
                        a2, n2 = _to_u16(second_f)
                        out = ctypes.c_int32(0)
                        ok = scalar_lib.makhos_nnue_scalar_eval(s_model, a1, n1, a2, n2, ctypes.byref(out))
                        self.assertEqual(ok, 1)
                        g_truth.append(out.value)
                    truth.append(g_truth)
            finally:
                scalar_lib.makhos_nnue_scalar_free(s_model)
        finally:
            _unload_cdll(scalar_lib)

        tested_supported = 0
        for tier_name, dll_path in self.tier_paths.items():
            lib = ctypes.CDLL(str(dll_path))
            _bind_harness(lib)
            try:
                supported = lib.test_isa_supported()
                if tier_name in ("non-x86", "x86-64"):
                    self.assertEqual(supported, 1, f"{tier_name} must always be supported")
                if supported == 0:
                    # Verify unsupported tiers cleanly fail-closed without SIGILL
                    continue
                tested_supported += 1
                model = lib.makhos_nnue_incremental_load(str(self.model_path).encode("utf-8"), sha_buf)
                self.assertTrue(model, f"{tier_name} load failed: {lib.makhos_nnue_scalar_last_error()}")
                acc = lib.makhos_nnue_incremental_create_accumulator()
                self.assertTrue(acc)
                try:
                    self.assertEqual(lib.test_model_align_ok(model), 1, f"{tier_name} 64B align failed")
                    sums_r = (ctypes.c_int16 * U3_FEATURE_WIDTH)()
                    sums_b = (ctypes.c_int16 * U3_FEATURE_WIDTH)()
                    psqt_r = (ctypes.c_int32 * U3_BUCKETS)()
                    psqt_b = (ctypes.c_int32 * U3_BUCKETS)()
                    p_sums_r = (ctypes.c_int16 * U3_FEATURE_WIDTH)()
                    p_sums_b = (ctypes.c_int16 * U3_FEATURE_WIDTH)()
                    p_psqt_r = (ctypes.c_int32 * U3_BUCKETS)()
                    p_psqt_b = (ctypes.c_int32 * U3_BUCKETS)()
                    d_sums_r = (ctypes.c_int16 * U3_FEATURE_WIDTH)()
                    d_sums_b = (ctypes.c_int16 * U3_FEATURE_WIDTH)()
                    d_psqt_r = (ctypes.c_int32 * U3_BUCKETS)()
                    d_psqt_b = (ctypes.c_int32 * U3_BUCKETS)()

                    for g_idx, seq in enumerate(games):
                        _t0, fr0, fb0, _pc0 = seq[0]
                        ar0, nr0 = _to_u16(fr0)
                        ab0, nb0 = _to_u16(fb0)
                        self.assertEqual(lib.makhos_nnue_incremental_refresh(model, acc, ar0, nr0, ab0, nb0), 1)
                        prev_fr, prev_fb = fr0, fb0

                        for p_idx, (turn, fr, fb, pc) in enumerate(seq):
                            expected = truth[g_idx][p_idx]
                            bkt = 0 if pc <= 7 else 1
                            persp = RED_PERSP if turn == RED else BLACK_PERSP

                            if p_idx > 0:
                                lib.test_get_acc_state(acc, p_sums_r, p_sums_b, p_psqt_r, p_psqt_b)
                                rem_r = sorted(set(prev_fr) - set(fr))
                                add_r = sorted(set(fr) - set(prev_fr))
                                rem_b = sorted(set(prev_fb) - set(fb))
                                add_b = sorted(set(fb) - set(prev_fb))

                                if turn == RED:
                                    p_first, p_second = p_sums_r, p_sums_b
                                    pf_q, ps_q = p_psqt_r[bkt], p_psqt_b[bkt]
                                    rf, af, rs, as_ = rem_r, add_r, rem_b, add_b
                                else:
                                    p_first, p_second = p_sums_b, p_sums_r
                                    pf_q, ps_q = p_psqt_b[bkt], p_psqt_r[bkt]
                                    rf, af, rs, as_ = rem_b, add_b, rem_r, add_r

                                arf, nrf = _to_u16(rf)
                                aaf, naf = _to_u16(af)
                                ars, nrs = _to_u16(rs)
                                aas, nas = _to_u16(as_)
                                leaf_val = lib.test_eval_leaf_delta(
                                    model, p_first, p_second,
                                    arf, nrf, aaf, naf,
                                    ars, nrs, aas, nas,
                                    bkt, pf_q, ps_q,
                                )
                                self.assertEqual(leaf_val, expected, f"{tier_name} leaf mismatch g={g_idx} p={p_idx}")

                                arr_rr, n_rr = _to_u16(rem_r)
                                arr_ar, n_ar = _to_u16(add_r)
                                arr_rb, n_rb = _to_u16(rem_b)
                                arr_ab, n_ab = _to_u16(add_b)
                                lib.test_update_dual(
                                    model, p_sums_r, d_sums_r, p_sums_b, d_sums_b,
                                    arr_rr, arr_rb, n_rr, arr_ar, arr_ab, n_ar,
                                    p_psqt_r, d_psqt_r, p_psqt_b, d_psqt_b,
                                )
                                self.assertEqual(lib.makhos_nnue_avx2_update(model, acc, RED_PERSP, arr_rr, n_rr, arr_ar, n_ar), 1)
                                self.assertEqual(lib.makhos_nnue_avx2_update(model, acc, BLACK_PERSP, arr_rb, n_rb, arr_ab, n_ab), 1)
                                lib.test_get_acc_state(acc, sums_r, sums_b, psqt_r, psqt_b)
                                self.assertEqual(list(d_sums_r), list(sums_r))
                                self.assertEqual(list(d_sums_b), list(sums_b))
                                self.assertEqual(list(d_psqt_r), list(psqt_r))
                                self.assertEqual(list(d_psqt_b), list(psqt_b))
                                prev_fr, prev_fb = fr, fb
                            else:
                                lib.test_get_acc_state(acc, sums_r, sums_b, psqt_r, psqt_b)

                            out_inc = ctypes.c_int32(0)
                            out_avx = ctypes.c_int32(0)
                            self.assertEqual(lib.makhos_nnue_incremental_eval(model, acc, persp, ctypes.byref(out_inc)), 1)
                            self.assertEqual(lib.makhos_nnue_avx2_eval(model, acc, persp, ctypes.byref(out_avx)), 1)
                            s_first, s_second = (sums_r, sums_b) if turn == RED else (sums_b, sums_r)
                            qf, qs = (psqt_r[bkt], psqt_b[bkt]) if turn == RED else (psqt_b[bkt], psqt_r[bkt])
                            val_sparse = lib.test_eval_sparse(model, s_first, s_second, bkt, qf, qs)
                            val_dense = lib.test_eval_dense(model, s_first, s_second, bkt, qf, qs)
                            self.assertEqual(out_inc.value, expected, f"{tier_name} inc mismatch")
                            self.assertEqual(out_avx.value, expected, f"{tier_name} avx mismatch")
                            self.assertEqual(val_sparse, expected, f"{tier_name} sparse mismatch")
                            self.assertEqual(val_dense, expected, f"{tier_name} dense mismatch")
                finally:
                    lib.makhos_nnue_incremental_free_accumulator(acc)
                    lib.makhos_nnue_incremental_free_model(model)
            finally:
                _unload_cdll(lib)

        self.assertGreaterEqual(tested_supported, 1)

    def test_loader_rejects_corrupt_and_unsafe_models_fail_closed(self) -> None:
        lib = ctypes.CDLL(str(self.tier_paths["non-x86"]))
        _bind_harness(lib)
        valid_bytes = self.model_path.read_bytes()
        sha_buf = (ctypes.c_uint8 * 32)(*self.source_sha)

        def _expect_reject(blob: bytes | None, sha_override: bytes | None, needle: str) -> None:
            s_buf = sha_buf if sha_override is None else (ctypes.c_uint8 * 32)(*sha_override)
            if blob is None:
                res = lib.makhos_nnue_incremental_load(None, s_buf)
            else:
                p = self.build_dir / "bad_case.mknnue"
                p.write_bytes(blob)
                res = lib.makhos_nnue_incremental_load(str(p).encode("utf-8"), s_buf)
            self.assertFalse(res, f"Expected load rejection containing {needle!r}")
            err = lib.makhos_nnue_scalar_last_error().decode("ascii", errors="replace")
            self.assertIn(needle, err)

        try:
            _expect_reject(None, None, "path is null")
            _expect_reject(valid_bytes[:-1], None, "truncated or has extra bytes")
            _expect_reject(valid_bytes + b"\x00", None, "truncated or has extra bytes")

            bad_magic, s1 = _build_synthetic_u3b2_model(magic=b"MKNNUE9\x00")
            _expect_reject(bad_magic, s1, "header is incompatible")

            bad_ver, s2 = _build_synthetic_u3b2_model(version=99)
            _expect_reject(bad_ver, s2, "header is incompatible")

            bad_fw, s3 = _build_synthetic_u3b2_model(feature_width=128)
            _expect_reject(bad_fw, s3, "header is incompatible")

            bad_fsha, s4 = _build_synthetic_u3b2_model(feature_sha=b"\xAA" * 32)
            _expect_reject(bad_fsha, s4, "feature or ruleset identity differs")

            bad_rsha, s5 = _build_synthetic_u3b2_model(ruleset_sha=b"\xBB" * 32)
            _expect_reject(bad_rsha, s5, "feature or ruleset identity differs")

            _expect_reject(valid_bytes, b"\xCC" * 32, "source model identity differs")

            flipped = bytearray(valid_bytes)
            flipped[U3_HEADER_BYTES + 10] ^= 0x01
            _expect_reject(bytes(flipped), None, "payload checksum differs")

            unsafe_fw, s6 = _build_synthetic_u3b2_model(extreme_fw=30000)
            _expect_reject(unsafe_fw, s6, "feature accumulator bound is unsafe")

            unsafe_psqt, s7 = _build_synthetic_u3b2_model(extreme_psqt=200_000_000)
            _expect_reject(unsafe_psqt, s7, "psqt/output bound is unsafe")
        finally:
            _unload_cdll(lib)

    def test_thread_local_last_error_isolation(self) -> None:
        tier = "bmi2" if "bmi2" in self.tier_paths else "non-x86"
        lib = ctypes.CDLL(str(self.tier_paths[tier]))
        _bind_harness(lib)
        barrier = threading.Barrier(2)
        failures: list[str] = []

        def worker_load() -> None:
            for _ in range(40):
                lib.makhos_nnue_scalar_load(None, None)
                barrier.wait()
                msg = lib.makhos_nnue_scalar_last_error().decode("ascii")
                if msg != "quantized model path is null":
                    failures.append(f"worker_load got {msg!r}")
                    return
                barrier.wait()

        def worker_eval() -> None:
            for _ in range(40):
                lib.makhos_nnue_scalar_eval(None, None, 0, None, 0, None)
                barrier.wait()
                msg = lib.makhos_nnue_scalar_last_error().decode("ascii")
                if msg != "native scalar eval argument is null":
                    failures.append(f"worker_eval got {msg!r}")
                    return
                barrier.wait()

        try:
            t1 = threading.Thread(target=worker_load)
            t2 = threading.Thread(target=worker_eval)
            t1.start()
            t2.start()
            t1.join()
            t2.join()
            self.assertEqual(failures, [])
        finally:
            _unload_cdll(lib)


if __name__ == "__main__":
    unittest.main()
