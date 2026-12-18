"""Command-line interface for Freed (Thai Makhos engine).

Provides the UCI-style protocol entrypoint, interactive CLI play, bestmove,
exact endgame solve, perft, and native differential move-generation verification.
"""

from __future__ import annotations

import argparse
import sys

from .core import BLACK, RED
from .native import project_native_library
from .provenance import DEFAULT_MANIFEST_PATH
from .search import Mode
from .setup_assets import DEFAULT_GITHUB_DOWNLOAD_BASE, command_setup

from .cli_handlers.common import (
    _get_engine,
    _get_state,
    _verify_requested_provenance,
)
from .cli_handlers.play_handler import (
    _player,
    _print_result,
    command_bestmove,
    command_perft,
    command_play,
    command_solve,
    command_uci,
    command_verify_native,
)


def _add_tablebase_provenance_arguments(
    parser: argparse.ArgumentParser,
) -> None:
    parser.add_argument(
        "--verify-tablebase-provenance",
        action="store_true",
        help="verify ruleset, generator-source, and complete-file SHA-256 bindings",
    )
    parser.add_argument(
        "--tablebase-provenance-manifest",
        default=str(DEFAULT_MANIFEST_PATH),
        help="committed tablebase provenance manifest",
    )


def _add_search_arguments(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--depth", type=int, default=6)
    parser.add_argument("--time-ms", type=int)
    parser.add_argument("--mode", choices=[mode.value for mode in Mode], default=Mode.BEST.value)
    parser.add_argument("--win-margin", type=int, default=0)
    parser.add_argument("--first", type=_player, default=BLACK)
    parser.add_argument("--position")
    parser.add_argument("--clock", type=int, default=0)
    parser.add_argument("--no-progress", type=int, default=80)
    parser.add_argument("--exact-pieces", type=int, default=2)
    parser.add_argument("--max-states", type=int, default=250_000)
    parser.add_argument("--native-tablebase", action="store_true")
    parser.add_argument("--native-library", default=str(project_native_library()))
    parser.add_argument("--native-hash-power", type=int, default=25)
    parser.add_argument(
        "--search-hash-power",
        type=int,
        default=20,
        help="native alpha-beta transposition table power (12..24)",
    )
    parser.add_argument(
        "--python-search",
        action="store_true",
        help="disable the native alpha-beta core",
    )
    parser.add_argument(
        "--ranked-tablebase",
        action="append",
        help="ranked tablebase file (repeat for 4-, 5-, and 6-piece files)",
    )
    parser.add_argument("--verify-tablebase-checksum", action="store_true")
    _add_tablebase_provenance_arguments(parser)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="makhos", description="Freed Thai Makhos engine")
    subparsers = parser.add_subparsers(dest="command", required=True)

    perft_parser = subparsers.add_parser("perft", help="count legal move-tree leaves")
    perft_parser.add_argument("--depth", type=int, default=5)
    perft_parser.add_argument("--first", type=_player, default=BLACK)
    perft_parser.add_argument("--position")
    perft_parser.add_argument("--clock", type=int, default=0)
    perft_parser.set_defaults(func=command_perft)

    best_parser = subparsers.add_parser("bestmove", help="search a position")
    _add_search_arguments(best_parser)
    best_parser.set_defaults(func=command_bestmove)

    play_parser = subparsers.add_parser("play", help="play against the engine in the terminal")
    _add_search_arguments(play_parser)
    play_parser.add_argument("--human", type=_player, default=RED)
    play_parser.set_defaults(func=command_play)

    solve_parser = subparsers.add_parser("solve", help="exactly solve a small position")
    solve_parser.add_argument("--position", required=True)
    solve_parser.add_argument("--clock", type=int, default=0)
    solve_parser.add_argument("--no-progress", type=int, default=80)
    solve_parser.add_argument("--max-states", type=int, default=1_000_000)
    solve_parser.set_defaults(func=command_solve)

    native_parser = subparsers.add_parser(
        "verify-native", help="compare native legal moves with the Python reference"
    )
    native_parser.add_argument(
        "--executable", default="build/makhos_native.exe"
    )
    native_parser.add_argument("--samples", type=int, default=200)
    native_parser.add_argument("--exact-samples", type=int, default=10)
    native_parser.add_argument("--exact-no-progress", type=int, default=8)
    native_parser.add_argument("--seed", type=int, default=0x4D414B484F53)
    native_parser.set_defaults(func=command_verify_native)

    uci_parser = subparsers.add_parser(
        "uci", help="serve the release engine over the UCI-style text protocol"
    )
    uci_parser.add_argument("--native-library", help="explicit native-search DLL instead of the release")
    uci_parser.add_argument("--nnue-model", help="explicit NNUE model for the selected DLL")
    uci_parser.add_argument("--release-pointer", help="GUI release selection JSON")
    uci_parser.add_argument("--release-profile", choices=["nnue", "hce"])
    uci_parser.add_argument("--own-book", help="path to .mkbook.gz opening book (enables OwnBook at startup)")
    uci_parser.add_argument("--book-mode", choices=["safe", "sharp", "sharp-varied"], default="sharp-varied")
    uci_parser.add_argument("--book-seed", type=int, default=0, help="RNG seed for sharp-varied (0 = nondeterministic)")
    uci_parser.add_argument(
        "--rules-profile",
        choices=["project", "external-no-repetition", "invincible2"],
        help="initial rules profile override",
    )
    uci_parser.add_argument(
        "--isa",
        default=None,
        help="override automatic ISA tier selection (e.g. avx512vnni, avxvnni, bmi2, avx2, sse41-popcnt, x86-64)",
    )
    uci_parser.set_defaults(func=command_uci)

    setup_parser = subparsers.add_parser(
        "setup",
        help="download, verify (SHA-256), and assemble Freed release assets & TB6",
    )
    setup_parser.add_argument(
        "--bundle",
        action="store_true",
        help="download & extract the Universal 6-tier Windows release bundle (default)",
    )
    setup_parser.add_argument(
        "--book",
        action="store_true",
        help="download the 6,000-position DOE Opening Book V2 into build/",
    )
    setup_parser.add_argument(
        "--pgns",
        action="store_true",
        help="download & extract the 400 verified V2 benchmark games",
    )
    setup_parser.add_argument(
        "--all",
        action="store_true",
        help="download both --bundle and --book",
    )
    setup_parser.add_argument(
        "--join-tb6",
        nargs="?",
        const="build",
        default=None,
        metavar="DIR",
        help="stream-join tb6_np80.compact.bin.part1..3 in DIR and verify SHA-256",
    )
    setup_parser.add_argument(
        "--remove-parts",
        action="store_true",
        help="delete tb6_np80.compact.bin.part1..3 after verified assembly",
    )
    setup_parser.add_argument(
        "--verify",
        action="store_true",
        help="offline SHA-256 audit of installed release binaries, NNUE model, book, and TBs",
    )
    setup_parser.add_argument(
        "--full-tb-hash",
        action="store_true",
        help="with --verify, compute full SHA-256 over TB4-6 instead of byte-size check",
    )
    setup_parser.add_argument(
        "--dest",
        default=None,
        help="target repository/install directory (default: package root)",
    )
    setup_parser.add_argument(
        "--base-url",
        default=DEFAULT_GITHUB_DOWNLOAD_BASE,
        help="override release download base URL (supports https:// and file:// mirrors)",
    )
    setup_parser.add_argument(
        "--force",
        action="store_true",
        help="re-download / overwrite existing verified files",
    )
    setup_parser.add_argument(
        "--dry-run",
        action="store_true",
        help="print planned setup actions without downloading or writing files",
    )
    setup_parser.set_defaults(func=command_setup)

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    return int(args.func(args))


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
