"""Pure-Python unit tests for Thai Makhos PDN/PGN codec, companion saving,
Gauntlet conversion, and Web GUI PGN export/parse/replay endpoints.
"""

from __future__ import annotations

from http.client import HTTPConnection
import json
from pathlib import Path
import tempfile
import threading
import unittest
from unittest.mock import patch

from makhos.core import (
    BLACK,
    BLACK_KING,
    BLACK_MAN,
    DEFAULT_RULES,
    RED,
    RED_KING,
    RED_MAN,
    apply_move,
    format_position,
    initial_state,
    legal_moves,
    parse_position,
    state_from_pieces,
)
from makhos.game_analysis import parse_game_record, replay_game
from makhos.game_records import export_game_pdn, save_game_record
from makhos.pdn import (
    PdnError,
    PdnGame,
    PdnMove,
    format_move_annotation,
    format_pdn_game,
    format_pdn_match,
    game_record_to_pdn,
    game_record_to_pdn_game,
    gauntlet_dir_to_pdn,
    parse_move_annotation,
    parse_pdn_fen,
    parse_pdn_game,
    parse_pdn_games,
    pdn_game_to_record,
    summarize_pdn_match,
)
from makhos.server import EngineRequestHandler, MakhosHTTPServer


def _make_record(
    position: str = "B:BM25,26,27,28,29,30,31,32:RM1,2,3,4,5,6,7,8",
    moves: tuple[str, ...] = ("25-22", "6-10", "22-18", "10-14"),
    clock: int = 0,
    source: str = "user",
    winner: str | None = "black",
    rules_profile: str = "project",
) -> dict:
    state = parse_position(position, reversible_plies=clock)
    record: dict = {
        "format": "thai-makhos-game-v1",
        "start_position": position,
        "start_reversible_plies": clock,
        "moves": [],
        "position_history": [position],
        "engine": {
            "rules_profile": rules_profile,
            "think_time_seconds": 1.0,
            "threads": 4,
            "hash_mb": 128,
            "mode": "win",
            "game_mode": "human",
            "human_side": "black",
        },
        "result": {"source": source, "winner": winner},
    }
    for idx, notation in enumerate(moves, start=1):
        mv = next(m for m in legal_moves(state) if m.notation == notation)
        is_eng = state.turn == RED
        entry: dict = {
            "ply": idx,
            "player": "black" if state.turn == BLACK else "red",
            "notation": notation,
            "actor": "engine" if is_eng else "human",
        }
        if is_eng:
            entry["engine"] = {
                "score": 32,
                "depth": 20,
                "nodes": 123456,
                "elapsed_ms": 142,
                "wdl": "UNKNOWN",
                "release_id": "swarm-b9_td2_pgo_pool",
                "search_backend": "native-lazy-smp",
                "nnue_model_sha256": "deadbeef" * 8,
            }
        record["moves"].append(entry)
        state = apply_move(state, mv)
        record["position_history"].append(format_position(state))
    record["final_position"] = format_position(state)
    record["reversible_plies"] = state.reversible_plies
    return record


class PdnCodecTests(unittest.TestCase):
    def test_startpos_roundtrip_with_annotations(self) -> None:
        raw = """
[Event "Freed Showcase"]
[Site "Bangkok"]
[Date "2026.12.15"]
[Round "1.1"]
[Black "Freed"]
[White "MakHosFish-E2"]
[Result "1-0"]
[GameType "Thai Makhos"]
[RulesProfile "project"]
[TimeControl "300ms/move"]
[Termination "no_legal_move"]
[BlackEngine "Freed b9_td2 (1T, 128MB)"]
[WhiteEngine "MakHosFish-E2 (1T, 128MB)"]

1. 25-22 {eval:+32cp d24 142ms} 6-10 {cp:-15 d:18 n:88000 t:298ms}
2. 22-18 (22-17 10-14) 10-14! ; line comment ignored
1-0
"""
        game = parse_pdn_game(raw)
        self.assertEqual(game.event, "Freed Showcase")
        self.assertEqual(game.black, "Freed")
        self.assertEqual(game.white, "MakHosFish-E2")
        self.assertEqual(game.result, "1-0")
        self.assertEqual(len(game.moves), 4)
        self.assertEqual([m.notation for m in game.moves], ["25-22", "6-10", "22-18", "10-14"])
        self.assertEqual(game.moves[0].annotation, {"cp": 32, "depth": 24, "time_ms": 142})
        self.assertEqual(
            game.moves[1].annotation,
            {"cp": -15, "depth": 18, "nodes": 88000, "time_ms": 298},
        )

        exported = format_pdn_game(game)
        self.assertIn('[GameType "Thai Makhos"]', exported)
        self.assertIn('[BlackEngine "Freed b9_td2 (1T, 128MB)"]', exported)
        reparsed = parse_pdn_game(exported)
        self.assertEqual(format_position(reparsed.final), format_position(game.final))
        self.assertEqual([m.notation for m in reparsed.moves], [m.notation for m in game.moves])
        self.assertEqual(reparsed.moves[0].annotation, game.moves[0].annotation)

    def test_multi_capture_diamond_and_king_halt_validation(self) -> None:
        # 1. Multi-capture chain: Black man on (6,1)=25 jumps (5,2)=22 and (3,4)=15 -> (2,5)=11.
        st_multi = state_from_pieces(
            {(6, 1): BLACK_MAN, (5, 2): RED_MAN, (3, 4): RED_MAN, (0, 7): RED_MAN},
            BLACK,
        )
        pgn_full = f'[SetUp "1"]\n[FEN "{format_position(st_multi)}"]\n[Result "*"]\n\n1. 25x18x11 *\n'
        g_full = parse_pdn_game(pgn_full)
        self.assertEqual(g_full.moves[0].notation, "25x18x11")
        self.assertEqual(len(g_full.moves[0].move.captures), 2)

        # Unambiguous endpoint-only short capture ('25x11') is normalized to full chain '25x18x11'.
        pgn_short = f'[SetUp "1"]\n[FEN "{format_position(st_multi)}"]\n[Result "*"]\n\n1. 25x11 *\n'
        g_short = parse_pdn_game(pgn_short)
        self.assertEqual(g_short.moves[0].notation, "25x18x11")

        # 2. Ambiguous diamond capture (2 distinct 2-jump paths from 26 ending on 10):
        # Black man at (6,3)=26, Red men at (5,2)=22, (5,4)=23, (3,2)=14, (3,4)=15 -> 26x17x10 or 26x19x10.
        st_diamond = state_from_pieces(
            {
                (6, 3): BLACK_MAN,
                (5, 2): RED_MAN,
                (5, 4): RED_MAN,
                (3, 2): RED_MAN,
                (3, 4): RED_MAN,
                (0, 7): RED_MAN,
            },
            BLACK,
        )
        # Full chains must be accepted cleanly and stay distinct.
        for chain in ("26x17x10", "26x19x10"):
            g_chain = parse_pdn_game(
                f'[SetUp "1"]\n[FEN "{format_position(st_diamond)}"]\n[Result "*"]\n\n1. {chain} *\n'
            )
            self.assertEqual(g_chain.moves[0].notation, chain)
            self.assertIn(chain, format_pdn_game(g_chain))
        # Ambiguous short '26x10' must be rejected with clear error.
        with self.assertRaises(PdnError) as ctx:
            parse_pdn_game(
                f'[SetUp "1"]\n[FEN "{format_position(st_diamond)}"]\n[Result "*"]\n\n1. 26x10 *\n'
            )
        self.assertIn("ambiguous", str(ctx.exception).lower())

        # 3. Thai flying king-halt rule: Black king at (7,0)=29 jumps Red man at (4,3)=18 -> MUST halt at (3,4)=15.
        st_halt = state_from_pieces(
            {(7, 0): BLACK_KING, (4, 3): RED_MAN, (0, 1): RED_MAN},
            BLACK,
        )
        g_halt = parse_pdn_game(
            f'[SetUp "1"]\n[FEN "{format_position(st_halt)}"]\n[Result "*"]\n\n1. 29x15 *\n'
        )
        self.assertEqual(g_halt.moves[0].notation, "29x15")
        # Non-halt landing beyond (3,4) at (2,5)=11 must be rejected as illegal.
        with self.assertRaises(PdnError) as ctx_halt:
            parse_pdn_game(
                f'[SetUp "1"]\n[FEN "{format_position(st_halt)}"]\n[Result "*"]\n\n1. 29x11 *\n'
            )
        self.assertEqual(ctx_halt.exception.ply, 1)

    def test_custom_fen_red_turn_and_standard_pdn_fen(self) -> None:
        # Standard PDN FEN with RED/White to move first and clock.
        st = parse_pdn_fen("W:W1-4:B29-32:12")
        self.assertEqual(st.turn, RED)
        self.assertEqual(st.reversible_plies, 12)

        pgn = (
            '[SetUp "1"]\n'
            '[FEN "R:BK32:RK1"]\n'
            '[StartClock "35"]\n'
            '[RulesProfile "invincible2"]\n'
            '[Result "*"]\n\n'
            "1... 1-5 2. 32-28 *\n"
        )
        game = parse_pdn_game(pgn)
        self.assertEqual(game.start.turn, RED)
        self.assertEqual(game.start.reversible_plies, 35)
        self.assertEqual(game.rules_profile, "invincible2")
        self.assertEqual([m.notation for m in game.moves], ["1-5", "32-28"])

        exported = format_pdn_game(game)
        self.assertIn('[SetUp "1"]', exported)
        self.assertIn('[StartClock "35"]', exported)
        self.assertIn("1... 1-5 2. 32-28 *", exported)
        reparsed = parse_pdn_game(exported)
        self.assertEqual(reparsed.start, game.start)
        self.assertEqual(format_position(reparsed.final), format_position(game.final))

    def test_multi_game_match_and_scoreboard_summary(self) -> None:
        g1 = parse_pdn_game(
            '[Event "Open-Source Gauntlet"]\n[Round "1.1"]\n'
            '[Black "Freed"]\n[White "MakHosFish"]\n[Result "1-0"]\n'
            '[TimeControl "300ms/move"]\n[RulesProfile "project"]\n'
            '[Termination "no_legal_move"]\n\n1. 25-22 6-10 1-0\n'
        )
        g2 = parse_pdn_game(
            '[Event "Open-Source Gauntlet"]\n[Round "1.2"]\n'
            '[Black "MakHosFish"]\n[White "Freed"]\n[Result "0-1"]\n'
            '[TimeControl "300ms/move"]\n[RulesProfile "project"]\n'
            '[Termination "no_legal_move"]\n\n1. 26-22 8-11 0-1\n'
        )
        g3 = parse_pdn_game(
            '[Event "Open-Source Gauntlet"]\n[Round "2.1"]\n'
            '[Black "Freed"]\n[White "MakHosFish"]\n[Result "1/2-1/2"]\n'
            '[TimeControl "300ms/move"]\n[RulesProfile "project"]\n'
            '[Termination "repetition"]\n\n1. 25-21 5-9 1/2-1/2\n'
        )

        match_text = format_pdn_match([g1, g2, g3])
        parsed = parse_pdn_games(match_text)
        self.assertEqual(len(parsed), 3)

        summary = summarize_pdn_match(parsed)
        self.assertEqual(summary["total_games"], 3)
        h2h = summary["head_to_head"]
        self.assertIsNotNone(h2h)
        self.assertEqual(h2h["player_a"], "Freed")
        self.assertEqual(h2h["player_b"], "MakHosFish")
        self.assertEqual((h2h["a_wins"], h2h["draws"], h2h["b_wins"]), (2, 1, 0))
        self.assertEqual(h2h["a_points"], 2.5)

    def test_error_reporting_for_illegal_moves_and_malformed_input(self) -> None:
        with self.assertRaises(PdnError):
            parse_pdn_games("   ")

        with self.assertRaises(PdnError) as ctx_illegal:
            parse_pdn_games('[Result "*"]\n\n1. 25-22 6-10 2. 25-1 *\n')
        self.assertEqual(ctx_illegal.exception.game_index, 1)
        self.assertEqual(ctx_illegal.exception.ply, 3)

        with self.assertRaises(PdnError) as ctx_mismatch:
            parse_pdn_games('[Result "1-0"]\n\n1. 25-22 0-1\n')
        self.assertIn("disagrees", str(ctx_mismatch.exception))

        self.assertEqual(
            format_move_annotation(cp=45, depth=22, nodes=50000, time_ms=120.5, wdl="WIN"),
            "cp:+45 d:22 n:50000 t:120.5ms wdl:WIN",
        )
        self.assertEqual(
            parse_move_annotation("cp:+45 d:22 n:50000 t:120.5ms wdl:WIN"),
            {"cp": 45, "depth": 22, "nodes": 50000, "time_ms": 120.5, "wdl": "WIN"},
        )

    def test_bidirectional_game_record_and_companion_pgn_save(self) -> None:
        payload = _make_record()
        pgn_text = export_game_pdn(payload)
        self.assertIn('[Black "Human"]', pgn_text)
        self.assertIn('[White "Freed"]', pgn_text)
        self.assertIn("cp:+32 d:20 n:123456 t:142ms", pgn_text)

        parsed_game = parse_pdn_game(pgn_text)
        roundtripped_record = pdn_game_to_record(parsed_game)
        parsed_rec = parse_game_record(roundtripped_record)
        replayed = replay_game(parsed_rec)
        self.assertEqual(format_position(replayed.final), payload["final_position"])

        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "saved_games"
            json_path = save_game_record(payload, out_dir, rules=DEFAULT_RULES)
            pgn_path = json_path.with_suffix(".pgn")
            self.assertTrue(json_path.is_file())
            self.assertTrue(pgn_path.is_file())
            reloaded = parse_pdn_game(pgn_path.read_text(encoding="utf-8"))
            self.assertEqual(len(reloaded.moves), 4)
            self.assertEqual(reloaded.result, "1-0")

            # Opt-out write_pdn=False writes JSON only.
            json_only = save_game_record(payload, out_dir, rules=DEFAULT_RULES, write_pdn=False)
            self.assertFalse(json_only.with_suffix(".pgn").exists())

    def test_gauntlet_dir_to_pdn_conversion(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = Path(tmp) / "run_demo"
            games_dir = run_dir / "games"
            games_dir.mkdir(parents=True)

            summary = {
                "started_utc": "2026-12-15T08:55:00+00:00",
                "config": {
                    "freed_movetime_ms": 300,
                    "opponent_movetime_ms": 300,
                    "rules_profile": "project",
                },
                "freed": {
                    "name": "Freed-b9_td2-1T-project",
                    "commit_sha": "73c10dc",
                    "threads": 1,
                    "hash_mb": 128,
                },
                "opponent": {
                    "name": "MakHosFish-E2",
                    "commit_sha": "4ff2edb6",
                    "threads": 1,
                    "strength_config": {"eval": "e2", "hash_mb": 128},
                },
            }
            (run_dir / "summary.json").write_text(json.dumps(summary), encoding="utf-8")

            g1 = {
                "pair_index": 1,
                "game_in_pair": 1,
                "freed_color": "BLACK",
                "opening": ["26-22", "8-11"],
                "winner": "freed",
                "end_reason": "no_legal_move",
                "moves": ["26-22", "8-11", "22-18", "7-10"],
                "move_log": [
                    {"ply": 3, "side": "freed", "move": "22-18", "ms": 48.2},
                    {"ply": 4, "side": "opponent", "move": "7-10", "ms": 50.1},
                ],
            }
            g2 = {
                "pair_index": 1,
                "game_in_pair": 2,
                "freed_color": "RED",
                "opening": ["26-22", "8-11"],
                "winner": "freed",
                "end_reason": "no_legal_move",
                "moves": ["26-22", "8-11", "25-21", "6-10"],
                "move_log": [
                    {"ply": 3, "side": "opponent", "move": "25-21", "ms": 49.5},
                    {"ply": 4, "side": "freed", "move": "6-10", "ms": 51.0},
                ],
            }
            (games_dir / "pair_001_g1.json").write_text(json.dumps(g1), encoding="utf-8")
            (games_dir / "pair_001_g2.json").write_text(json.dumps(g2), encoding="utf-8")

            out_pgn = run_dir / "match.pgn"
            text = gauntlet_dir_to_pdn(run_dir, output_path=out_pgn)
            self.assertTrue(out_pgn.is_file())
            parsed = parse_pdn_games(text)
            self.assertEqual(len(parsed), 2)
            self.assertEqual(parsed[0].result, "1-0")
            self.assertEqual(parsed[1].result, "0-1")
            self.assertEqual(parsed[0].black, "Freed-b9_td2-1T-project")
            self.assertEqual(parsed[1].white, "Freed-b9_td2-1T-project")
            self.assertEqual(parsed[0].opening, "26-22 8-11")
            self.assertEqual(parsed[0].moves[2].annotation.get("time_ms"), 48.2)
            summary_out = summarize_pdn_match(parsed)
            self.assertEqual(summary_out["head_to_head"]["a_wins"], 2)


class PdnServerApiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.server = MakhosHTTPServer(("127.0.0.1", 0), EngineRequestHandler)
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls) -> None:
        cls.server.shutdown()
        cls.server.server_close()
        cls.thread.join()

    def _req(
        self,
        method: str,
        path: str,
        body: bytes | str | None = None,
        headers: dict[str, str] | None = None,
    ) -> tuple[int, dict[str, str], bytes]:
        conn = HTTPConnection(*self.server.server_address, timeout=5)
        try:
            conn.request(method, path, body=body, headers=headers or {})
            resp = conn.getresponse()
            return resp.status, dict(resp.getheaders()), resp.read()
        finally:
            conn.close()

    def test_export_and_parse_pgn_endpoints(self) -> None:
        record = _make_record()
        # 1. POST /api/game/export-pgn (JSON response)
        status, _hdrs, raw = self._req(
            "POST",
            "/api/game/export-pgn",
            body=json.dumps(record),
            headers={"Content-Type": "application/json"},
        )
        self.assertEqual(status, 200)
        exported = json.loads(raw.decode("utf-8"))
        self.assertTrue(exported["ok"])
        self.assertEqual(exported["plies"], 4)
        pgn_text = exported["pgn"]
        self.assertIn("25-22", pgn_text)

        # 2. POST /api/game/export-pgn?download=1 (attachment response)
        status_dl, hdrs_dl, raw_dl = self._req(
            "POST",
            "/api/game/export-pgn?download=1",
            body=json.dumps(record),
            headers={"Content-Type": "application/json"},
        )
        self.assertEqual(status_dl, 200)
        self.assertIn("attachment;", hdrs_dl.get("Content-Disposition", ""))
        self.assertEqual(raw_dl.decode("utf-8"), pgn_text)

        # 3. POST /api/pgn/parse (multi-game JSON body)
        multi = pgn_text + "\n" + pgn_text
        status_p, _hp, raw_p = self._req(
            "POST",
            "/api/pgn/parse",
            body=json.dumps({"pgn": multi}),
            headers={"Content-Type": "application/json"},
        )
        self.assertEqual(status_p, 200)
        parsed = json.loads(raw_p.decode("utf-8"))
        self.assertTrue(parsed["ok"])
        self.assertEqual(parsed["count"], 2)
        self.assertEqual(parsed["match_summary"]["total_games"], 2)
        self.assertEqual(len(parsed["games"]), 2)
        self.assertEqual(len(parsed["games"][0]["states"]), 5)
        self.assertEqual(parsed["games"][0]["moves"][1]["annotation"]["depth"], 20)

        # 4. POST /api/pgn/parse (raw text/plain body)
        status_raw, _hr, raw_resp = self._req(
            "POST",
            "/api/pgn/parse",
            body=pgn_text.encode("utf-8"),
            headers={"Content-Type": "text/plain; charset=utf-8"},
        )
        self.assertEqual(status_raw, 200)
        self.assertEqual(json.loads(raw_resp.decode("utf-8"))["count"], 1)

        # 5. POST /api/pgn/parse rejects illegal move cleanly with 400 + ply/game_index.
        status_bad, _hb, raw_bad = self._req(
            "POST",
            "/api/pgn/parse",
            body=json.dumps({"pgn": '[Result "*"]\n\n1. 25-1 *\n'}),
            headers={"Content-Type": "application/json"},
        )
        self.assertEqual(status_bad, 400)
        bad_body = json.loads(raw_bad.decode("utf-8"))
        self.assertEqual(bad_body["game_index"], 1)
        self.assertEqual(bad_body["ply"], 1)

        # 6. GET /api/game/export-pgn with saved_games + path traversal rejection.
        with tempfile.TemporaryDirectory() as tmp, patch("makhos.server.GAME_RECORDS_DIR", Path(tmp)):
            save_status, _hs, save_raw = self._req(
                "POST",
                "/api/save-game",
                body=json.dumps(record),
                headers={"Content-Type": "application/json"},
            )
            self.assertEqual(save_status, 201)
            saved_resp = json.loads(save_raw.decode("utf-8"))
            self.assertIn("pgn_filename", saved_resp)
            self.assertTrue((Path(tmp) / saved_resp["pgn_filename"]).is_file())

            g_status, _hg, g_raw = self._req("GET", "/api/game/export-pgn")
            self.assertEqual(g_status, 200)
            self.assertIn("25-22", json.loads(g_raw.decode("utf-8"))["pgn"])

            f_status, _hf, _fr = self._req(
                "GET", f"/api/game/export-pgn?file={saved_resp['pgn_filename']}&download=1"
            )
            self.assertEqual(f_status, 200)

            trav_status, _ht, _tr = self._req("GET", "/api/game/export-pgn?file=../RULESET.json")
            self.assertEqual(trav_status, 400)

    def test_web_gui_exposes_pgn_export_and_replay_controls(self) -> None:
        web_dir = Path(__file__).resolve().parents[1] / "web"
        html = (web_dir / "index.html").read_text(encoding="utf-8")
        js = (web_dir / "app.js").read_text(encoding="utf-8")
        for elem_id in (
            "btn-copy-pgn",
            "btn-download-pgn",
            "input-pgn-file",
            "textarea-pgn-input",
            "btn-load-pgn",
            "select-replay-game",
            "replay-scoreboard",
            "btn-replay-first",
            "btn-replay-prev",
            "btn-replay-play",
            "btn-replay-next",
            "btn-replay-last",
            "btn-replay-analyze",
            "btn-replay-continue",
        ):
            self.assertIn(f'id="{elem_id}"', html)
        self.assertIn("/api/game/export-pgn", js)
        self.assertIn("/api/pgn/parse", js)
        self.assertIn("ArrowLeft", js)
        self.assertIn("ArrowRight", js)


if __name__ == "__main__":
    unittest.main()
