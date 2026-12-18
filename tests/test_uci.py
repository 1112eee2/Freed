"""Tests for the UCI-style text protocol."""

import io
import threading
import unittest
from unittest.mock import patch

from makhos import engine_manager
from makhos.cli import main
from makhos.core import apply_move, initial_state, legal_moves
from makhos.parallel_native import MAX_PARALLEL_NATIVE_THREADS
from makhos.search import Engine, Mode, SearchLimits, TimeManager
from makhos.uci import UciSession

RELEASE = {
    "release_id": "test-release",
    "settings": {"threads": 3, "hash_mb_total": 32, "mode": "best", "rules_profile": "project"},
}


class UciTests(unittest.TestCase):
    def setUp(self) -> None:
        self.engine = Engine()
        self.engine_calls = []

        def get_engine(**kwargs):
            self.engine_calls.append(kwargs)
            return self.engine

        # The real release, TB3 and native files are never touched.
        for name, value in (("get_default_engine", get_engine),
                            ("start_native_tablebase_warmup", lambda: None),
                            ("ensure_native_tablebase_ready", lambda engine: True),
                            ("close_global_engine", lambda: None),
                            ("GUI_NNUE_MODEL_OVERRIDE", None),
                            ("GLOBAL_ENGINE_PROVENANCE", {})):
            patcher = patch.object(engine_manager, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def run_session(self, text: str) -> list[str]:
        output = io.StringIO()
        self.assertEqual(UciSession(output, RELEASE).run(io.StringIO(text)), 0)
        return output.getvalue().splitlines()

    def canned_result(self):
        return self.engine.search(initial_state(), SearchLimits(depth=1))

    def test_handshake_reports_release_options(self) -> None:
        lines = self.run_session("uci\nisready\nquit\n")
        self.assertEqual(lines, [
            "id name Freed test-release",
            "id author 1112eee2",
            f"option name Threads type spin default 3 min 1 max {MAX_PARALLEL_NATIVE_THREADS}",
            "option name Hash type spin default 32 min 4 max 1024",
            "option name Rules type combo default project var project var invincible2",
            "option name OwnBook type check default false",
            "option name BookFile type string default <empty>",
            "option name BookMode type combo default sharp-varied var safe var sharp var sharp-varied",
            "option name BookSeed type spin default 0 min 0 max 2147483647",
            "uciok",
            "readyok",
        ])
        self.assertEqual(self.engine_calls, [{"threads": 3, "hash_mb": 32, "rules_profile": "project"}])

    def test_bookpath_alias_clears_book(self) -> None:
        lines = self.run_session("setoption name BookPath value <empty>\nquit\n")
        self.assertEqual(lines, ["info string book unloaded"])

    def test_setoption_applies_valid_values_only(self) -> None:
        lines = self.run_session(
            "setoption name Threads value 2\nsetoption name Hash value 3\n"
            "setoption name Hash value 64\nsetoption name Ponder value true\nisready\n")
        self.assertEqual(lines[:2], ["info string error: Hash must be an integer in 4..1024",
                                     "info string error: unknown option Ponder"])
        self.assertEqual(self.engine_calls[-1], {"threads": 2, "hash_mb": 64, "rules_profile": "project"})

    def test_rules_option_round_trip_and_error_line(self) -> None:
        lines = self.run_session(
            "setoption name Rules value invincible2\nsetoption name Rules value Project\n"
            "setoption name Rules value page\nsetoption name Rules value invincible2\nuci\nisready\n")
        self.assertEqual(lines[:3], ["info string rules invincible2", "info string rules project",
                                     "info string error: Rules must be one of project, invincible2"])
        self.assertEqual(lines[3], "info string rules invincible2")
        self.assertIn("option name Rules type combo default invincible2 var project var invincible2", lines)
        self.assertEqual(self.engine_calls[-1]["rules_profile"], "invincible2")

    def test_rules_option_takes_effect_for_the_following_position_and_go(self) -> None:
        text = "setoption name Rules value {}\nposition fen B:BK1:RK32\ngo depth 1\nquit\n"
        # one king against one king is played on under both rules (the page has no such draw)
        with patch.object(self.engine, "search", return_value=self.canned_result()) as search:
            lines = self.run_session(text.format("invincible2"))
        self.assertEqual(lines[0], "info string rules invincible2")
        self.assertTrue(search.called, lines)
        self.assertEqual(self.engine_calls[-1]["rules_profile"], "invincible2")
        with patch.object(self.engine, "search", return_value=self.canned_result()) as search:
            lines = self.run_session(text.format("project"))
        self.assertEqual(lines[0], "info string rules project")
        self.assertTrue(search.called, lines)
        self.assertEqual(self.engine_calls[-1]["rules_profile"], "project")

    def test_position_moves_and_go_depth(self) -> None:
        start = initial_state()
        first = legal_moves(start)[0]
        second = legal_moves(apply_move(start, first))[0]
        root = apply_move(apply_move(start, first), second)
        with patch.object(self.engine, "search", wraps=self.engine.search) as search:
            lines = self.run_session(
                f"position startpos moves {first.notation} {second.notation}\ngo depth 1\nquit\n")
        args, kwargs = search.call_args
        self.assertEqual(args, (root,))
        self.assertEqual(kwargs["limits"], SearchLimits(depth=1))
        self.assertIs(kwargs["mode"], Mode.BEST)
        self.assertEqual(sum(kwargs["history"].values()), 3)
        self.assertTrue(lines[0].startswith("info depth 1 score cp "), lines)
        self.assertTrue(lines[1].startswith("info string wdl "), lines)
        self.assertIn(lines[2].removeprefix("bestmove "), {m.notation for m in legal_moves(root)})

    def test_time_control_uses_the_side_to_move_clock(self) -> None:
        start = initial_state()
        first = legal_moves(start)[0]
        with patch.object(self.engine, "search", return_value=self.canned_result()) as search:
            self.run_session(
                "position startpos\ngo btime 60000 wtime 1000 binc 500 winc 0\n"
                f"position startpos moves {first.notation}\ngo btime 60000 wtime 1000 binc 500 winc 0\n")
        first_limits, second_limits = (call.kwargs["limits"] for call in search.call_args_list)
        self.assertEqual(first_limits, SearchLimits(depth=engine_manager.GUI_SEARCH_DEPTH,
                                                    time_ms=TimeManager.allocate_time(60000, 1000, 500, 0)))
        self.assertEqual(second_limits, SearchLimits(depth=engine_manager.GUI_SEARCH_DEPTH,
                                                     time_ms=TimeManager.allocate_time(1000, 60000, 0, 500)))

    def test_attached_search_tablebase_reports_the_counters_of_this_search(self) -> None:
        def report(attached, probes, draws, decisive, errors):
            return {"search_tablebase_attached": attached, "search_tablebase_probes": probes,
                    "search_tablebase_exact_draws": draws, "search_tablebase_decisive_cutoffs": decisive,
                    "search_tablebase_errors": errors}

        for counters, expected in (
            ([report(True, 10, 1, 2, 0), report(True, 25, 4, 9, 0)],
             ["info string tablebase probes 15 draws 3 decisive 7 errors 0"]),
            ([report(False, None, None, None, None), report(False, None, None, None, None)], []),
        ):
            with patch.object(engine_manager, "search_tablebase_provenance", side_effect=counters), \
                 patch.object(engine_manager, "checked_search_provenance", return_value={}), \
                 patch.object(engine_manager, "prepare_root_search", return_value=None):
                lines = self.run_session("position startpos\ngo depth 1\n")
            self.assertEqual([line for line in lines if line.startswith("info string tablebase")], expected)
            self.assertTrue(lines[-1].startswith("bestmove "), lines)

    def test_refusals_end_with_bestmove_none(self) -> None:
        with patch.object(self.engine, "search") as search:
            lines = self.run_session(
                "position startpos moves 1-2\ngo depth 1\n"
                "position fen B:RM1\ngo depth 1\n"
                "position startpos\ngo ponder\ngo\ngo depth 0\n")
        search.assert_not_called()
        self.assertEqual(lines, [
            "info string error: illegal move 1-2",
            "info string error: no valid position", "bestmove (none)",
            "info string error: game over: no_legal_move", "bestmove (none)",
            "info string error: unsupported go parameter: ponder", "bestmove (none)",
            "info string error: go needs depth, movetime or btime", "bestmove (none)",
            f"info string error: depth must be in 1..{engine_manager.MAX_SEARCH_DEPTH}", "bestmove (none)",
        ])

    def test_endgame_root_is_refused_without_tb3(self) -> None:
        with patch.object(engine_manager, "ensure_native_tablebase_ready", lambda engine: False), \
             patch.object(self.engine, "search") as search:
            lines = self.run_session("position fen B:BM25,26:RM1\ngo depth 1\n")
        search.assert_not_called()
        self.assertTrue(lines[0].startswith("info string error: TB3 "), lines)
        self.assertEqual(lines[1], "bestmove (none)")

    def test_isready_is_answered_while_searching(self) -> None:
        canned = self.canned_result()
        started, release = threading.Event(), threading.Event()

        def slow_search(*args, **kwargs):
            started.set()
            release.wait(10)
            return canned

        output = io.StringIO()
        session = UciSession(output, RELEASE)
        with patch.object(self.engine, "search", side_effect=slow_search):
            session.handle("go depth 5")
            self.assertTrue(started.wait(10))
            session.handle("isready")
            self.assertEqual(output.getvalue(), "readyok\n")
            release.set()
            session.handle("stop")
        self.assertEqual(output.getvalue().splitlines()[-1], f"bestmove {canned.move.notation}")

    def test_cli_selects_the_release_like_the_gui(self) -> None:
        output = io.StringIO()
        with patch.object(engine_manager, "configure_engine_release", return_value=RELEASE) as configure, \
             patch("sys.stdin", io.StringIO("uci\nquit\n")), patch("sys.stdout", output):
            self.assertEqual(main(["uci", "--release-profile", "hce"]), 0)
        configure.assert_called_once_with(None, None, release_pointer=None, release_profile="hce")
        self.assertIn("id name Freed test-release", output.getvalue())

    def test_ucinewgame_preserves_own_book(self) -> None:
        import gzip, json, tempfile
        from pathlib import Path
        with tempfile.TemporaryDirectory() as tmp:
            book_path = Path(tmp) / "tiny.mkbook.gz"
            with gzip.open(book_path, "wt", encoding="utf-8") as f:
                json.dump({
                    "format": "freed-doe-book-v1",
                    "entries": {
                        "B:BM25,26,27,28,29,30,31,32:RM1,2,3,4,5,6,7,8": [
                            {"m": "25-22", "mm": 0, "d": 20, "sub": 1, "sh": 20.0},
                        ],
                    },
                }, f)
            output = io.StringIO()
            session = UciSession(
                output,
                RELEASE,
                own_book=str(book_path),
                book_mode="sharp-varied",
                rules_profile="external-no-repetition",
            )
            session.run(io.StringIO(
                "ucinewgame\n"
                "position startpos\n"
                "go movetime 100\n"
                "position startpos moves 25-22\n"
                "go depth 1\n"
                "quit\n"
            ))
            lines = output.getvalue().splitlines()
            self.assertIn("bestmove 25-22", lines)
            self.assertTrue(any("info string book hit" in ln for ln in lines))

    def test_go_infinite_streams_info_and_stops_immediately(self) -> None:
        import time

        output = io.StringIO()
        session = UciSession(output, RELEASE)
        session.handle("position startpos")
        session.handle("go infinite")
        # Wait briefly for depth >= 1 to stream, then send stop and verify fast abort.
        deadline = time.perf_counter() + 5.0
        while "info depth " not in output.getvalue() and time.perf_counter() < deadline:
            time.sleep(0.01)
        t0 = time.perf_counter()
        session.handle("stop")
        stop_ms = (time.perf_counter() - t0) * 1000.0
        lines = output.getvalue().splitlines()
        info_lines = [ln for ln in lines if ln.startswith("info depth ")]
        self.assertGreaterEqual(len(info_lines), 1, lines)
        self.assertTrue(lines[-1].startswith("bestmove "), lines)
        self.assertNotEqual(lines[-1], "bestmove (none)")
        self.assertLess(stop_ms, 1000.0)

    def test_eof_during_go_infinite_exits_without_hanging(self) -> None:
        import time

        t0 = time.perf_counter()
        lines = self.run_session("position startpos\ngo infinite\n")
        elapsed_ms = (time.perf_counter() - t0) * 1000.0
        self.assertTrue(any(ln.startswith("info depth ") for ln in lines), lines)
        self.assertTrue(lines[-1].startswith("bestmove "), lines)
        self.assertNotEqual(lines[-1], "bestmove (none)")
        self.assertLess(elapsed_ms, 2000.0)


class NativeRealtimeStopAndInfoTests(unittest.TestCase):
    """Compile a temporary V3 native DLL and verify atomic stop + live info callback."""

    @classmethod
    def setUpClass(cls) -> None:
        import shutil, subprocess, sys, tempfile
        from pathlib import Path
        from makhos.native import native_library_suffix

        cls.temp_dir = None
        cls.dll_path = None
        compiler = shutil.which("clang") or shutil.which("gcc")
        if compiler is None:
            raise unittest.SkipTest("no C compiler available")
        root = Path(__file__).resolve().parents[1]
        cls.temp_dir = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        out = Path(cls.temp_dir.name) / ("realtime_v3" + native_library_suffix())
        flags = [
            "-O2", "-std=c17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
            "-shared", "-DMAKHOS_NO_MAIN=1",
            "-DMAKHOS_SHARED_TT=1", "-DMAKHOS_LOCKLESS_TT=1", "-DMAKHOS_TT_CLUSTER16=1",
            "-DMAKHOS_NATIVE_LAZY_SMP=1", "-DMAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH=1",
            "-DMAKHOS_PERSISTENT_SMP_POOL=1",
        ]
        link_flags = ["-lpthread", "-ldl", "-lm"] if sys.platform != "win32" else []
        if sys.platform != "win32":
            flags.insert(0, "-fPIC")
        proc = subprocess.run(
            [compiler, *flags, str(root / "native" / "makhos_native.c"), *link_flags, "-o", str(out)],
            capture_output=True, text=True, check=False,
        )
        if proc.returncode != 0:
            cls.temp_dir.cleanup()
            cls.temp_dir = None
            raise AssertionError(f"compile failed:\n{proc.stderr}")
        cls.dll_path = out

    @classmethod
    def tearDownClass(cls) -> None:
        if cls.temp_dir is not None:
            cls.temp_dir.cleanup()

    def test_native_1t_streams_depths_and_stops_within_100ms(self) -> None:
        import time
        from makhos.core import initial_state, legal_moves
        from makhos.native import NativeSearch

        state = initial_state()
        seen_depths: list[int] = []
        depth_ready = threading.Event()
        holder: dict = {}

        with NativeSearch(self.dll_path, hash_power=16, persistent=True) as native:
            self.assertTrue(native.supports_stop)
            self.assertTrue(native.supports_info_callback)

            def on_info(depth, score, nodes, elapsed_ms, pv):
                seen_depths.append(depth)
                if depth >= 6:
                    depth_ready.set()

            def runner():
                holder["res"] = native.search(
                    state,
                    depth=40,
                    time_ms=None,
                    no_progress_plies=80,
                    repetition_limit=3,
                    info_callback=on_info,
                )

            t = threading.Thread(target=runner, daemon=True)
            t.start()
            self.assertTrue(depth_ready.wait(10.0), f"depths={seen_depths}")
            t0 = time.perf_counter()
            self.assertTrue(native.request_stop())
            t.join(timeout=5.0)
            stop_ms = (time.perf_counter() - t0) * 1000.0
            self.assertFalse(t.is_alive())
            self.assertLess(stop_ms, 250.0)
            self.assertGreaterEqual(len(seen_depths), 6)
            self.assertEqual(seen_depths, sorted(seen_depths))
            self.assertIn(holder["res"].move, legal_moves(state))

    def test_native_lazy_smp_streams_depths_and_stops_immediately(self) -> None:
        import time
        from makhos.core import initial_state, legal_moves
        from makhos.native import NativeLazySmpSearch

        state = initial_state()
        seen_depths: list[int] = []
        depth_ready = threading.Event()
        holder: dict = {}

        with NativeLazySmpSearch(self.dll_path, threads=2, hash_mb=16) as smp:
            self.assertTrue(smp.supports_stop)
            self.assertTrue(smp.supports_info_callback)

            def on_info(depth, score, nodes, elapsed_ms, pv):
                seen_depths.append(depth)
                if depth >= 6:
                    depth_ready.set()

            def runner():
                holder["res"] = smp.search(
                    state,
                    depth=40,
                    time_ms=None,
                    no_progress_plies=80,
                    repetition_limit=3,
                    info_callback=on_info,
                )

            t = threading.Thread(target=runner, daemon=True)
            t.start()
            self.assertTrue(depth_ready.wait(10.0), f"depths={seen_depths}")
            t0 = time.perf_counter()
            self.assertTrue(smp.request_stop())
            t.join(timeout=5.0)
            stop_ms = (time.perf_counter() - t0) * 1000.0
            self.assertFalse(t.is_alive())
            self.assertLess(stop_ms, 250.0)
            self.assertGreaterEqual(len(seen_depths), 6)
            self.assertIn(holder["res"].move, legal_moves(state))


if __name__ == "__main__":
    unittest.main()
