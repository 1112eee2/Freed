"""Source-only synthetic NNUE (U3B2) and mini-TB integration tests.

Generates small, spec-accurate binary fixtures purely in temporary directories
so CI and source-only checkouts exercise real C17 NNUE evaluation, incremental
NNUE search, hash-bound release verification, and native clockless tablebase
probing without committing large binary weights or multi-GB tablebases.
"""

from __future__ import annotations

import ctypes
import hashlib
import json
from pathlib import Path
import platform
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

from makhos.engine_manager import RULE_PROFILES
from makhos.clockless_tablebase import (
    ClocklessTablebase,
    encode as encode_clockless,
    position_index,
    write_signature_file,
)
from makhos.core import (
    BLACK,
    BLACK_KING,
    EMPTY,
    RED,
    RED_KING,
    State,
    apply_move,
    initial_state,
    legal_moves,
)
from makhos.exact import Outcome
from makhos.gui_release import load_release
from makhos.native import NativeSearch, native_library_suffix
from makhos.native_clockless import NativeClocklessTablebase
from makhos.ranked_tablebase import _completion_count
from makhos.search import Engine, SearchLimits

ROOT = Path(__file__).resolve().parents[1]

# Pinned U3B2 contract constants matching native/makhos_nnue_known_hashes.h
_U3_FEATURE_SHA = bytes.fromhex(
    "D1503C0AA6C40C4D32187B31C55FF06DF893C43EBB510DC132DE170DCCC8721B"
)
_RULESET_SHA = bytes.fromhex(
    "77528ADDC0E08B17217346C511C7C4084BAD4AF48789955C3EC85EF76A64871F"
)
_U3B2_INPUT_DIM = 921
_U3B2_FT_WIDTH = 256
_U3B2_PAIR_WIDTH = _U3B2_FT_WIDTH // 2
_U3B2_HIDDEN_WIDTH = 32
_U3B2_BUCKETS = 2
_U3B2_HEADER_BYTES = 188
_U3B2_PAYLOAD_BYTES = 496_144


def _c_byte_array(digest: bytes) -> str:
    return "{" + ", ".join(f"0x{b:02x}" for b in digest) + "}"


def _u3b2_payload_bytes(ft_width: int = _U3B2_FT_WIDTH, hidden_width: int = _U3B2_HIDDEN_WIDTH) -> int:
    return (
        _U3B2_INPUT_DIM * ft_width * 2
        + ft_width * 2
        + _U3B2_BUCKETS * (hidden_width * ft_width + hidden_width * 4 + hidden_width + 4)
        + _U3B2_INPUT_DIM * _U3B2_BUCKETS * 4
    )


def _build_synthetic_u3b2_model(
    path: Path,
    *,
    ft_width: int = _U3B2_FT_WIDTH,
    hidden_width: int = _U3B2_HIDDEN_WIDTH,
    source_sha: bytes | None = None,
) -> tuple[bytes, bytes, dict]:
    """Generate a deterministic, spec-valid MKNNUE3 (U3B2) binary model."""
    src_sha = source_sha or hashlib.sha256(
        f"freed-synthetic-u3b2-ft{ft_width}-h{hidden_width}-v1".encode("ascii")
    ).digest()
    expected_payload = _u3b2_payload_bytes(ft_width, hidden_width)

    # Keep small bounded weights so every accumulator and dense sum stays well inside limits.
    ft_weights: list[list[int]] = []
    for row in range(_U3B2_INPUT_DIM):
        row_vals = [((row * 7 + col * 13) % 41) - 18 for col in range(ft_width)]
        ft_weights.append(row_vals)
    ft_bias = [120 + (col % 17) * 5 for col in range(ft_width)]

    hidden_weights: list[list[list[int]]] = []
    hidden_bias: list[list[int]] = []
    output_weights: list[list[int]] = []
    output_bias: list[int] = []
    for b in range(_U3B2_BUCKETS):
        b_hw = []
        for row in range(hidden_width):
            b_hw.append([
                (((b + 1) * 5 + row * 3 + col) % 15) - 7
                for col in range(ft_width)
            ])
        hidden_weights.append(b_hw)
        hidden_bias.append([256 * (b + 1) + row * 17 for row in range(hidden_width)])
        output_weights.append([((row + b * 3) % 9) - 4 for row in range(hidden_width)])
        output_bias.append(100 * (b + 1) - 50)

    psqt_weights = [
        [((row * 11 + b * 23) % 61) - 30 for b in range(_U3B2_BUCKETS)]
        for row in range(_U3B2_INPUT_DIM)
    ]

    chunks: list[bytes] = []
    for row_vals in ft_weights:
        chunks.append(struct.pack(f"<{ft_width}h", *row_vals))
    chunks.append(struct.pack(f"<{ft_width}h", *ft_bias))
    for b in range(_U3B2_BUCKETS):
        for row_vals in hidden_weights[b]:
            chunks.append(struct.pack(f"<{ft_width}b", *row_vals))
        chunks.append(struct.pack(f"<{hidden_width}i", *hidden_bias[b]))
        chunks.append(struct.pack(f"<{hidden_width}b", *output_weights[b]))
        chunks.append(struct.pack("<i", output_bias[b]))
    for row_vals in psqt_weights:
        chunks.append(struct.pack(f"<{_U3B2_BUCKETS}i", *row_vals))

    payload = b"".join(chunks)
    assert len(payload) == expected_payload, (len(payload), expected_payload)
    payload_sha = hashlib.sha256(payload).digest()

    header = struct.pack(
        "<8s11I32s32s32sQ32s",
        b"MKNNUE3\x00",
        3,  # format version
        _U3B2_HEADER_BYTES,
        _U3B2_INPUT_DIM,
        ft_width,
        hidden_width,
        _U3B2_BUCKETS,
        512,  # FEATURE_SCALE
        128,  # ACTIVATION_SCALE
        128,  # HIDDEN_WEIGHT_SCALE
        128,  # OUTPUT_WEIGHT_SCALE
        30_000,  # NONTERMINAL_CP_BOUND
        _U3_FEATURE_SHA,
        _RULESET_SHA,
        src_sha,
        expected_payload,
        payload_sha,
    )
    assert len(header) == _U3B2_HEADER_BYTES, len(header)
    raw = header + payload
    path.write_bytes(raw)
    model_sha = hashlib.sha256(raw).digest()
    weights = {
        "ft_width": ft_width,
        "hidden_width": hidden_width,
        "ft_weights": ft_weights,
        "ft_bias": ft_bias,
        "hidden_weights": hidden_weights,
        "hidden_bias": hidden_bias,
        "output_weights": output_weights,
        "output_bias": output_bias,
        "psqt_weights": psqt_weights,
    }
    return model_sha, src_sha, weights


def _python_u3b2_eval(
    weights: dict,
    stm_indices: tuple[int, ...],
    opp_indices: tuple[int, ...],
) -> int:
    """Independent pure-Python reference matching native/makhos_nnue_scalar.c U3B2."""
    ft_width = int(weights.get("ft_width", _U3B2_FT_WIDTH))
    pair_width = ft_width // 2
    hidden_width = int(weights.get("hidden_width", _U3B2_HIDDEN_WIDTH))
    pieces = sum(1 for idx in stm_indices if idx < 128)
    bucket = 0 if pieces <= 7 else 1

    def _perspective(indices: tuple[int, ...]) -> list[int]:
        raw = [weights["ft_bias"][c] for c in range(ft_width)]
        for idx in indices:
            row = weights["ft_weights"][idx]
            for c in range(ft_width):
                raw[c] += row[c]
        out = []
        for c in range(pair_width):
            a = max(0, min(511, raw[c]))
            b = max(0, min(511, raw[c + pair_width]))
            p = (a * b + 1024) >> 11
            out.append(min(127, p))
        return out

    features = _perspective(stm_indices) + _perspective(opp_indices)
    hidden = []
    for row in range(hidden_width):
        acc = weights["hidden_bias"][bucket][row]
        hw = weights["hidden_weights"][bucket][row]
        for col in range(ft_width):
            acc += hw[col] * features[col]
        clamped = max(0, min(128 * 128 - 65, acc))
        hidden.append((clamped + 64) >> 7)

    total = weights["output_bias"][bucket]
    ow = weights["output_weights"][bucket]
    for col in range(hidden_width):
        total += ow[col] * hidden[col]

    psqt_stm = sum(weights["psqt_weights"][idx][bucket] for idx in stm_indices)
    psqt_opp = sum(weights["psqt_weights"][idx][bucket] for idx in opp_indices)
    # C truncates integer division toward zero; match int((psqt_stm - psqt_opp) / 2).
    diff = psqt_stm - psqt_opp
    total += int(diff / 2)
    return total


def _write_model_pin_header(path: Path, model_sha: bytes, source_sha: bytes) -> None:
    path.write_text(
        "\n".join([
            "#ifndef MAKHOS_SYNTHETIC_MODEL_PIN_H",
            "#define MAKHOS_SYNTHETIC_MODEL_PIN_H",
            "#define MAKHOS_NNUE_MODEL_PINNED 1",
            f"#define MAKHOS_NNUE_PIN_MODEL_SHA256 {_c_byte_array(model_sha)}",
            f"#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256 {_c_byte_array(source_sha)}",
            f'#define MAKHOS_NNUE_PIN_MODEL_SHA256_TEXT "{model_sha.hex().upper()}"',
            f'#define MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256_TEXT "{source_sha.hex().upper()}"',
            "#endif",
            "",
        ]),
        encoding="utf-8",
    )


def _compile_shared(compiler: str, src: Path, out: Path, extra_flags: list[str]) -> None:
    flags = [
        "-O2",
        "-std=c17",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-Wno-unused-function",
        "-shared",
        *extra_flags,
    ]
    link_flags = ["-lpthread", "-ldl", "-lm"] if sys.platform != "win32" else []
    if sys.platform != "win32":
        flags.insert(0, "-fPIC")
    if sys.platform.startswith("linux"):
        flags.insert(0, "-D_GNU_SOURCE")
    proc = subprocess.run(
        [compiler, *flags, str(src), *link_flags, "-o", str(out)],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        raise AssertionError(f"compile failed for {src.name}:\n{proc.stderr}")


def _load_nnue_eval_lib(dll_path: Path) -> ctypes.CDLL:
    lib = ctypes.CDLL(str(dll_path))
    lib.makhos_nnue_scalar_load.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
    lib.makhos_nnue_scalar_load.restype = ctypes.c_void_p
    lib.makhos_nnue_scalar_free.argtypes = [ctypes.c_void_p]
    lib.makhos_nnue_scalar_free.restype = None
    lib.makhos_nnue_scalar_last_error.argtypes = []
    lib.makhos_nnue_scalar_last_error.restype = ctypes.c_char_p
    lib.makhos_nnue_scalar_eval.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_uint16),
        ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_uint16),
        ctypes.c_uint32,
        ctypes.POINTER(ctypes.c_int32),
    ]
    lib.makhos_nnue_scalar_eval.restype = ctypes.c_int
    return lib


class SyntheticNnueAndMiniTbTests(unittest.TestCase):
    """End-to-end C17 + Python integration tests powered by synthetic fixtures."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.temp_dir = None
        compiler = shutil.which("clang") or shutil.which("gcc")
        if compiler is None:
            raise unittest.SkipTest("no C compiler available")

        cls.temp_dir = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        tmp = Path(cls.temp_dir.name)
        suffix = native_library_suffix()

        # 1. Synthesize a valid U3B2 .mknnue model + pin header.
        cls.model_path = tmp / "synthetic_u3b2.mknnue"
        cls.model_sha, cls.source_sha, cls.weights = _build_synthetic_u3b2_model(
            cls.model_path
        )
        cls.pin_header = tmp / "synthetic_pin.h"
        _write_model_pin_header(cls.pin_header, cls.model_sha, cls.source_sha)

        # 2. Compile scalar U3B2 evaluator (portable across all CPUs).
        u3b2_flags = [
            "-DMAKHOS_NNUE_U2=1",
            "-DMAKHOS_NNUE_U3=1",
            "-DMAKHOS_NNUE_BUCKETS=2",
        ]
        cls.scalar_dll = tmp / f"nnue_u3b2_scalar{suffix}"
        _compile_shared(
            compiler,
            ROOT / "native" / "makhos_nnue_scalar.c",
            cls.scalar_dll,
            [*u3b2_flags, "-DMAKHOS_ISA_TIER=0"],
        )

        # 3. Compile SSE4.1 U3B2 evaluator on x86-64 to check SIMD vs scalar parity.
        cls.sse41_dll: Path | None = None
        arch = platform.machine().lower()
        if arch in ("x86_64", "amd64", "x64"):
            cls.sse41_dll = tmp / f"nnue_u3b2_sse41{suffix}"
            _compile_shared(
                compiler,
                ROOT / "native" / "makhos_nnue_scalar.c",
                cls.sse41_dll,
                [*u3b2_flags, "-DMAKHOS_ISA_TIER=1", "-msse4.1", "-mpopcnt"],
            )

        # 4. Compile full C17 NNUE search + clockless TB probe DLL pinned to synthetic model.
        cls.search_dll = tmp / f"native_nnue_tbc_synthetic{suffix}"
        _compile_shared(
            compiler,
            ROOT / "native" / "makhos_native_nnue.c",
            cls.search_dll,
            [
                *u3b2_flags,
                "-DMAKHOS_ISA_TIER=0",
                "-DMAKHOS_SHARED_TT=1",
                "-DMAKHOS_LOCKLESS_TT=1",
                "-DMAKHOS_TT_CLUSTER16=1",
                "-DMAKHOS_SEARCH_TB_DRAW=1",
                "-DMAKHOS_SEARCH_TB_WDL=1",
                "-DMAKHOS_SEARCH_TB_CLOCKLESS=1",
                "-include",
                str(cls.pin_header),
            ],
        )

    @classmethod
    def tearDownClass(cls) -> None:
        if cls.temp_dir is not None:
            cls.temp_dir.cleanup()

    def test_synthetic_u3b2_bit_exact_parity_python_scalar_and_simd(self) -> None:
        libs = [("scalar", _load_nnue_eval_lib(self.scalar_dll))]
        if self.sse41_dll is not None:
            libs.append(("sse41", _load_nnue_eval_lib(self.sse41_dll)))

        # Exercise both output buckets: bucket 0 (<= 7 pieces) and bucket 1 (>= 8 pieces),
        # including U3 diagonal-pair feature indices (>= 137).
        vectors = [
            ((1, 35, 68, 128, 140, 310), (4, 38, 70, 128, 155, 420)),
            (
                (0, 5, 10, 15, 20, 64, 69, 74, 130, 200, 500, 800),
                (2, 7, 12, 17, 22, 66, 71, 76, 131, 210, 515, 900),
            ),
        ]

        for label, lib in libs:
            handle = lib.makhos_nnue_scalar_load(
                str(self.model_path).encode("utf-8"),
                self.source_sha,
            )
            self.assertTrue(
                handle,
                f"{label} load failed: {lib.makhos_nnue_scalar_last_error()}",
            )
            try:
                for stm, opp in vectors:
                    expected = _python_u3b2_eval(self.weights, stm, opp)
                    stm_arr = (ctypes.c_uint16 * len(stm))(*stm)
                    opp_arr = (ctypes.c_uint16 * len(opp))(*opp)
                    out = ctypes.c_int32(0)
                    ok = lib.makhos_nnue_scalar_eval(
                        handle, stm_arr, len(stm), opp_arr, len(opp), ctypes.byref(out)
                    )
                    self.assertEqual(
                        ok,
                        1,
                        f"{label} eval failed: {lib.makhos_nnue_scalar_last_error()}",
                    )
                    self.assertEqual(out.value, expected, f"{label} parity mismatch")
            finally:
                lib.makhos_nnue_scalar_free(handle)

    def test_synthetic_u3b2_fails_closed_on_tamper_and_truncation(self) -> None:
        lib = _load_nnue_eval_lib(self.scalar_dll)
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)

            # 1. Wrong source SHA rejected.
            bad_src = bytes([b ^ 0xFF for b in self.source_sha])
            self.assertFalse(
                lib.makhos_nnue_scalar_load(str(self.model_path).encode("utf-8"), bad_src)
            )
            self.assertIn(b"source model", lib.makhos_nnue_scalar_last_error())

            # 2. Single-byte payload flip rejected.
            tampered = tmp_dir / "tampered.mknnue"
            raw = bytearray(self.model_path.read_bytes())
            raw[-1] ^= 0x01
            tampered.write_bytes(bytes(raw))
            self.assertFalse(
                lib.makhos_nnue_scalar_load(str(tampered).encode("utf-8"), self.source_sha)
            )
            self.assertIn(b"checksum", lib.makhos_nnue_scalar_last_error())

            # 3. Truncated file rejected.
            truncated = tmp_dir / "truncated.mknnue"
            truncated.write_bytes(self.model_path.read_bytes()[:100])
            self.assertFalse(
                lib.makhos_nnue_scalar_load(str(truncated).encode("utf-8"), self.source_sha)
            )
            self.assertIn(b"truncated", lib.makhos_nnue_scalar_last_error())

    def test_synthetic_u3b2_native_search_and_hash_bound_release(self) -> None:
        # Run real C17 NNUE search with synthetic U3B2 model.
        state = initial_state()
        after_first = apply_move(state, legal_moves(state)[0])
        with NativeSearch(
            self.search_dll,
            hash_power=16,
            persistent=True,
            nnue_model=self.model_path,
        ) as native:
            self.assertTrue(native.nnue_enabled)
            self.assertEqual(native.nnue_model_sha256, self.model_sha.hex().upper())
            engine = Engine(native_search=native)
            res = engine.search(after_first, SearchLimits(depth=4))
            self.assertEqual(engine.last_search_backend, "native")
            self.assertIn(res.move, legal_moves(after_first))
            self.assertGreaterEqual(res.depth, 4)

        # Verify load_gui_release() accepts matching hashes and fails closed on 1-byte tamper.
        with tempfile.TemporaryDirectory() as tmp:
            rel_root = Path(tmp)
            (rel_root / "config").mkdir()
            (rel_root / "releases" / "syn").mkdir(parents=True)
            (rel_root / "build").mkdir()

            rules_copy = rel_root / "RULESET.json"
            rules_copy.write_bytes((ROOT / "RULESET.json").read_bytes())
            dll_copy = rel_root / "build" / self.search_dll.name
            shutil.copy2(self.search_dll, dll_copy)
            model_copy = rel_root / "build" / self.model_path.name
            shutil.copy2(self.model_path, model_copy)

            dll_sha = hashlib.sha256(dll_copy.read_bytes()).hexdigest().upper()
            model_sha_hex = self.model_sha.hex().upper()
            rules_sha_hex = _RULESET_SHA.hex().upper()

            manifest = {
                "format": "thai-makhos-gui-release-v1",
                "release_id": "synthetic-v3-test",
                "rules_sha256": rules_sha_hex,
                "settings": {
                    "threads": 1,
                    "hash_mb_total": 16,
                    "mode": "best",
                    "rules_profile": "project",
                },
                "tablebases": [],
                "profiles": {
                    "nnue": {
                        "native_library": f"build/{dll_copy.name}",
                        "native_library_sha256": dll_sha,
                        "native_search_abi": 5,
                        "nnue_enabled": True,
                        "nnue_feature_abi": "thai-makhos-pair-921-v3",
                        "nnue_model": f"build/{model_copy.name}",
                        "nnue_model_sha256": model_sha_hex,
                    }
                },
            }
            manifest_path = rel_root / "releases/syn/manifest.json"
            manifest_bytes = json.dumps(manifest).encode("utf-8")
            manifest_path.write_bytes(manifest_bytes)
            pointer = rel_root / "config/gui_release.json"
            pointer.write_text(
                json.dumps({
                    "format": "thai-makhos-gui-release-pointer-v1",
                    "manifest": "releases/syn/manifest.json",
                    "manifest_sha256": hashlib.sha256(manifest_bytes).hexdigest().upper(),
                    "profile": "nnue",
                }),
                encoding="utf-8",
            )

            loaded = load_release(pointer=pointer, root=rel_root)
            self.assertEqual(loaded["release_id"], "synthetic-v3-test")
            self.assertEqual(loaded["nnue_model"], model_copy.resolve())

            # Tamper 1 byte in synthetic model -> must fail closed (never fallback to HCE).
            raw = bytearray(model_copy.read_bytes())
            raw[200] ^= 0x01
            model_copy.write_bytes(bytes(raw))
            with self.assertRaisesRegex(ValueError, "nnue_model checksum mismatch"):
                load_release(pointer=pointer, root=rel_root)

    def test_synthetic_mini_clockless_tablebase_python_native_and_engine_probe(self) -> None:
        counts = (0, 1, 0, 1)  # 1 Black King vs 1 Red King (2 pieces, 4,048 bytes total!)
        boards = _completion_count(0, *counts)
        codes = [0] * (boards * 2)  # DRAW everywhere by default

        # Pick a concrete 2-king state and mark it WIN in 1 ply (distance=1) + another LOSS in 2.
        board_win = [EMPTY] * 32
        board_win[0] = BLACK_KING
        board_win[31] = RED_KING
        win_state = State(tuple(board_win), BLACK)
        win_idx = position_index(win_state, counts)
        codes[win_idx] = encode_clockless(Outcome.WIN, 1)

        board_loss = [EMPTY] * 32
        board_loss[5] = BLACK_KING
        board_loss[26] = RED_KING
        loss_state = State(tuple(board_loss), RED)
        loss_idx = position_index(loss_state, counts)
        codes[loss_idx] = encode_clockless(Outcome.LOSS, 2)

        with tempfile.TemporaryDirectory() as tmp:
            tb_dir = Path(tmp)
            # NativeClocklessTablebase(max_pieces=2) opens all four 2-piece signatures (~14 KB total).
            tb_file = write_signature_file(tb_dir, counts, codes)
            for other_counts in ((0, 1, 1, 0), (1, 0, 0, 1), (1, 0, 1, 0)):
                other_boards = _completion_count(0, *other_counts)
                write_signature_file(tb_dir, other_counts, [0] * (other_boards * 2))

            # 1. Python ClocklessTablebase verifies FNV-1a and probes exact outcomes.
            with ClocklessTablebase(tb_dir, max_pieces=2) as py_tb:
                py_tb.signature_file(counts).verify_checksum()
                p_win = py_tb.probe(win_state)
                p_loss = py_tb.probe(loss_state)
                self.assertEqual(p_win.outcome, Outcome.WIN)
                self.assertEqual(p_win.distance, 1)
                self.assertEqual(p_loss.outcome, Outcome.LOSS)
                self.assertEqual(p_loss.distance, 2)

            # 2. Real C17 NativeClocklessTablebase opens, verifies, and matches Python probes.
            with NativeClocklessTablebase(self.search_dll, tb_dir, max_pieces=2) as native_tb:
                native_tb.verify()
                n_win = native_tb.probe(win_state)
                n_loss = native_tb.probe(loss_state)
                self.assertEqual(n_win, p_win)
                self.assertEqual(n_loss, p_loss)

                # Attach to Engine under invincible2 rules and probe through Engine.search().
                engine = Engine(rules=RULE_PROFILES["invincible2"])
                engine.clockless_tablebase = native_tb
                result = engine.search(win_state, SearchLimits(depth=2))
                self.assertIn(result.move, legal_moves(win_state))
                self.assertTrue(result.bound.exact)

            # 3. 1-byte tamper in tbc_0101.bin must fail closed on verify().
            raw = bytearray(tb_file.read_bytes())
            raw[-1] ^= 0xFF
            tb_file.write_bytes(bytes(raw))
            with ClocklessTablebase(tb_dir, max_pieces=2) as bad_tb:
                with self.assertRaises(ValueError):
                    bad_tb.signature_file(counts).verify_checksum()

    def test_synthetic_wide_v3_nnue_bit_exact_parity_across_isa_and_search(self) -> None:
        """Verify V3 wide NNUE (FT=512, H=64 and FT=384, H=64) across Scalar, SSE4.1, and AVX2.

        Exercises full Sparse-L1 + CoAct permutation + Fused Leaf-Delta (`SPEEDPACK_V3B=1`)
        both at leaf-eval level (vs independent Python reference) and across real depth-5
        search trees (node-for-node, score-for-score, move-for-move parity across ISA tiers).
        """
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler)
        suffix = native_library_suffix()
        arch = platform.machine().lower()
        is_x86_64 = arch in ("x86_64", "amd64", "x64")

        vectors = [
            ((1, 35, 68, 128, 140, 310), (4, 38, 70, 128, 155, 420)),
            (
                (0, 5, 10, 15, 20, 64, 69, 74, 130, 200, 500, 800),
                (2, 7, 12, 17, 22, 66, 71, 76, 131, 210, 515, 900),
            ),
        ]
        state = apply_move(initial_state(), legal_moves(initial_state())[0])

        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp_str:
            tmp = Path(tmp_str)
            for ft_width, hidden_width in ((512, 64), (384, 64)):
                model_path = tmp / f"syn_ft{ft_width}_h{hidden_width}.mknnue"
                model_sha, src_sha, weights = _build_synthetic_u3b2_model(
                    model_path, ft_width=ft_width, hidden_width=hidden_width
                )
                pin_header = tmp / f"pin_ft{ft_width}_h{hidden_width}.h"
                _write_model_pin_header(pin_header, model_sha, src_sha)

                # Confirm V2 (256x32) evaluator rejects wide model cleanly (header mismatch).
                v2_lib = _load_nnue_eval_lib(self.scalar_dll)
                self.assertFalse(
                    v2_lib.makhos_nnue_scalar_load(str(model_path).encode("utf-8"), src_sha)
                )

                base_flags = [
                    "-DMAKHOS_NNUE_U2=1",
                    "-DMAKHOS_NNUE_U3=1",
                    "-DMAKHOS_NNUE_BUCKETS=2",
                    f"-DMAKHOS_NNUE_FEATURE_WIDTH={ft_width}",
                    f"-DMAKHOS_NNUE_HIDDEN_WIDTH={hidden_width}",
                    "-DMAKHOS_NNUE_FAST_AVX2=1",
                    "-DMAKHOS_NNUE_SPARSE_L1=1",
                    "-DMAKHOS_SPEEDPACK_V3B=1",
                    "-DMAKHOS_SHARED_TT=1",
                    "-DMAKHOS_LOCKLESS_TT=1",
                    "-DMAKHOS_TT_CLUSTER16=1",
                    "-include",
                    str(pin_header),
                ]
                tiers: list[tuple[str, list[str]]] = [
                    ("scalar", ["-DMAKHOS_ISA_TIER=0", "-DMAKHOS_NNUE_FORCE_NO_AVX2=1"]),
                ]
                if is_x86_64:
                    tiers.append(("sse41", ["-DMAKHOS_ISA_TIER=1", "-msse4.1", "-mpopcnt"]))
                    tiers.append(("avx2", ["-DMAKHOS_ISA_TIER=2", "-mavx2", "-mfma"]))

                search_ref: tuple[int, int, str] | None = None
                for tier_name, tier_flags in tiers:
                    dll_path = tmp / f"wide_ft{ft_width}_h{hidden_width}_{tier_name}{suffix}"
                    _compile_shared(
                        compiler,
                        ROOT / "native" / "makhos_native_nnue.c",
                        dll_path,
                        [*base_flags, *tier_flags],
                    )
                    lib = _load_nnue_eval_lib(dll_path)
                    lib.makhos_nnue_avx2_supported.argtypes = []
                    lib.makhos_nnue_avx2_supported.restype = ctypes.c_int
                    if tier_name == "avx2" and not lib.makhos_nnue_avx2_supported():
                        continue

                    # 1. Scalar eval parity against independent Python reference.
                    handle = lib.makhos_nnue_scalar_load(str(model_path).encode("utf-8"), src_sha)
                    self.assertTrue(handle, f"{tier_name} FT={ft_width} H={hidden_width} load failed")
                    try:
                        for stm, opp in vectors:
                            expected = _python_u3b2_eval(weights, stm, opp)
                            stm_arr = (ctypes.c_uint16 * len(stm))(*stm)
                            opp_arr = (ctypes.c_uint16 * len(opp))(*opp)
                            out = ctypes.c_int32(0)
                            ok = lib.makhos_nnue_scalar_eval(
                                handle, stm_arr, len(stm), opp_arr, len(opp), ctypes.byref(out)
                            )
                            self.assertEqual(ok, 1)
                            self.assertEqual(
                                out.value,
                                expected,
                                f"{tier_name} FT={ft_width} H={hidden_width} eval mismatch",
                            )
                    finally:
                        lib.makhos_nnue_scalar_free(handle)

                    # 2. Full search tree parity (exercises Sparse L1 + CoAct + Fused Leaf-Delta).
                    with NativeSearch(
                        dll_path, hash_power=16, persistent=True, nnue_model=model_path
                    ) as native:
                        engine = Engine(native_search=native)
                        res = engine.search(state, SearchLimits(depth=5))
                        self.assertEqual(engine.last_search_backend, "native")
                        self.assertGreaterEqual(res.depth, 5)
                        sig = (res.nodes, res.score, str(res.move))
                        if search_ref is None:
                            search_ref = sig
                        else:
                            self.assertEqual(
                                sig,
                                search_ref,
                                f"FT={ft_width} H={hidden_width} {tier_name} vs scalar search drift: {sig} != {search_ref}",
                            )


if __name__ == "__main__":
    unittest.main()
