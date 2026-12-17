"""Freed V2 hardening tests: SpeedPackV3B + PersistentSmpPool, dense TBC v3,
graceful movegen overflow handling, and portable packaging / CI checks.

All tests are self-contained and portable across Windows and Linux/macOS:
- Uses ``tests._native_test_helpers`` (zero hardcoded compiler or drive paths).
- Requires no external ``.mknnue`` weights and no 10 GB tablebase directory.
"""

from __future__ import annotations

import ctypes
import os
from pathlib import Path
import random
import re
import shutil
import struct
import subprocess
import tempfile
import tomllib
import unittest

from makhos.clockless import NO_PROGRESS_UNLIMITED
from makhos.core import BLACK, RED, initial_state, legal_moves, parse_position
from makhos.native import NativeLazySmpSearch, NativeSearch
from tests._native_test_helpers import (
    find_c_compiler,
    find_clang,
    find_gcc,
    has_compiler,
    native_shared_ext,
    posix_shared_compile_flags,
    posix_shared_link_flags,
    repo_root,
    unload_cdll,
)

ROOT = repo_root()

PROJECT_RULES = dict(no_progress_plies=80, repetition_limit=3)
INVINCIBLE2_RULES = dict(no_progress_plies=NO_PROGRESS_UNLIMITED, repetition_limit=3)

POSITIONS = (
    "R:BM12,17,20,22,25,26,30:RM1,3,4,7,9:RK24",
    "R:BM13,14,26,27,28,29,32:RM1,4,6,7,8,15,19",
    "B:BM21,22,24,25,30,31,32:RM1,2,4,6,10,14,16",
    "R:BM14,19,30:BK22:RM5,12:RK2",
)

COMMON_SEARCH_FLAGS = (
    "-DMAKHOS_STRICT_SEARCH_POSITION_KEY=1",
    "-DMAKHOS_SEARCH_TB_DRAW=1",
    "-DMAKHOS_SEARCH_TB_WDL=1",
    "-DMAKHOS_SEARCH_TB_CLOCKLESS=1",
    "-DMAKHOS_NULL_EVAL_GUARD=1",
    "-DMAKHOS_LMR_LOG=1",
    "-DMAKHOS_HISTORY_GRAVITY=1",
    "-DMAKHOS_HISTORY_MALUS=1",
    "-DMAKHOS_SINGULAR=1",
    "-DMAKHOS_NULL_VERIFY=1",
    "-DMAKHOS_TT_CLOCKLESS_KEY=1",
    "-DMAKHOS_TT_CLUSTER16=1",
    "-DMAKHOS_NATIVE_LAZY_SMP=1",
    "-DMAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH=1",
    "-DMAKHOS_SHARED_TT=1",
    "-DMAKHOS_LOCKLESS_TT=1",
    "-DMAKHOS_SMART_TIME=1",
    "-DMAKHOS_SMART_TIME_V2=1",
    "-DMAKHOS_SMP_FRONTIER_VOTE=1",
    "-DMAKHOS_NMP_TAINT_VERIFY=1",
    "-DMAKHOS_NMP_TAINT_SMP_ONLY=1",
    "-DMAKHOS_QSEARCH_CAPTURE_ONLY=1",
    "-DMAKHOS_FAST_QUIET_MOBILITY=1",
    "-DMAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY=1",
    "-DMAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY=1",
    "-DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS=1",
    "-DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY=1",
    "-DMAKHOS_FAST_SEARCH_MOVEGEN=1",
    "-DMAKHOS_TT_PREFETCH=1",
)

SP3B_POOL_FLAGS = (
    "-DMAKHOS_SPEEDPACK_V3=1",
    "-DMAKHOS_SPEEDPACK_V3B=1",
    "-DMAKHOS_PERSISTENT_SMP_POOL=1",
)

# Status codes from native/makhos_endgame_tb.h
MK_EG_OK = 0
MK_EG_MISS = 1
MK_EG_INVALID = 3
MK_EG_CORRUPT = 4
MK_EG_IO = 7
MAKHOS_ENDGAME_API_V1 = 1


class _EndgamePosition(ctypes.Structure):
    _fields_ = [
        ("red", ctypes.c_uint32),
        ("black", ctypes.c_uint32),
        ("kings", ctypes.c_uint32),
        ("turn", ctypes.c_int32),
        ("reversible_plies", ctypes.c_int32),
    ]


class _TBProbe(ctypes.Structure):
    _fields_ = [
        ("struct_size", ctypes.c_uint32),
        ("version", ctypes.c_uint32),
        ("outcome", ctypes.c_int32),
        ("distance", ctypes.c_int32),
        ("material_count", ctypes.c_uint32),
        ("progress", ctypes.c_uint32),
    ]


def _tbc_allowed(piece_type: int, square: int) -> bool:
    return not ((piece_type == 0 and square < 4) or (piece_type == 2 and square >= 28))


def _tbc_boards_for_2p(counts: tuple[int, int, int, int]) -> int:
    types = [t for t, n in enumerate(counts) for _ in range(n)]
    assert len(types) == 2
    t0, t1 = types
    total = 0
    for sq0 in range(32):
        if not _tbc_allowed(t0, sq0):
            continue
        for sq1 in range(32):
            if sq1 == sq0 or not _tbc_allowed(t1, sq1):
                continue
            total += 1
    return total // 2 if t0 == t1 else total


def _write_synthetic_tbc_2p(directory: Path) -> list[tuple[int, int, int, int]]:
    """Build a complete, cryptographically valid 2-piece clockless TB set (~14 KB)."""
    directory.mkdir(parents=True, exist_ok=True)
    signatures = [
        (1, 0, 1, 0),
        (1, 0, 0, 1),
        (0, 1, 1, 0),
        (0, 1, 0, 1),
    ]
    for sig_idx, counts in enumerate(signatures):
        boards = _tbc_boards_for_2p(counts)
        positions = boards * 2
        payload = bytearray(positions * 2)
        wins = 0
        draws = 0
        losses = 0
        max_distance = 0
        checksum = 1469598103934665603
        mask64 = (1 << 64) - 1
        for pos_idx in range(positions):
            # Deterministic non-trivial mix of draws (0), wins (even code => odd distance),
            # and losses (odd code => even distance) so any rank-indexing drift is caught.
            mix = (pos_idx * 131 + sig_idx * 37) % 19
            if mix == 0:
                code = 0
                draws += 1
            else:
                distance = ((pos_idx * 17 + sig_idx * 13) % 90) + 1
                code = distance + 1
                if distance & 1:
                    wins += 1
                else:
                    losses += 1
                if distance > max_distance:
                    max_distance = distance
            lo = code & 0xFF
            hi = (code >> 8) & 0xFF
            payload[pos_idx * 2] = lo
            payload[pos_idx * 2 + 1] = hi
            checksum = ((checksum ^ lo) * 1099511628211) & mask64
            checksum = ((checksum ^ hi) * 1099511628211) & mask64

        header = struct.pack(
            "<8sII4BIQQQQQIIQ",
            b"MKTBCL01",
            1,
            2,
            counts[0],
            counts[1],
            counts[2],
            counts[3],
            2,
            boards,
            positions,
            wins,
            draws,
            losses,
            max_distance,
            0,
            checksum,
        )
        assert len(header) == 80
        bm, bk, rm, rk = counts
        (directory / f"tbc_{bm}{bk}{rm}{rk}.bin").write_bytes(header + payload)
    return signatures


def _outcome(result):
    return (
        result.move.notation,
        result.score,
        result.depth,
        result.nodes,
        tuple(m.notation for m in result.pv),
    )


class SpeedPackV3BPersistentPoolTests(unittest.TestCase):
    """Verify SpeedPackV3B + PersistentSmpPool parity, lifecycle, and rulesets."""

    @classmethod
    def setUpClass(cls) -> None:
        compiler = find_c_compiler()
        if compiler is None:
            raise unittest.SkipTest("a C compiler is required for SpeedPackV3B/Pool tests")
        (ROOT / "build").mkdir(exist_ok=True)
        cls.build = Path(tempfile.mkdtemp(prefix="sp3b-pool-tests-", dir=ROOT / "build"))
        cls.addClassCleanup(shutil.rmtree, cls.build, ignore_errors=True)
        ext = native_shared_ext()
        cls.control_path = cls.build / f"control{ext}"
        cls.sp3b_pool_path = cls.build / f"sp3b_pool{ext}"
        base_flags = [
            "-O2",
            "-std=c17",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-unused-function",
            "-shared",
            "-DMAKHOS_NO_MAIN=1",
            *posix_shared_compile_flags(),
            *COMMON_SEARCH_FLAGS,
        ]
        link_flags = posix_shared_link_flags()
        for out_path, extra in (
            (cls.control_path, ()),
            (cls.sp3b_pool_path, SP3B_POOL_FLAGS),
        ):
            proc = subprocess.run(
                [
                    compiler,
                    *base_flags,
                    *extra,
                    str(ROOT / "native" / "makhos_native.c"),
                    *link_flags,
                    "-o",
                    str(out_path),
                ],
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
            )
            if proc.returncode != 0:
                raise AssertionError(f"compile failed for {out_path.name}:\n{proc.stderr}")

    def test_1t_bit_exact_parity_project_and_invincible2(self) -> None:
        states = (initial_state(), *(parse_position(p) for p in POSITIONS))
        for rules_name, rules in (("project", PROJECT_RULES), ("invincible2", INVINCIBLE2_RULES)):
            with NativeLazySmpSearch(self.control_path, threads=1, hash_mb=16) as ctrl, \
                 NativeLazySmpSearch(self.sp3b_pool_path, threads=1, hash_mb=16) as cand:
                for state in states:
                    with self.subTest(rules=rules_name, pos=state):
                        opts = dict(depth=8, time_ms=None, history={state.position_key: 1}, **rules)
                        r_ctrl = ctrl.search(state, **opts)
                        r_cand = cand.search(state, **opts)
                        self.assertIn(r_cand.move, legal_moves(state))
                        self.assertEqual(_outcome(r_cand), _outcome(r_ctrl))

    def test_persistent_pool_multi_search_clear_and_thread_switching(self) -> None:
        states = (initial_state(), *(parse_position(p) for p in POSITIONS))
        for threads in (1, 2, 4, 8, 2, 1):
            with self.subTest(threads=threads):
                with NativeLazySmpSearch(self.sp3b_pool_path, threads=threads, hash_mb=16) as pool:
                    # 1. Fixed-depth search under project rules.
                    res1 = pool.search(
                        states[0],
                        depth=8,
                        time_ms=None,
                        history={states[0].position_key: 1},
                        **PROJECT_RULES,
                    )
                    st1 = pool.stats
                    self.assertIn(res1.move, legal_moves(states[0]))
                    self.assertGreaterEqual(res1.depth, 7)
                    self.assertLessEqual(res1.depth, 8)
                    self.assertGreaterEqual(st1.leader_depth, 7)
                    self.assertLessEqual(st1.leader_depth, 8)
                    self.assertEqual(st1.requested_threads, threads)
                    self.assertEqual(st1.completed_threads, threads)
                    self.assertEqual(len(st1.worker_nodes), threads)
                    self.assertEqual(sum(st1.worker_nodes), st1.aggregate_nodes)
                    self.assertEqual(res1.nodes, st1.aggregate_nodes)

                    # 2. Clear resets TT & stats cleanly without tearing down the pool.
                    pool.clear()
                    self.assertEqual(pool.stats.aggregate_nodes, 0)

                    # 3. Fixed-depth search under invincible2 (clock-off) rules.
                    res2 = pool.search(
                        states[1],
                        depth=8,
                        time_ms=None,
                        history={states[1].position_key: 1},
                        **INVINCIBLE2_RULES,
                    )
                    st2 = pool.stats
                    self.assertIn(res2.move, legal_moves(states[1]))
                    self.assertGreaterEqual(res2.depth, 7)
                    self.assertLessEqual(res2.depth, 8)
                    self.assertGreaterEqual(st2.leader_depth, 7)
                    self.assertLessEqual(st2.leader_depth, 8)
                    self.assertEqual(st2.completed_threads, threads)
                    self.assertEqual(sum(st2.worker_nodes), st2.aggregate_nodes)

                    # 4. Timed search exercises worker-0 clock + relaxed stop poll.
                    res3 = pool.search(
                        states[2],
                        depth=64,
                        time_ms=60,
                        history={states[2].position_key: 1},
                        **INVINCIBLE2_RULES,
                    )
                    st3 = pool.stats
                    self.assertIn(res3.move, legal_moves(states[2]))
                    self.assertGreater(res3.depth, 0)
                    self.assertEqual(st3.completed_threads, threads)
                    self.assertEqual(sum(st3.worker_nodes), st3.aggregate_nodes)

    def test_persistent_pool_repeated_create_destroy_stability(self) -> None:
        state = parse_position(POSITIONS[3])
        for cycle in range(8):
            with NativeLazySmpSearch(self.sp3b_pool_path, threads=4, hash_mb=8) as pool:
                res = pool.search(
                    state,
                    depth=7,
                    time_ms=None,
                    history={state.position_key: 1},
                    **PROJECT_RULES,
                )
                self.assertIn(res.move, legal_moves(state), f"cycle {cycle}")
                self.assertEqual(pool.stats.completed_threads, 4, f"cycle {cycle}")


class TbcDenseV3ParityTests(unittest.TestCase):
    """Verify makhos_tbc_probe.c dense SPEEDPACK_V3 parity and error codes vs legacy."""

    @classmethod
    def setUpClass(cls) -> None:
        compiler = find_c_compiler()
        if compiler is None:
            raise unittest.SkipTest("a C compiler is required for TBC dense parity tests")
        (ROOT / "build").mkdir(exist_ok=True)
        cls.build = Path(tempfile.mkdtemp(prefix="tbc-dense-tests-", dir=ROOT / "build"))
        cls.addClassCleanup(shutil.rmtree, cls.build, ignore_errors=True)
        ext = native_shared_ext()
        cls.legacy_path = cls.build / f"tbc_legacy{ext}"
        cls.dense_path = cls.build / f"tbc_dense{ext}"
        base_flags = [
            "-O2",
            "-std=c17",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-unused-function",
            "-shared",
            "-DMAKHOS_NO_MAIN=1",
            "-DMAKHOS_SEARCH_TB_DRAW=1",
            "-DMAKHOS_SEARCH_TB_WDL=1",
            "-DMAKHOS_SEARCH_TB_CLOCKLESS=1",
            *posix_shared_compile_flags(),
        ]
        link_flags = posix_shared_link_flags()
        for out_path, v3 in ((cls.legacy_path, 0), (cls.dense_path, 1)):
            proc = subprocess.run(
                [
                    compiler,
                    *base_flags,
                    f"-DMAKHOS_SPEEDPACK_V3={v3}",
                    str(ROOT / "native" / "makhos_native.c"),
                    *link_flags,
                    "-o",
                    str(out_path),
                ],
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
            )
            if proc.returncode != 0:
                raise AssertionError(f"TBC compile failed ({out_path.name}):\n{proc.stderr}")

        cls.tb_dir = cls.build / "tb2_valid"
        cls.signatures = _write_synthetic_tbc_2p(cls.tb_dir)

    @staticmethod
    def _bind_tbc(path: Path) -> ctypes.CDLL:
        lib = ctypes.CDLL(str(path))
        lib.makhos_tbc_version.argtypes = []
        lib.makhos_tbc_version.restype = ctypes.c_int
        lib.makhos_tbc_set_open.argtypes = [
            ctypes.c_char_p,
            ctypes.c_uint32,
            ctypes.POINTER(ctypes.c_void_p),
            ctypes.POINTER(ctypes.c_int32),
        ]
        lib.makhos_tbc_set_open.restype = ctypes.c_int32
        lib.makhos_tbc_set_release.argtypes = [ctypes.c_void_p]
        lib.makhos_tbc_set_release.restype = None
        lib.makhos_tbc_set_signature_count.argtypes = [ctypes.c_void_p]
        lib.makhos_tbc_set_signature_count.restype = ctypes.c_uint32
        lib.makhos_tbc_set_verify.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
        lib.makhos_tbc_set_verify.restype = ctypes.c_int32
        lib.makhos_tbc_set_probe.argtypes = [
            ctypes.c_void_p,
            ctypes.POINTER(_EndgamePosition),
            ctypes.POINTER(_TBProbe),
        ]
        lib.makhos_tbc_set_probe.restype = ctypes.c_int32
        return lib

    @staticmethod
    def _probe(
        lib: ctypes.CDLL,
        handle: ctypes.c_void_p,
        red: int,
        black: int,
        kings: int,
        turn: int,
        struct_size: int | None = None,
        version: int = MAKHOS_ENDGAME_API_V1,
    ) -> tuple[int, int, int, int]:
        pos = _EndgamePosition(red=red, black=black, kings=kings, turn=turn, reversible_plies=0)
        out = _TBProbe(
            struct_size=ctypes.sizeof(_TBProbe) if struct_size is None else struct_size,
            version=version,
            outcome=0,
            distance=0,
            material_count=0,
            progress=0,
        )
        status = lib.makhos_tbc_set_probe(handle, ctypes.byref(pos), ctypes.byref(out))
        return int(status), int(out.outcome), int(out.distance), int(out.material_count)

    def test_dense_v3_matches_legacy_on_all_signatures_and_error_codes(self) -> None:
        legacy = self._bind_tbc(self.legacy_path)
        dense = self._bind_tbc(self.dense_path)
        h_leg = ctypes.c_void_p()
        h_den = ctypes.c_void_p()
        try:
            self.assertEqual(legacy.makhos_tbc_version(), 1)
            self.assertEqual(dense.makhos_tbc_version(), 1)

            failed_leg = ctypes.c_int32(-99)
            failed_den = ctypes.c_int32(-99)
            tb_bytes = str(self.tb_dir).encode("utf-8")
            self.assertEqual(
                legacy.makhos_tbc_set_open(tb_bytes, 2, ctypes.byref(h_leg), ctypes.byref(failed_leg)),
                MK_EG_OK,
            )
            self.assertEqual(
                dense.makhos_tbc_set_open(tb_bytes, 2, ctypes.byref(h_den), ctypes.byref(failed_den)),
                MK_EG_OK,
            )
            self.assertEqual(legacy.makhos_tbc_set_signature_count(h_leg), 4)
            self.assertEqual(dense.makhos_tbc_set_signature_count(h_den), 4)
            for idx in range(4):
                self.assertEqual(legacy.makhos_tbc_set_verify(h_leg, idx), MK_EG_OK)
                self.assertEqual(dense.makhos_tbc_set_verify(h_den, idx), MK_EG_OK)

            # 1. Probe 240 valid positions across all 4 piece-type pairs & both turns.
            rng = random.Random(20261215)
            probed = 0
            for bm, bk, rm, rk in self.signatures:
                b_squares = [sq for sq in range(32) if _tbc_allowed(0 if bm else 1, sq)]
                r_squares = [sq for sq in range(32) if _tbc_allowed(2 if rm else 3, sq)]
                for _ in range(30):
                    bsq = rng.choice(b_squares)
                    rsq = rng.choice([sq for sq in r_squares if sq != bsq])
                    black = 1 << bsq
                    red = 1 << rsq
                    kings = (black if bk else 0) | (red if rk else 0)
                    for turn in (BLACK, RED):
                        res_leg = self._probe(legacy, h_leg, red, black, kings, turn)
                        res_den = self._probe(dense, h_den, red, black, kings, turn)
                        self.assertEqual(res_leg[0], MK_EG_OK)
                        self.assertEqual(
                            res_den,
                            res_leg,
                            f"mismatch for sig={(bm,bk,rm,rk)} b={bsq} r={rsq} turn={turn}",
                        )
                        probed += 1
            self.assertEqual(probed, 240)

            # 2. Error-code parity across every invalid / boundary / miss condition.
            error_cases = [
                # (label, red, black, kings, turn, struct_size, version, expected_status)
                ("bad_struct_size", 1 << 5, 1 << 20, 0, BLACK, 4, MAKHOS_ENDGAME_API_V1, MK_EG_INVALID),
                ("bad_version", 1 << 5, 1 << 20, 0, BLACK, None, 99, MK_EG_INVALID),
                ("overlap", 1 << 10, 1 << 10, 0, BLACK, None, MAKHOS_ENDGAME_API_V1, MK_EG_INVALID),
                ("stray_king", 1 << 5, 1 << 20, 1 << 12, BLACK, None, MAKHOS_ENDGAME_API_V1, MK_EG_INVALID),
                ("bad_turn", 1 << 5, 1 << 20, 0, 99, None, MAKHOS_ENDGAME_API_V1, MK_EG_INVALID),
                ("own_equals_all", 0, 1 << 20, 1 << 20, BLACK, None, MAKHOS_ENDGAME_API_V1, MK_EG_INVALID),
                ("bm_on_promo_row", 1 << 10, 1 << 0, 0, BLACK, None, MAKHOS_ENDGAME_API_V1, MK_EG_INVALID),
                ("bm_on_promo_sq3", 1 << 10, 1 << 3, 0, RED, None, MAKHOS_ENDGAME_API_V1, MK_EG_INVALID),
                ("rm_on_promo_sq28", 1 << 28, 1 << 10, 0, BLACK, None, MAKHOS_ENDGAME_API_V1, MK_EG_INVALID),
                ("rm_on_promo_sq31", 1 << 31, 1 << 10, 0, RED, None, MAKHOS_ENDGAME_API_V1, MK_EG_INVALID),
                ("own_zero_loss", 1 << 5, 0, 0, BLACK, None, MAKHOS_ENDGAME_API_V1, MK_EG_OK),
                ("miss_3_pieces", (1 << 5) | (1 << 6), 1 << 20, 0, BLACK, None, MAKHOS_ENDGAME_API_V1, MK_EG_MISS),
            ]
            for label, red, black, kings, turn, sz, ver, expected in error_cases:
                with self.subTest(case=label):
                    res_leg = self._probe(legacy, h_leg, red, black, kings, turn, sz, ver)
                    res_den = self._probe(dense, h_den, red, black, kings, turn, sz, ver)
                    self.assertEqual(res_leg[0], expected)
                    self.assertEqual(res_den, res_leg)
                    if label == "own_zero_loss":
                        self.assertEqual((res_den[1], res_den[2]), (-1, 0))

            # 3. Null handle & missing directory & corrupt payload / header rejection.
            null_res_leg = self._probe(legacy, ctypes.c_void_p(0), 1 << 5, 1 << 20, 0, BLACK)
            null_res_den = self._probe(dense, ctypes.c_void_p(0), 1 << 5, 1 << 20, 0, BLACK)
            self.assertEqual(null_res_leg[0], MK_EG_INVALID)
            self.assertEqual(null_res_den[0], MK_EG_INVALID)

            missing_dir = str(self.build / "does_not_exist").encode("utf-8")
            tmp_h = ctypes.c_void_p()
            tmp_fk = ctypes.c_int32()
            self.assertEqual(
                dense.makhos_tbc_set_open(missing_dir, 2, ctypes.byref(tmp_h), ctypes.byref(tmp_fk)),
                MK_EG_IO,
            )

            # Corrupt payload byte -> verify must return MK_EG_CORRUPT on both.
            corrupt_dir = self.build / "tb2_corrupt_payload"
            _write_synthetic_tbc_2p(corrupt_dir)
            target = corrupt_dir / "tbc_0101.bin"
            raw = bytearray(target.read_bytes())
            raw[80] ^= 0xFF
            target.write_bytes(raw)
            for lib in (legacy, dense):
                ch = ctypes.c_void_p()
                cf = ctypes.c_int32()
                self.assertEqual(
                    lib.makhos_tbc_set_open(str(corrupt_dir).encode("utf-8"), 2, ctypes.byref(ch), ctypes.byref(cf)),
                    MK_EG_OK,
                )
                try:
                    statuses = [lib.makhos_tbc_set_verify(ch, i) for i in range(4)]
                    self.assertIn(MK_EG_CORRUPT, statuses)
                finally:
                    lib.makhos_tbc_set_release(ch)

            # Corrupt header magic -> open must fail with MK_EG_CORRUPT on both.
            bad_hdr_dir = self.build / "tb2_corrupt_header"
            _write_synthetic_tbc_2p(bad_hdr_dir)
            hdr_target = bad_hdr_dir / "tbc_1010.bin"
            raw_hdr = bytearray(hdr_target.read_bytes())
            raw_hdr[0:4] = b"BAD!"
            hdr_target.write_bytes(raw_hdr)
            for lib in (legacy, dense):
                ch = ctypes.c_void_p()
                cf = ctypes.c_int32()
                self.assertEqual(
                    lib.makhos_tbc_set_open(str(bad_hdr_dir).encode("utf-8"), 2, ctypes.byref(ch), ctypes.byref(cf)),
                    MK_EG_CORRUPT,
                )
        finally:
            if h_leg.value:
                legacy.makhos_tbc_set_release(h_leg)
            if h_den.value:
                dense.makhos_tbc_set_release(h_den)
            unload_cdll(legacy)
            unload_cdll(dense)


class MovegenOverflowHardeningTests(unittest.TestCase):
    """Verify movegen overflow returns gracefully without calling host exit()."""

    def test_native_source_has_no_exit_calls(self) -> None:
        source = (ROOT / "native" / "makhos_native.c").read_text(encoding="utf-8")
        # Strip line/block comments before scanning for exit(.
        stripped = re.sub(r"/\*.*?\*/", "", source, flags=re.DOTALL)
        stripped = re.sub(r"//.*", "", stripped)
        self.assertIsNone(
            re.search(r"\bexit\s*\(", stripped),
            "native/makhos_native.c must not terminate the host process with exit()",
        )

    def test_movegen_overflow_paths_do_not_exit_host(self) -> None:
        compiler = find_c_compiler()
        if compiler is None:
            raise unittest.SkipTest("a C compiler is required for movegen overflow harness")
        (ROOT / "build").mkdir(exist_ok=True)
        build = Path(tempfile.mkdtemp(prefix="movegen-overflow-", dir=ROOT / "build"))
        self.addCleanup(shutil.rmtree, build, ignore_errors=True)

        harness_c = build / "overflow_harness.c"
        exe_ext = ".exe" if os.name == "nt" else ""
        harness_exe = build / f"overflow_harness{exe_ext}"
        harness_c.write_text(
            r"""
#define MAKHOS_NO_MAIN 1
#define MAKHOS_QSEARCH_CAPTURE_ONLY 1
#define MAKHOS_SPEEDPACK_V3 1
#define MAKHOS_SPEEDPACK_V3B 1
#include "makhos_native.c"

int main(void) {
    MoveList *list = calloc(1, sizeof(*list));
    if (!list) return 10;
    Position start = initial_position();

    /* 1. Normal generation succeeds. */
    if (!generate_moves_checked(start, list) || list->count != 7) {
        free(list);
        return 11;
    }

    /* 2. append_move at MAX_MOVES returns false instead of calling exit(). */
    list->count = MAX_MOVES;
    Move dummy;
    memset(&dummy, 0, sizeof(dummy));
    if (append_move(list, &dummy, start) != false) {
        free(list);
        return 12;
    }

    /* 3. Capture position with saturated partial path hits MAKHOS_MAX_PATH overflow cleanly. */
    Position cap;
    memset(&cap, 0, sizeof(cap));
    /* Black king on square 9 (row 2, col 3), Red man on square 5 (row 1, col 2), square 0 empty. */
    cap.black = bit_at(9);
    cap.red = bit_at(5);
    cap.kings = bit_at(9);
    cap.turn = BLACK;

    Move saturated;
    memset(&saturated, 0, sizeof(saturated));
    saturated.path[0] = 9;
    saturated.path_len = MAKHOS_MAX_PATH;
    saturated.capture_count = MAKHOS_MAX_PATH - 1;

    list->count = 0;
    bool overflow = false;
    reference_capture_recursive(cap, 9, true, saturated, list, &overflow);
    if (!overflow) {
        free(list);
        return 13;
    }

    /* 4. Qsearch capture generator also flags overflow cleanly without exit(). */
    list->count = 0;
    overflow = false;
    qsearch_capture_recursive(cap, 9, true, saturated, list, &overflow);
    if (!overflow) {
        free(list);
        return 14;
    }

    /* 5. Capture leaf with full MoveList sets overflow cleanly without exit(). */
    Move single;
    memset(&single, 0, sizeof(single));
    single.path[0] = 9;
    single.path_len = 1;
    list->count = MAX_MOVES;
    overflow = false;
    reference_capture_recursive(cap, 9, true, single, list, &overflow);
    if (!overflow) {
        free(list);
        return 15;
    }

    free(list);
    puts("OVERFLOW_HANDLED_GRACEFULLY");
    return 0;
}
""",
            encoding="utf-8",
        )
        cmd = [
            compiler,
            "-O2",
            "-std=c17",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-unused-function",
            f"-I{ROOT / 'native'}",
        ]
        if os.name != "nt":
            cmd.append("-D_GNU_SOURCE")
        cmd.append(str(harness_c))
        cmd.extend(posix_shared_link_flags())
        cmd.extend(["-o", str(harness_exe)])
        comp = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, check=False)
        self.assertEqual(comp.returncode, 0, f"harness compile failed:\n{comp.stderr}")

        run = subprocess.run([str(harness_exe)], cwd=ROOT, capture_output=True, text=True, check=False)
        self.assertEqual(run.returncode, 0, f"harness failed rc={run.returncode}:\n{run.stdout}\n{run.stderr}")
        self.assertIn("OVERFLOW_HANDLED_GRACEFULLY", run.stdout)


class PackagingAndCiHardeningTests(unittest.TestCase):
    """Verify pyproject.toml packaging, Linux universal script, CI workflow, and test portability."""

    def test_pyproject_metadata_and_asset_declarations(self) -> None:
        pyproject_path = ROOT / "pyproject.toml"
        cfg = tomllib.loads(pyproject_path.read_text(encoding="utf-8"))
        project = cfg["project"]
        self.assertEqual(project["name"], "freed")
        self.assertEqual(project["version"], "2.0.0")
        self.assertIn("freed", project["scripts"])
        self.assertIn("makhos", project["scripts"])
        extras = project["optional-dependencies"]
        for extra in ("tune", "dev", "test"):
            self.assertIn(extra, extras)

        data_files = cfg["tool"]["setuptools"]["data-files"]
        declared_assets = [item for files in data_files.values() for item in files]
        for expected in (
            "RULESET.json",
            "web/index.html",
            "web/app.js",
            "web/style.css",
            "config/gui_release.json",
            "docs/NNUE.md",
            "docs/PROTOCOL.md",
        ):
            self.assertIn(expected, declared_assets)
            self.assertTrue((ROOT / expected).is_file(), f"declared data file missing: {expected}")

        try:
            from setuptools import Distribution
            from setuptools.config.pyprojecttoml import apply_configuration
        except ImportError:
            return
        dist = Distribution()
        apply_configuration(dist, pyproject_path)
        self.assertTrue(dist.data_files)

    def test_linux_universal_build_script_and_ci_workflow(self) -> None:
        sh_path = ROOT / "tools" / "build" / "build_universal.sh"
        raw = sh_path.read_bytes()
        self.assertNotIn(b"\r", raw, "build_universal.sh must use LF line endings")
        text = raw.decode("utf-8")
        for token in (
            "x86-64",
            "sse41-popcnt",
            "avx2",
            "bmi2",
            "avxvnni",
            "avx512vnni",
            "--speedpack-v3b",
            "--persistent-smp-pool",
            "universal_manifest.json",
        ):
            self.assertIn(token, text)

        ci_path = ROOT / ".github" / "workflows" / "ci.yml"
        ci_text = ci_path.read_text(encoding="utf-8")
        self.assertIn("linux-x64:", ci_text)
        self.assertIn("windows-x64:", ci_text)
        self.assertIn("861842812", ci_text)
        self.assertIn("14533014", ci_text)
        try:
            import yaml
        except ImportError:
            return
        parsed = yaml.safe_load(ci_text)
        self.assertIn("linux-x64", parsed["jobs"])
        self.assertIn("windows-x64", parsed["jobs"])

    def test_helpers_and_no_hardcoded_paths_in_test_modules(self) -> None:
        self.assertEqual(repo_root(), ROOT)
        self.assertIn(native_shared_ext(), (".dll", ".so", ".dylib"))
        self.assertEqual(has_compiler(), (find_clang() is not None or find_gcc() is not None))

        for test_file in sorted((ROOT / "tests").glob("test_*.py")):
            if test_file.name == Path(__file__).name:
                continue
            content = test_file.read_text(encoding="utf-8")
            self.assertNotIn(
                r"D:\ThaiMakhosEngine",
                content,
                f"hardcoded drive path found in {test_file.name}",
            )
            # test_native_nnue_v2_matrix.py keeps an isolated PATH-first Windows fallback;
            # every other test module must delegate compiler lookup to _native_test_helpers.
            if test_file.name != "test_native_nnue_v2_matrix.py":
                self.assertNotIn(
                    r"C:\Program Files\LLVM\bin\clang.exe",
                    content,
                    f"hardcoded clang path found in {test_file.name}",
                )


if __name__ == "__main__":
    unittest.main()
