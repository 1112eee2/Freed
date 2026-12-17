"""Write manifest.json for a directory of clockless tablebase files.

  python tools/tb_clockless/manifest.py <dir> [--verification <json file>]

Records every signature file (SHA-256, size, header W/D/L and max distance),
per piece-count totals, the generator sources' SHA-256, the RULESET.json
digest and the rules the tables were built under.  The optional verification
file (JSON) is embedded as is.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from makhos.clockless_solver import signatures  # noqa: E402
from makhos.clockless_tablebase import (  # noqa: E402
    HEADER,
    MAGIC,
    RULES_DESCRIPTION,
    VERSION,
    signature_file_name,
)

GENERATOR_SOURCES = (
    "native/makhos_tb_clockless.c",
    "native/makhos_tb4.c",
    "native/makhos_native.c",
    "native/makhos_types.h",
    "native/makhos_format.h",
)


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        while chunk := handle.read(1 << 24):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("directory")
    parser.add_argument("--verification")
    args = parser.parse_args()
    directory = Path(args.directory).resolve()
    files = []
    totals: dict[int, dict[str, int]] = {}
    for pieces in range(2, 7):
        for counts in signatures(pieces):
            path = directory / signature_file_name(counts)
            if not path.is_file():
                continue
            with path.open("rb") as handle:
                header = HEADER.unpack(handle.read(HEADER.size))
            (magic, version, _entry, bm, bk, rm, rk, piece_count, boards, positions,
             wins, draws, losses, max_distance, rule_flags, fnv) = header
            if magic != MAGIC or version != VERSION or (bm, bk, rm, rk) != counts:
                raise SystemExit(f"bad header in {path}")
            files.append({
                "file": path.name,
                "signature_bm_bk_rm_rk": list(counts),
                "pieces": piece_count,
                "positions": positions,
                "win": wins,
                "draw": draws,
                "loss": losses,
                "max_distance_plies": max_distance,
                "rule_flags": rule_flags,
                "payload_fnv1a64": f"{fnv:016x}",
                "bytes": path.stat().st_size,
                "sha256": sha256_file(path),
            })
            total = totals.setdefault(piece_count, {
                "signatures": 0, "positions": 0, "win": 0, "draw": 0, "loss": 0,
                "max_distance_plies": 0, "bytes": 0,
            })
            total["signatures"] += 1
            total["positions"] += positions
            total["win"] += wins
            total["draw"] += draws
            total["loss"] += losses
            total["bytes"] += path.stat().st_size
            total["max_distance_plies"] = max(total["max_distance_plies"], max_distance)
    manifest = {
        "format": "makhos-clockless-tablebase",
        "magic": MAGIC.decode(),
        "version": VERSION,
        "created_utc": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "rules": RULES_DESCRIPTION,
        "value_encoding": (
            "uint16 per position at rank*2+(turn==BLACK); 0 = draw; v>0: game ends in "
            "v-1 plies with best play (winner shortest, loser longest), side to move wins iff v-1 is odd"
        ),
        "ruleset_json_sha256": sha256_file(ROOT / "RULESET.json"),
        "generator_sources_sha256": {name: sha256_file(ROOT / name) for name in GENERATOR_SOURCES},
        "reader": "makhos/clockless_tablebase.py",
        "totals_by_pieces": {str(key): value for key, value in sorted(totals.items())},
        "files": files,
    }
    if args.verification:
        manifest["verification"] = json.loads(Path(args.verification).read_text(encoding="utf-8"))
    output = directory / "manifest.json"
    output.write_text(json.dumps(manifest, indent=1) + "\n", encoding="utf-8")
    print(f"wrote {output} ({len(files)} files)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
