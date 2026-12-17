"""Unit tests for makhos.cli modularization and handler routing."""

import unittest

import makhos.cli as cli
import makhos.cli_handlers.common as common_h
import makhos.cli_handlers.play_handler as play_h


class CLIModularizationTests(unittest.TestCase):

    def test_cli_exports_core_handlers_and_helpers(self) -> None:
        self.assertIs(cli.command_bestmove, play_h.command_bestmove)
        self.assertIs(cli.command_play, play_h.command_play)
        self.assertIs(cli.command_solve, play_h.command_solve)
        self.assertIs(cli.command_perft, play_h.command_perft)
        self.assertIs(cli.command_verify_native, play_h.command_verify_native)
        self.assertIs(cli.command_uci, play_h.command_uci)

        self.assertIs(cli._get_engine, common_h._get_engine)
        self.assertIs(cli._get_state, common_h._get_state)
        self.assertIs(cli._verify_requested_provenance, common_h._verify_requested_provenance)

    def test_parser_subcommands_dispatch_to_respective_handlers(self) -> None:
        parser = cli.build_parser()

        commands_to_test = [
            (["perft", "--depth", "1"], cli.command_perft),
            (["bestmove", "--depth", "1"], cli.command_bestmove),
            (["play", "--depth", "1"], cli.command_play),
            (["solve", "--position", "B:BM25:RM1"], cli.command_solve),
            (["verify-native"], cli.command_verify_native),
            (["uci"], cli.command_uci),
        ]

        for argv, expected_func in commands_to_test:
            with self.subTest(command=argv[0]):
                args = parser.parse_args(argv)
                self.assertIs(args.func, expected_func)


if __name__ == "__main__":
    unittest.main()
