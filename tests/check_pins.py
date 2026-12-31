"""Verify cross-file consistency of pinned hashes, URLs, bench invariant, and config fingerprints."""

from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import sys


def _parse_c_byte_array(text: str, macro: str) -> str:
    m = re.search(rf"#define\s+{re.escape(macro)}\b(.*?)\}}", text, re.S)
    if not m:
        raise AssertionError(f"missing byte array macro {macro}")
    raw = re.findall(r"0[xX]([0-9a-fA-F]{2})", m.group(1))
    if len(raw) != 32:
        raise AssertionError(f"{macro}: expected 32 hex bytes, got {len(raw)}")
    return "".join(raw).lower()


def _parse_c_string_macro(text: str, macro: str) -> str:
    m = re.search(rf'#define\s+{re.escape(macro)}\b((?:\\\r?\n|[^\n])*)', text)
    if not m:
        raise AssertionError(f"missing string macro {macro}")
    parts = re.findall(r'"([^"]*)"', m.group(1))
    if not parts:
        raise AssertionError(f"{macro}: no string literal found")
    return "".join(parts)


def _preprocess_fingerprint(root: Path, cc: str, nnue: int) -> str:
    src = '#include "freed_config.h"\nFREED_CONFIG_FINGERPRINT\n'
    cmd = [
        cc,
        "-E",
        "-P",
        f"-I{root / 'native'}",
        f"-DMAKHOS_NNUE_SEARCH_CANDIDATE={nnue}",
        "-x",
        "c",
        "-",
    ]
    res = subprocess.run(cmd, input=src, text=True, capture_output=True, check=False)
    if res.returncode != 0:
        raise AssertionError(f"preprocess failed (nnue={nnue}): {res.stderr.strip()}")
    lines = [ln.strip() for ln in res.stdout.splitlines() if ln.strip()]
    if not lines:
        raise AssertionError(f"empty preprocessed output (nnue={nnue})")
    parts = re.findall(r'"([^"]*)"', lines[-1])
    if not parts:
        raise AssertionError(f"could not parse fingerprint string from: {lines[-1]}")
    return "".join(parts)


def _find_compiler(requested: str | None) -> str:
    if requested:
        found = shutil.which(requested)
        if found:
            return found
        if Path(requested).is_file():
            return requested
    for name in ("clang", "gcc"):
        found = shutil.which(name)
        if found:
            return found
    win_clang = Path(r"C:\Program Files\LLVM\bin\clang.exe")
    if win_clang.is_file():
        return str(win_clang)
    raise AssertionError("no C compiler found to preprocess native/freed_config.h")


def verify_repo(root: Path, cc: str) -> list[str]:
    errors: list[str] = []

    def check(cond: bool, msg: str) -> None:
        if not cond:
            errors.append(msg)

    # 1. Canonical RULESET.json SHA-256
    ruleset_sha = hashlib.sha256((root / "RULESET.json").read_bytes()).hexdigest().lower()

    # 2. Canonical model pin header (byte arrays + text)
    pin_hdr = (root / "native/freed_v3_model_pin.h").read_text(encoding="utf-8")
    model_sha_bytes = _parse_c_byte_array(pin_hdr, "MAKHOS_NNUE_PIN_MODEL_SHA256")
    model_sha_text = _parse_c_string_macro(pin_hdr, "MAKHOS_NNUE_PIN_MODEL_SHA256_TEXT").lower()
    src_sha_bytes = _parse_c_byte_array(pin_hdr, "MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256")
    src_sha_text = _parse_c_string_macro(pin_hdr, "MAKHOS_NNUE_PIN_SOURCE_MODEL_SHA256_TEXT").lower()
    check(
        model_sha_bytes == model_sha_text,
        f"freed_v3_model_pin.h model SHA bytes ({model_sha_bytes}) != text ({model_sha_text})",
    )
    check(
        src_sha_bytes == src_sha_text,
        f"freed_v3_model_pin.h source SHA bytes ({src_sha_bytes}) != text ({src_sha_text})",
    )
    model_sha = model_sha_bytes
    net_tag = f"net-{model_sha[:8]}"
    pin16_upper = model_sha[:16].upper()

    # 3. Canonical known hashes header (comment + text + byte array)
    known_hdr = (root / "native/makhos_nnue_known_hashes.h").read_text(encoding="utf-8")
    kh_bytes = _parse_c_byte_array(known_hdr, "MAKHOS_NNUE_RULESET_SHA256_BYTES")
    kh_text = _parse_c_string_macro(known_hdr, "MAKHOS_NNUE_RULESET_SHA256_TEXT").lower()
    kh_comment_m = re.search(r"RULESET\.json raw bytes:\s*([0-9a-fA-F]{64})", known_hdr)
    kh_comment = kh_comment_m.group(1).lower() if kh_comment_m else ""
    check(kh_bytes == ruleset_sha, f"known_hashes.h RULESET bytes ({kh_bytes}) != RULESET.json ({ruleset_sha})")
    check(kh_text == ruleset_sha, f"known_hashes.h RULESET text ({kh_text}) != RULESET.json ({ruleset_sha})")
    check(kh_comment == ruleset_sha, f"known_hashes.h RULESET comment ({kh_comment}) != RULESET.json ({ruleset_sha})")

    # 4. Canonical preprocessed NNUE & HCE fingerprints from native/freed_config.h
    nnue_cfg = _preprocess_fingerprint(root, cc, 1)
    hce_cfg = _preprocess_fingerprint(root, cc, 0)

    # 5. Makefile
    makefile = (root / "Makefile").read_text(encoding="utf-8")
    mk_model = re.search(r"^MODEL_SHA256\s*:=\s*([0-9a-fA-F]{64})\s*$", makefile, re.M)
    mk_rules = re.search(r"^RULESET_SHA256\s*:=\s*([0-9a-fA-F]{64})\s*$", makefile, re.M)
    mk_url = re.search(r"^MODEL_URL\s*\?=\s*(\S+)\s*$", makefile, re.M)
    check(bool(mk_model) and mk_model.group(1).lower() == model_sha, "Makefile MODEL_SHA256 mismatch")
    check(bool(mk_rules) and mk_rules.group(1).lower() == ruleset_sha, "Makefile RULESET_SHA256 mismatch")
    check(
        bool(mk_url) and f"/download/{net_tag}/model.mknnue" in mk_url.group(1),
        f"Makefile MODEL_URL does not reference {net_tag}/model.mknnue",
    )

    # 6. .github/workflows/release.yml
    rel = (root / ".github/workflows/release.yml").read_text(encoding="utf-8")
    rel_model = re.search(r'^\s*MODEL_SHA256:\s*"([0-9a-fA-F]{64})"\s*$', rel, re.M)
    rel_url = re.search(r'^\s*DEFAULT_MODEL_URL:\s*"([^"]+)"\s*$', rel, re.M)
    rel_bench = re.search(r'^\s*BENCH16_NODES:\s*"([0-9]+)"\s*$', rel, re.M)
    check(bool(rel_model) and rel_model.group(1).lower() == model_sha, "release.yml MODEL_SHA256 mismatch")
    check(
        bool(rel_url) and f"/download/{net_tag}/model.mknnue" in rel_url.group(1),
        f"release.yml DEFAULT_MODEL_URL does not reference {net_tag}/model.mknnue",
    )
    check(bool(rel_bench), "release.yml missing BENCH16_NODES")
    bench16_nodes = rel_bench.group(1) if rel_bench else ""

    # 7. .github/workflows/ci.yml (model_pin + all 3 cfg= sites: linux, windows regex, macos)
    ci = (root / ".github/workflows/ci.yml").read_text(encoding="utf-8")
    ci_pin = re.search(r"model_pin=([0-9a-fA-F]{16})", ci)
    check(bool(ci_pin) and ci_pin.group(1).upper() == pin16_upper, f"ci.yml model_pin mismatch (expected {pin16_upper})")
    ci_cfgs = [m.replace(r"\.", ".") for m in re.findall(r"cfg=([A-Za-z0-9_.\\-]+)", ci)]
    check(
        len(ci_cfgs) >= 3 and all(c == nnue_cfg for c in ci_cfgs),
        f"ci.yml cfg= sites ({ci_cfgs}) do not all match canonical {nnue_cfg}",
    )

    # 8. tests/test_freed_standalone.py
    tpy = (root / "tests/test_freed_standalone.py").read_text(encoding="utf-8")
    t_rules = re.search(r'^EXPECTED_RULESET_SHA256\s*=\s*"([0-9a-fA-F]{64})"', tpy, re.M)
    t_nnue = re.search(r'^EXPECTED_NNUE_CFG\s*=\s*"([^"]+)"', tpy, re.M)
    t_hce = re.search(r'^EXPECTED_HCE_CFG\s*=\s*"([^"]+)"', tpy, re.M)
    check(bool(t_rules) and t_rules.group(1).lower() == ruleset_sha, "test_freed_standalone.py EXPECTED_RULESET_SHA256 mismatch")
    check(bool(t_nnue) and t_nnue.group(1) == nnue_cfg, "test_freed_standalone.py EXPECTED_NNUE_CFG mismatch")
    check(bool(t_hce) and t_hce.group(1) == hce_cfg, "test_freed_standalone.py EXPECTED_HCE_CFG mismatch")

    # 9. README.md
    readme = (root / "README.md").read_text(encoding="utf-8")
    check(f"/download/{net_tag}/model.mknnue" in readme, f"README.md missing {net_tag}/model.mknnue download URL")
    check(model_sha[:16] in readme.lower(), f"README.md missing model SHA-256 prefix {model_sha[:16]}")
    rm_bench = re.search(r"bench\s+16\s*=\s*([0-9,]+)", readme)
    check(
        bool(rm_bench) and rm_bench.group(1).replace(",", "") == bench16_nodes,
        f"README.md bench 16 count mismatch (expected {bench16_nodes})",
    )

    # 10. docs/INTERFACE.md
    iface = (root / "docs/INTERFACE.md").read_text(encoding="utf-8")
    check(ruleset_sha in iface.lower(), "docs/INTERFACE.md missing canonical RULESET.json SHA-256")
    check(net_tag in iface, f"docs/INTERFACE.md missing {net_tag}")
    check(pin16_upper in iface.upper(), f"docs/INTERFACE.md missing model pin prefix {pin16_upper}")

    return errors


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    ap.add_argument("--cc", default=None)
    args = ap.parse_args()
    cc = _find_compiler(args.cc)
    errors = verify_repo(args.root.resolve(), cc)
    if errors:
        for e in errors:
            print(f"PIN MISMATCH: {e}", file=sys.stderr)
        return 1
    print(f"PIN CONTRACT PASS (compiler={Path(cc).name})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
