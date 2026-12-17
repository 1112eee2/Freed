"""The search DLL's clockless probe against the Python reader.

The real-table checks need a DLL built with -TablebaseClockless
(MAKHOS_TBC_SEARCH_DLL, default build/inv2tbc2/search/...) and the 10 GB
tables (MAKHOS_TBC_DIR, see makhos.native_clockless.default_clockless_directory).
"""

import os
import random
import shutil
import struct
import tempfile
import unittest
from dataclasses import replace
from pathlib import Path

from makhos.clockless_tablebase import (
    HEADER,
    ClocklessTablebase,
    signature_file_name,
    state_at,
    write_signature_file,
)
from makhos.clockless_solver import signatures
from makhos.core import BLACK, RED, State
from makhos.exact import Outcome
from makhos.native_clockless import NativeClocklessTablebase, default_clockless_directory
from makhos.ranked_tablebase import _completion_count

ROOT = Path(__file__).resolve().parents[1]
DLL = Path(os.environ.get(
    "MAKHOS_TBC_SEARCH_DLL",
    ROOT / "build" / "inv2tbc2" / "search" / "makhos_native_nnue_candidate_v1.dll",
))
TABLES = default_clockless_directory()
HAVE_DLL = DLL.is_file()
HAVE_TABLES = (TABLES / "tbc_0101.bin").is_file() and (TABLES / "tbc_3030.bin").is_file()


def random_positions(rng, count):
    """Random (signature, index) pairs over 2..6 pieces, both sides to move."""

    by_pieces = {pieces: signatures(pieces) for pieces in range(2, 7)}
    for _ in range(count):
        pieces = rng.randint(2, 6)
        counts = rng.choice(by_pieces[pieces])
        positions = _completion_count(0, *counts) * 2
        yield counts, rng.randrange(positions)


@unittest.skipUnless(HAVE_DLL and HAVE_TABLES, "clockless search DLL or tables missing")
class NativeAgainstPythonReader(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.native = NativeClocklessTablebase(DLL, TABLES, verify=False)
        cls.python = ClocklessTablebase(TABLES)

    @classmethod
    def tearDownClass(cls):
        cls.native.close()
        cls.python.close()

    def test_every_signature_is_mapped(self):
        self.assertEqual(self.native.signature_count, sum(len(signatures(n)) for n in range(2, 7)))

    def test_random_positions_match_value_and_distance(self):
        rng = random.Random(20261122)
        checked = {pieces: 0 for pieces in range(2, 7)}
        outcomes = {Outcome.WIN: 0, Outcome.DRAW: 0, Outcome.LOSS: 0}
        for counts, index in random_positions(rng, 6000):
            state = state_at(counts, index)
            expected = self.python.probe(state)
            actual = self.native.probe(state)
            self.assertEqual(actual, expected, (counts, index))
            checked[sum(counts)] += 1
            outcomes[expected.outcome] += 1
        self.assertTrue(all(checked.values()), checked)
        self.assertTrue(all(outcomes.values()), outcomes)

    def test_clock_is_ignored(self):
        rng = random.Random(7)
        for counts, index in random_positions(rng, 200):
            state = state_at(counts, index)
            self.assertEqual(
                self.native.probe(replace(state, reversible_plies=150)), self.native.probe(state))

    def test_side_without_pieces_has_lost(self):
        board = [0] * 32
        board[10] = 4  # one black king, red has nothing
        status, outcome, distance = self.native.probe_code(State(tuple(board), RED))
        self.assertEqual((status, outcome, distance), (0, -1, 0))
        status, _, _ = self.native.probe_code(State(tuple(board), BLACK))
        self.assertEqual(status, 3)  # invalid: the game already ended

    def test_seven_pieces_miss(self):
        board = [0] * 32
        for square in (8, 9, 10, 11):
            board[square] = 1
        for square in (20, 21, 22):
            board[square] = 2
        status, _, _ = self.native.probe_code(State(tuple(board), BLACK))
        self.assertEqual(status, 1)

    def test_borrow_retains_until_release(self):
        address, probe, release = self.native.borrow_for_search()
        self.assertTrue(address and probe)
        release()
        release()  # once only


@unittest.skipUnless(HAVE_DLL, "clockless search DLL missing")
class RefusesBadFiles(unittest.TestCase):
    """Two-piece fakes: every position a draw, valid headers unless broken."""

    def setUp(self):
        self.directory = Path(tempfile.mkdtemp(prefix="tbc-native-"))
        for counts in signatures(2):
            write_signature_file(self.directory, counts, [0] * (_completion_count(0, *counts) * 2))

    def tearDown(self):
        shutil.rmtree(self.directory, ignore_errors=True)

    def open(self, verify=True):
        return NativeClocklessTablebase(DLL, self.directory, max_pieces=2, verify=verify)

    def path(self, counts=(0, 1, 0, 1)):
        return self.directory / signature_file_name(counts)

    def test_valid_fakes_open_and_verify(self):
        with self.open() as table:
            self.assertTrue(table.verified)
            board = [0] * 32
            board[0], board[31] = 3, 4
            self.assertEqual(table.probe(State(tuple(board), RED)).outcome, Outcome.DRAW)

    def test_missing_signature_is_refused(self):
        self.path().unlink()
        with self.assertRaisesRegex(ValueError, "io.*tbc_0101"):
            self.open()

    def test_other_rule_flags_are_refused(self):
        data = bytearray(self.path().read_bytes())
        fields = list(HEADER.unpack_from(data, 0))
        fields[14] = 1  # rule_flags: the retired lone-kings draw
        HEADER.pack_into(data, 0, *fields)
        self.path().write_bytes(bytes(data))
        with self.assertRaisesRegex(ValueError, "corrupt.*tbc_0101"):
            self.open(verify=False)

    def test_truncated_file_is_refused(self):
        self.path().write_bytes(self.path().read_bytes()[:-2])
        with self.assertRaisesRegex(ValueError, "corrupt"):
            self.open(verify=False)

    def test_payload_change_fails_verification(self):
        data = bytearray(self.path().read_bytes())
        data[HEADER.size] = 2  # a win code, header still says all draws
        self.path().write_bytes(bytes(data))
        with self.open(verify=False) as table:
            self.assertFalse(table.verified)
        with self.assertRaisesRegex(ValueError, "verification failed.*tbc_0101"):
            self.open(verify=True)

    def test_checksum_mismatch_fails_verification(self):
        data = bytearray(self.path().read_bytes())
        struct.pack_into("<Q", data, 72, 12345)
        self.path().write_bytes(bytes(data))
        with self.assertRaisesRegex(ValueError, "verification failed"):
            self.open(verify=True)


if __name__ == "__main__":
    unittest.main()
