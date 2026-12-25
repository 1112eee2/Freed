"""End-to-end tests for the pure C17 standalone Freed V3.0.0 UCI binary."""

from __future__ import annotations

import gzip
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
EXPECTED_RULESET_SHA256 = "77528ADDC0E08B17217346C511C7C4084BAD4AF48789955C3EC85EF76A64871F"
EXPECTED_HCE_CFG = "v3.0.0-hce-c3c6d-nv2-smpv3-lmr75_223-nmp5-rfp130-notune"
EXPECTED_NNUE_CFG = "v3.0.0-mknnue9-b8-ft384-h32-s285-sp4-c3c6d-nv2-smpv3-lmr75_223-nmp5-rfp130-notune"


def _find_compiler() -> str:
    compiler = shutil.which("clang") or shutil.which("gcc")
    if compiler is None and sys.platform == "win32":
        llvm = Path(r"C:\Program Files\LLVM\bin\clang.exe")
        if llvm.is_file():
            compiler = str(llvm)
    if compiler is None:
        raise unittest.SkipTest("no C compiler available")
    return compiler


def _build_standalone(out_dir: Path, nnue: bool = False, pin_header: Path | None = None) -> Path:
    compiler = _find_compiler()
    is_arm64 = platform.machine().lower() in ("arm64", "aarch64")
    exe = out_dir / ("freed.exe" if sys.platform == "win32" else "freed")
    arch_flag = "-march=armv8-a" if is_arm64 else "-march=x86-64"
    tier_id = 10 if is_arm64 else 0
    tier_name = "arm64-neon" if is_arm64 else "x86-64"
    tier_sym = "freed_tier_ops_arm64_neon" if is_arm64 else "freed_tier_ops_x86_64"
    has_def = "-DFREED_HAS_TIER_ARM64_NEON=1" if is_arm64 else "-DFREED_HAS_TIER_X86_64=1"

    common = [
        "-O2", arch_flag, "-fno-math-errno", "-std=c17", "-Wall", "-Wextra", "-Werror",
        "-Wno-unused-function", f"-I{ROOT / 'native'}",
    ]
    tier_flags = [
        f"-DMAKHOS_NNUE_SEARCH_CANDIDATE={1 if nnue else 0}",
        f"-DMAKHOS_ISA_TIER={tier_id}",
        "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1",
        "-DMAKHOS_USE_PEXT=0",
        f"-DFREED_TIER_ID={tier_id}",
        f"-DFREED_TIER_NAME={tier_name}",
        f"-DFREED_TIER_ENTRY={tier_sym}",
    ]
    if pin_header is not None:
        tier_flags.extend(["-include", str(pin_header)])

    tier_obj = out_dir / f"tier_{tier_name}.o"
    r1 = subprocess.run(
        [compiler, *common, *tier_flags, "-c", str(ROOT / "native/freed_tier_tu.c"), "-o", str(tier_obj)],
        capture_output=True, text=True, check=False,
    )
    if r1.returncode != 0:
        raise AssertionError(f"tier compile failed:\n{r1.stderr}")
    link_flags = [] if sys.platform == "win32" else ["-lpthread", "-lm"]
    r2 = subprocess.run(
        [
            compiler, *common, has_def,
            str(tier_obj),
            str(ROOT / "native/freed_inflate.c"),
            str(ROOT / "native/freed_book.c"),
            str(ROOT / "native/freed_uci.c"),
            str(ROOT / "native/freed_main.c"),
            *link_flags, "-o", str(exe),
        ],
        capture_output=True, text=True, check=False,
    )
    if r2.returncode != 0:
        raise AssertionError(f"standalone link failed:\n{r2.stderr}")
    return exe


class FreedStandaloneTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls._tmp = None
        env_bin = os.environ.get("FREED_STANDALONE_BIN")
        env_model = os.environ.get("FREED_TEST_MODEL")
        cls.model_path: Path | None = Path(env_model).resolve() if env_model and Path(env_model).is_file() else None
        if env_bin and Path(env_bin).is_file():
            cls.exe = Path(env_bin).resolve()
        else:
            cls._tmp = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
            cls.exe = _build_standalone(Path(cls._tmp.name), nnue=False)

    @classmethod
    def tearDownClass(cls) -> None:
        if cls._tmp is not None:
            cls._tmp.cleanup()

    def _base_args(self) -> list[str]:
        if self.model_path is not None:
            return ["--nnue-model", str(self.model_path)]
        return []

    def _run_uci(
        self,
        commands: str,
        extra_args: list[str] | None = None,
        timeout: float = 20.0,
        cwd: Path | None = None,
    ) -> list[str]:
        args = self._base_args() if extra_args is None else extra_args
        proc = subprocess.run(
            [str(self.exe), *args],
            input=commands,
            text=True,
            capture_output=True,
            cwd=str(cwd) if cwd else None,
            timeout=timeout,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        return proc.stdout.splitlines()

    def test_ruleset_sha256_intact(self) -> None:
        got = hashlib.sha256((ROOT / "RULESET.json").read_bytes()).hexdigest().upper()
        self.assertEqual(got, EXPECTED_RULESET_SHA256)

    def test_version_fingerprint_perft_and_bench(self) -> None:
        ver = subprocess.run([str(self.exe), "--version"], text=True, capture_output=True, check=True)
        self.assertIn("Freed 3.0.0 |", ver.stdout)
        if "nnue=yes" in ver.stdout:
            self.assertIn(f"cfg={EXPECTED_NNUE_CFG}", ver.stdout)
        else:
            self.assertIn(f"cfg={EXPECTED_HCE_CFG}", ver.stdout)

        bad_isa = subprocess.run([str(self.exe), "--isa", "not-a-real-tier", "--version"], text=True, capture_output=True, check=False)
        self.assertEqual(bad_isa.returncode, 2)

        perft = subprocess.run([str(self.exe), "perft", "8"], text=True, capture_output=True, check=True)
        self.assertIn("depth 8: 14533014", perft.stdout.splitlines())
        bench = subprocess.run([str(self.exe), *self._base_args(), "bench", "8"], text=True, capture_output=True, check=True)
        self.assertIn("Nodes searched", bench.stdout)
        self.assertIn("Nodes/second", bench.stdout)
        nps_line = next(ln for ln in bench.stdout.splitlines() if ln.startswith("Nodes/second"))
        self.assertGreater(int(nps_line.split(":")[1].strip()), 0)

        if "nnue=yes" in ver.stdout and not (self.exe.parent / "model.mknnue").is_file():
            with tempfile.TemporaryDirectory() as empty_dir:
                no_net = subprocess.run(
                    [str(self.exe), "bench", "4"],
                    text=True,
                    capture_output=True,
                    cwd=empty_dir,
                    check=False,
                )
            self.assertEqual(no_net.returncode, 2)
            self.assertIn("NNUE model not loaded", no_net.stderr)
            self.assertIn("--nnue-model", no_net.stderr)

    def test_uci_handshake_and_options(self) -> None:
        lines = self._run_uci(
            "uci\n"
            "setoption name Threads value 2\n"
            "setoption name Hash value 3\n"
            "setoption name Hash value 32\n"
            "setoption name Rules value invincible2\n"
            "setoption name Rules value bogus\n"
            "setoption name Ponder value true\n"
            "isready\n"
            "quit\n"
        )
        self.assertTrue(lines[0].startswith("id name Freed 3.0.0 "))
        self.assertIn("id author 1112eee2", lines)
        self.assertIn("uciok", lines)
        self.assertIn("info string error: Hash must be an integer in 4..1024", lines)
        self.assertIn("info string rules invincible2", lines)
        self.assertIn("info string error: Rules must be one of project, invincible2", lines)
        self.assertIn("info string error: unknown option Ponder", lines)
        self.assertEqual(lines[-1], "readyok")

    def test_refusals_and_invalid_positions(self) -> None:
        lines = self._run_uci(
            "position startpos moves 1-2\n"
            "go depth 1\n"
            "position fen B:RM1\n"
            "go depth 1\n"
            "position startpos\n"
            "go ponder\n"
            "go\n"
            "go depth 0\n"
            "go movetime 0\n"
            "go nodes 0\n"
            "quit\n"
        )
        self.assertEqual(lines, [
            "info string error: illegal move 1-2",
            "info string error: no valid position", "bestmove (none)",
            "info string error: game over: no_legal_move", "bestmove (none)",
            "info string error: unsupported go parameter: ponder", "bestmove (none)",
            "info string error: go needs depth, movetime, nodes or btime", "bestmove (none)",
            "info string error: depth must be in 1..94", "bestmove (none)",
            "info string error: movetime must be positive", "bestmove (none)",
            "info string error: nodes must be positive", "bestmove (none)",
        ])

    def test_dual_opening_book_plain_gzip_and_corrupt(self) -> None:
        book_data = {
            "format": "freed-doe-book-v1",
            "entries": {
                "B:BM25,26,27,28,29,30,31,32:RM1,2,3,4,5,6,7,8": [
                    {"m": "25-22", "mm": 0, "d": 20, "sub": 1, "sh": 5.0},
                    {"m": "26-23", "mm": 0, "d": 22, "sub": 1, "sh": 25.0},
                ],
            },
        }
        with tempfile.TemporaryDirectory() as tmp:
            plain = Path(tmp) / "tiny.mkbook"
            gz = Path(tmp) / "tiny.mkbook.gz"
            bad_gz = Path(tmp) / "bad.mkbook.gz"
            raw = json.dumps(book_data).encode("utf-8")
            plain.write_bytes(raw)
            gz.write_bytes(gzip.compress(raw))
            corrupt = bytearray(gzip.compress(raw))
            corrupt[-1] ^= 0xFF
            bad_gz.write_bytes(bytes(corrupt))

            lines = self._run_uci(
                f"setoption name OwnBook value true\n"
                f"setoption name BookFile value {plain}\n"
                f"setoption name BookMode value sharp\n"
                f"ucinewgame\n"
                f"position startpos\n"
                f"go movetime 100\n"
                f"quit\n"
            )
            self.assertIn("info string book loaded 1 positions from " + str(plain), lines)
            self.assertIn("info string book hit mode sharp sharp 25.0 candidates 2", lines)
            self.assertIn("bestmove 26-23", lines)

            lines_gz = self._run_uci(
                f"setoption name OwnBook value true\n"
                f"setoption name BookPath value {gz}\n"
                f"setoption name BookMode value safe\n"
                f"position startpos\n"
                f"go depth 1\n"
                f"setoption name BookPath value <empty>\n"
                f"quit\n"
            )
            self.assertIn("info string book loaded 1 positions from " + str(gz), lines_gz)
            self.assertIn("bestmove 26-23", lines_gz)
            self.assertIn("info string book unloaded", lines_gz)

            lines_bad = self._run_uci(f"setoption name BookFile value {bad_gz}\nquit\n")
            self.assertTrue(any("BookFile load failed" in ln for ln in lines_bad), lines_bad)

    def test_go_nodes_smp_and_time_controls(self) -> None:
        lines = self._run_uci(
            "setoption name Threads value 2\n"
            "setoption name Hash value 16\n"
            "position startpos\n"
            "go nodes 10000\n"
            "position startpos\n"
            "go btime 2000 wtime 2000 binc 50 winc 50\n"
            "ucinewgame\n"
            "quit\n"
        )
        bestmoves = [ln for ln in lines if ln.startswith("bestmove ")]
        self.assertEqual(len(bestmoves), 2, lines)
        self.assertNotIn("bestmove (none)", bestmoves)

    def test_skip_tb_verify_flag_and_forced_move_bypass(self) -> None:
        ver = self._run_uci("uci\nisready\nquit\n", extra_args=[*self._base_args(), "--skip-tb-verify"])
        self.assertIn("uciok", ver)
        self.assertEqual(ver[-1], "readyok")

        forced_fen = "B:BM22:RM18,1"
        timed = self._run_uci(
            f"position fen {forced_fen}\n"
            f"go btime 5000 wtime 5000 binc 50 winc 50\n"
            f"ucinewgame\n"
            f"quit\n"
        )
        self.assertTrue(
            any(ln.startswith("info depth 1 score cp 0 nodes 1 nps 0 time 0 pv 22x15") for ln in timed),
            timed,
        )
        self.assertIn("bestmove 22x15", timed)

        by_depth = self._run_uci(
            f"position fen {forced_fen}\n"
            f"go depth 4\n"
            f"ucinewgame\n"
            f"quit\n"
        )
        self.assertTrue(any(ln.startswith("info string wdl ") for ln in by_depth), by_depth)
        self.assertIn("bestmove 22x15", by_depth)

    def test_go_infinite_isready_stop_and_eof(self) -> None:
        proc = subprocess.Popen(
            [str(self.exe), *self._base_args()],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        assert proc.stdin is not None and proc.stdout is not None
        try:
            proc.stdin.write("position startpos\ngo infinite\n")
            proc.stdin.flush()
            seen = []
            deadline = time.monotonic() + 5.0
            while time.monotonic() < deadline:
                ln = proc.stdout.readline().strip()
                seen.append(ln)
                if ln.startswith("info depth "):
                    break
            self.assertTrue(any(ln.startswith("info depth ") for ln in seen), seen)
            proc.stdin.write("isready\n")
            proc.stdin.flush()
            got_ready = False
            while time.monotonic() < deadline:
                ln = proc.stdout.readline().strip()
                seen.append(ln)
                if ln == "readyok":
                    got_ready = True
                    break
            self.assertTrue(got_ready, seen)
            t0 = time.monotonic()
            proc.stdin.write("stop\nquit\n")
            proc.stdin.flush()
            rest = proc.stdout.read().splitlines()
            stop_ms = (time.monotonic() - t0) * 1000.0
            proc.wait(timeout=5.0)
            self.assertEqual(proc.returncode, 0)
            self.assertTrue(any(ln.startswith("bestmove ") and ln != "bestmove (none)" for ln in rest), rest)
            self.assertLess(stop_ms, 2000.0)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5.0)
            for stream in (proc.stdin, proc.stdout, proc.stderr):
                if stream is not None:
                    stream.close()

        t0 = time.monotonic()
        eof_lines = self._run_uci("position startpos\ngo infinite\n", timeout=5.0)
        self.assertLess((time.monotonic() - t0) * 1000.0, 2000.0)
        self.assertTrue(any(ln.startswith("info depth ") for ln in eof_lines), eof_lines)
        self.assertTrue(eof_lines[-1].startswith("bestmove ") and eof_lines[-1] != "bestmove (none)", eof_lines)


if __name__ == "__main__":
    unittest.main()
