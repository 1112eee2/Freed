"""The interactive engine attaches the ranked tablebases to the main native search.

Uses the built candidate DLLs (a MAKHOS_SEARCH_TB_WDL Lazy-SMP build and its
feature-off twin), the NNUE model and C4 endgame DLL they were built with and
the mapped TB4--TB6 files; every test skips when one of these is missing.
"""

import contextlib
import io
import os
from pathlib import Path
import time
import unittest
from unittest.mock import Mock, patch

from makhos import engine_manager as em
from makhos.compact_tb3 import DEFAULT_ARTIFACT, CompactTablebase
from makhos.core import legal_moves, parse_position
from makhos.native import NativeLazySmpSearch, NativeSearch, native_tablebase_wdl_available
from makhos.ranked_tablebase import RankedTablebase
from makhos.search import Engine, SearchLimits

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
GUI = BUILD / "tbprobe_gui"
DLL_NAME = "makhos_native_nnue_candidate_v1.dll"
FEATURE_ON = BUILD / "tbp_lazy_wdl" / DLL_NAME
FEATURE_OFF = BUILD / "tbp_lazy_off" / DLL_NAME
MODEL = GUI / "model.mknnue"
ENDGAME = GUI / "endgame_c4" / "makhos_endgame_search_nnue.dll"
TABLES = tuple(BUILD / f"tb{pieces}_np80.compact.bin" for pieces in (4, 5, 6))
REQUIRED = (FEATURE_ON, FEATURE_OFF, MODEL, ENDGAME, DEFAULT_ARTIFACT, *TABLES)
# From a W1 game: the same game at ply 28 and ply 22. The search reaches the
# 4-6 piece tablebases from both within a few plies.
EIGHT_PIECES = "B:BM19,21,30,32:RM2,10,13,14"
TEN_PIECES = "B:BM18,21,26,30,32:RM1,2,9,10,13"
DEPTH = SearchLimits(depth=8)


def quiet():
    return contextlib.redirect_stderr(io.StringIO())


def recording(obj, name, events, label):
    """Patch one method so that calls are listed in ``events`` and still run."""
    real = getattr(obj, name)

    def wrapper(*args, **kwargs):
        events.append(label)
        return real(*args, **kwargs)

    return patch.object(obj, name, wrapper)


@unittest.skipUnless(all(path.is_file() for path in REQUIRED) and os.name == "nt",
                     "candidate DLLs, model, endgame DLL and TB4-6 files required")
class SearchTablebaseAttachTests(unittest.TestCase):
    def make_engine(self, dll: Path, *, threads: int, tb3: bool = True, endgame: bool = True,
                    endgame_library: Path = ENDGAME, pieces=(4, 5, 6)) -> Engine:
        """An engine like get_default_engine makes it, without the global state."""
        ranked = [RankedTablebase(TABLES[piece - 4]) for piece in pieces]
        search = em._create_native_search(dll, threads=threads, hash_mb=16, nnue_model=MODEL)
        engine = Engine(ranked_tablebases=ranked, native_search=search, native_endgame_enabled=endgame)
        engine.native_endgame_library = endgame_library
        engine.native_endgame_tablebase = None
        engine.native_endgame_evaluator = None
        if tb3:
            em._attach_native_tablebase(engine, CompactTablebase())
        self.addCleanup(em._close_engine_resources, engine)
        return engine

    def search(self, engine: Engine, text: str, limits: SearchLimits = DEPTH):
        state = parse_position(text)
        em.prepare_root_search(engine, state)
        result = engine.search(state, limits=limits)
        self.assertIn(result.move, legal_moves(state))
        self.assertEqual(engine.last_search_backend, "native")
        return result

    def test_capability_is_read_from_the_dll(self) -> None:
        self.assertTrue(native_tablebase_wdl_available(FEATURE_ON))
        self.assertFalse(native_tablebase_wdl_available(FEATURE_OFF))
        for threads, kind in ((1, NativeSearch), (2, NativeLazySmpSearch)):
            for dll, expected in ((FEATURE_ON, True), (FEATURE_OFF, False)):
                with self.subTest(threads=threads, dll=dll.parent.name):
                    search = em._create_native_search(dll, threads=threads, hash_mb=16, nnue_model=MODEL)
                    self.addCleanup(search.close)
                    self.assertIsInstance(search, kind)
                    self.assertIs(search.supports_tablebase_wdl, expected)
                    self.assertIs(em._search_tablebase_capable(search), expected)
        # A draw-only DLL or a test double is not capable either.
        self.assertFalse(em._search_tablebase_capable(Mock()))
        self.assertFalse(em._search_tablebase_capable(
            Mock(supports_tablebase_draw=True, supports_tablebase_wdl=False)))

    def test_dll_without_the_feature_gets_nothing_and_searches_as_before(self) -> None:
        for threads in (1, 2):
            with self.subTest(threads=threads):
                plain = self.make_engine(FEATURE_OFF, threads=threads)
                managed = self.make_engine(FEATURE_OFF, threads=threads)
                self.assertFalse(em.ensure_search_tablebase(managed))
                self.assertTrue(em.ensure_native_tablebase_ready(managed))  # TB3 only
                self.assertIsNone(managed.native_endgame_tablebase)  # nothing was even opened
                self.assertEqual(managed.search_tablebase_status, "unsupported")
                provenance = em.search_tablebase_provenance(managed)
                self.assertFalse(provenance["search_tablebase_capable"])
                self.assertFalse(provenance["search_tablebase_attached"])
                self.assertIsNone(provenance["search_tablebase_probes"])
                state = parse_position(EIGHT_PIECES)
                self.assertIsNone(em.prepare_root_search(managed, state))
                a = managed.search(state, DEPTH)
                b = plain.search(state, DEPTH)
                self.assertIn(a.move, legal_moves(state))
                if threads == 1:  # one thread is deterministic; helpers are not
                    self.assertEqual((a.move, a.score, a.nodes), (b.move, b.score, b.nodes))
                self.assertFalse(em.search_tablebase_provenance(managed)["search_tablebase_attached"])

    def test_attach_counts_probes_at_seven_to_ten_pieces(self) -> None:
        for threads, kind in ((1, NativeSearch), (4, NativeLazySmpSearch)):
            for text in (EIGHT_PIECES, TEN_PIECES):
                with self.subTest(threads=threads, position=text):
                    engine = self.make_engine(FEATURE_ON, threads=threads)
                    self.assertIsInstance(engine.native_search, kind)
                    self.assertEqual(engine.native_search.tablebase_counters(), (0, 0, 0))
                    self.assertTrue(em.ensure_native_tablebase_ready(engine))
                    self.assertEqual(engine.search_tablebase_status, "attached")
                    self.assertIs(engine.search_tablebase_target, engine.native_search)
                    self.assertGreater(engine.native_endgame_tablebase.max_pieces, 5)
                    result = self.search(engine, text)
                    provenance = em.engine_search_provenance(engine)
                    self.assertTrue(provenance["search_tablebase_attached"])
                    self.assertEqual(provenance["search_tablebase_max_pieces"], 6)
                    self.assertGreater(provenance["search_tablebase_probes"], 0)
                    self.assertGreater(provenance["search_tablebase_decisive_cutoffs"], 0)
                    self.assertEqual(provenance["search_tablebase_errors"], 0)
                    self.assertEqual(provenance["search_tablebase_status"], "attached")
                    self.assertGreaterEqual(result.depth, 8)

    def test_root_search_attaches_without_an_earlier_ready_call(self) -> None:
        """A request that finds TB3 loaded attaches before it searches."""
        engine = self.make_engine(FEATURE_ON, threads=1)
        self.assertIsNone(getattr(engine, "search_tablebase_target", None))
        self.search(engine, EIGHT_PIECES)
        self.assertEqual(engine.search_tablebase_status, "attached")
        self.assertGreater(engine.native_search.tablebase_counters()[0], 0)

    def test_attached_search_answers_with_a_legal_move_that_the_plain_search_also_plays(self) -> None:
        on = self.make_engine(FEATURE_ON, threads=1)
        off = self.make_engine(FEATURE_OFF, threads=1)
        for text in (EIGHT_PIECES, TEN_PIECES):
            state = parse_position(text)
            moves = {move.notation for move in legal_moves(state)}
            self.assertIn(self.search(on, text).move.notation, moves)
            self.assertIn(self.search(off, text).move.notation, moves)

    def test_never_waits_for_tb3(self) -> None:
        engine = self.make_engine(FEATURE_ON, threads=1, tb3=False)
        service = Mock()
        service.ready.return_value = None
        with patch.object(em, "TB3_SERVICE", service), patch.object(em, "start_native_tablebase_warmup") as start:
            began = time.perf_counter()
            self.assertFalse(em.ensure_search_tablebase(engine))
            self.assertLess(time.perf_counter() - began, 0.5)
            start.assert_called()  # the background load is asked for, never joined
        self.assertEqual(engine.search_tablebase_status, "waiting")
        self.assertIsNone(engine.native_endgame_tablebase)
        state = parse_position(EIGHT_PIECES)
        self.assertIn(engine.search(state, DEPTH).move, legal_moves(state))  # plays without it
        self.assertEqual(em.search_tablebase_provenance(engine)["search_tablebase_probes"], None)
        # TB3 arrives: the next call attaches.
        service.ready.return_value = CompactTablebase()
        self.addCleanup(service.ready.return_value.close)
        with patch.object(em, "TB3_SERVICE", service), patch.object(em, "start_native_tablebase_warmup"):
            self.assertTrue(em.ensure_native_tablebase_ready(engine))
        self.assertEqual(engine.search_tablebase_status, "attached")

    def test_unavailable_resources_leave_the_engine_playing(self) -> None:
        state = parse_position(EIGHT_PIECES)
        with self.subTest("a ranked file is not loaded"):
            engine = self.make_engine(FEATURE_ON, threads=1, pieces=(4, 5))
            self.assertFalse(em.ensure_search_tablebase(engine))
            self.assertEqual(engine.search_tablebase_status, "unavailable")
            self.assertIn("6", engine.search_tablebase_reason)
            self.assertIn(engine.search(state, DEPTH).move, legal_moves(state))
        with self.subTest("native endgame is switched off"):
            engine = self.make_engine(FEATURE_ON, threads=1, endgame=False)
            self.assertFalse(em.ensure_search_tablebase(engine))
            self.assertEqual(engine.search_tablebase_status, "disabled")
            self.assertIsNone(engine.native_endgame_tablebase)
        with self.subTest("the endgame library is missing"):
            engine = self.make_engine(FEATURE_ON, threads=1, endgame_library=GUI / "missing.dll")
            with quiet() as notice:
                self.assertFalse(em.ensure_search_tablebase(engine))
                self.assertFalse(em.ensure_search_tablebase(engine))
            self.assertEqual(notice.getvalue().count("search tablebase disabled"), 1)  # not retried
            self.assertEqual(engine.search_tablebase_status, "failed")
            self.assertIn("missing.dll", engine.search_tablebase_reason)
            self.assertIn(engine.search(state, DEPTH).move, legal_moves(state))
            provenance = em.engine_search_provenance(engine)
            self.assertFalse(provenance["search_tablebase_attached"])
            self.assertIn("missing.dll", provenance["search_tablebase_reason"])
            self.assertIsNone(provenance["native_error"])  # play goes on; not an NNUE failure

    def test_probe_errors_drop_the_tablebase(self) -> None:
        engine = self.make_engine(FEATURE_ON, threads=1)
        self.assertTrue(em.ensure_search_tablebase(engine))
        with patch.object(engine.native_search, "tablebase_counters", return_value=(9, 0, 2)), quiet():
            self.assertFalse(em.ensure_search_tablebase(engine))
        self.assertIsNone(engine.search_tablebase_target)
        self.assertEqual(engine.search_tablebase_status, "failed")
        self.assertIn("2 tablebase probe errors", engine.search_tablebase_reason)
        self.assertFalse(em.ensure_search_tablebase(engine))  # stays off for this search object
        self.search(engine, EIGHT_PIECES)

    def test_endgame_search_shares_the_one_owner(self) -> None:
        engine = self.make_engine(FEATURE_ON, threads=1)
        self.assertTrue(em.ensure_search_tablebase(engine))
        owner = engine.native_endgame_tablebase
        self.assertTrue(em.ensure_native_endgame_ready(engine))
        self.assertIs(engine.native_endgame_tablebase, owner)
        self.assertIsNotNone(engine.native_endgame_search)

    def test_close_detaches_before_anything_is_released(self) -> None:
        engine = self.make_engine(FEATURE_ON, threads=2)
        self.assertTrue(em.ensure_search_tablebase(engine))
        owner, search = engine.native_endgame_tablebase, engine.native_search
        events = []
        with recording(search, "detach_tablebase", events, "detach"), \
                recording(search, "close", events, "search.close"), \
                recording(owner, "close", events, "owner.close"):
            em._close_engine_resources(engine)
        self.assertEqual(events[0], "detach")  # before the owner or the search is closed
        self.assertCountEqual(events[1:3], ["search.close", "owner.close"])
        self.assertIsNone(engine.search_tablebase_target)
        self.assertEqual(search._tablebase_release, None)


@unittest.skipUnless(all(path.is_file() for path in REQUIRED) and os.name == "nt",
                     "candidate DLLs, model, endgame DLL and TB4-6 files required")
class GlobalEngineTablebaseTests(unittest.TestCase):
    """The same through get_default_engine, which owns Threads/Hash changes."""

    def setUp(self) -> None:
        em.close_global_engine()
        self.addCleanup(em.close_global_engine)
        for name, value in (("GUI_NATIVE_LIBRARY_OVERRIDE", FEATURE_ON), ("GUI_NNUE_MODEL_OVERRIDE", MODEL),
                            ("GUI_NATIVE_ENDGAME_ENABLED_OVERRIDE", True),
                            ("GUI_NATIVE_ENDGAME_LIBRARY_OVERRIDE", ENDGAME)):
            patcher = patch.object(em, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_threads_and_hash_changes_reattach_and_old_search_detaches_first(self) -> None:
        state = parse_position(EIGHT_PIECES)
        with em.ENGINE_SEARCH_LOCK:
            engine = em.get_default_engine(threads=1, hash_mb=16)
            em.start_native_tablebase_warmup().join(5)
            self.assertTrue(em.ensure_native_tablebase_ready(engine))
            first = engine.native_search
            self.assertIsInstance(first, NativeSearch)
            self.assertIs(engine.search_tablebase_target, first)
            owner = engine.native_endgame_tablebase
            for threads, hash_mb, kind in ((4, 16, NativeLazySmpSearch), (4, 32, NativeLazySmpSearch),
                                           (1, 32, NativeSearch)):
                previous = engine.native_search
                events = []
                with recording(previous, "detach_tablebase", events, "detach"), \
                        recording(previous, "close", events, "close"):
                    self.assertIs(em.get_default_engine(threads=threads, hash_mb=hash_mb), engine)
                self.assertEqual(events[:2], ["detach", "close"])
                self.assertIsInstance(engine.native_search, kind)
                self.assertIsNot(engine.native_search, previous)
                # Not attached yet: the new search has not been prepared.
                self.assertFalse(em.search_tablebase_provenance(engine)["search_tablebase_attached"])
                self.assertIsNone(em.prepare_root_search(engine, state))
                self.assertIs(engine.search_tablebase_target, engine.native_search)
                self.assertIs(engine.native_endgame_tablebase, owner)  # one owner for the whole run
                result = engine.search(state, limits=DEPTH)
                self.assertIn(result.move, legal_moves(state))
                self.assertGreater(em.engine_search_provenance(engine)["search_tablebase_probes"], 0)
            self.assertEqual(em.GLOBAL_ENGINE_CONFIG[0], 1)
        with em.ENGINE_SEARCH_LOCK:
            search = engine.native_search
        em.close_global_engine()
        self.assertIsNone(em.GLOBAL_ENGINE)
        self.assertEqual(search._tablebase_release, None)
        with self.assertRaises(RuntimeError):
            search.tablebase_counters()  # closed

    def test_changing_the_endgame_setting_detaches_before_the_owner_closes(self) -> None:
        with em.ENGINE_SEARCH_LOCK:
            engine = em.get_default_engine(threads=1, hash_mb=16)
            em.start_native_tablebase_warmup().join(5)
            self.assertTrue(em.ensure_native_tablebase_ready(engine))
            owner = engine.native_endgame_tablebase
            events = []
            search = engine.native_search
            with recording(search, "detach_tablebase", events, "detach"), \
                    recording(owner, "close", events, "owner.close"):
                em.get_default_engine(threads=1, hash_mb=16, native_endgame=False)
            self.assertEqual(events, ["detach", "owner.close"])
            self.assertIsNone(engine.native_endgame_tablebase)
            self.assertIsNone(engine.search_tablebase_target)
            self.assertEqual(search.tablebase_counters()[2], 0)
            # The next call attaches again, with a new owner.
            self.assertTrue(em.ensure_search_tablebase(engine))
            self.assertIsNot(engine.native_endgame_tablebase, owner)
            self.assertIs(engine.search_tablebase_target, search)


if __name__ == "__main__":
    unittest.main()
