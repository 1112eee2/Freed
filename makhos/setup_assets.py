"""Asset downloader, TB6 joiner, and SHA-256 verifier for ``freed setup``.

Pure Python standard-library helper so users can fetch official Freed release
bundles, verify hash-bound integrity, and join split 6-piece tablebase parts
with a single command:

    python -m makhos setup --all
    python -m makhos setup --join-tb6 build
    python -m makhos setup --verify
"""

from __future__ import annotations

from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
from typing import Callable, TextIO
import urllib.parse
import urllib.request
import zipfile

from .gui_release import ROOT as DEFAULT_PROJECT_ROOT
from .gui_release import contained_path, resolve_default_release_location

DEFAULT_RELEASE_TAG = "v2.0.0"
DEFAULT_RELEASE_REPO = "1112eee2/Freed"
DEFAULT_GITHUB_DOWNLOAD_BASE = (
    f"https://github.com/{DEFAULT_RELEASE_REPO}/releases/download/{DEFAULT_RELEASE_TAG}"
)

_ALLOWED_URL_SCHEMES = frozenset({"https", "http", "file"})
_CHUNK_BYTES = 1024 * 1024  # 1 MiB download / hash chunks
_JOIN_CHUNK_BYTES = 4 * 1024 * 1024  # 4 MiB streaming TB6 join chunks

# Files at the archive root that should not silently overwrite an existing
# checkout's tracked files unless --force is explicitly supplied.
_ARCHIVE_ROOT_DOCS = frozenset({"README.md", "CHANGELOG.md", "LICENSE"})

TB6_FILENAME = "tb6_np80.compact.bin"
TB6_PARTS: tuple[str, ...] = (
    "tb6_np80.compact.bin.part1",
    "tb6_np80.compact.bin.part2",
    "tb6_np80.compact.bin.part3",
)
TB6_SHA256 = "17A0196F3AFEEFD9D57FB00B641045B0EF790B38A64DA73E19DA3F3369D04A4F"


@dataclass(frozen=True, slots=True)
class ReleaseAsset:
    key: str
    filename: str
    sha256: str
    size_bytes: int
    description: str
    extract_subdir: str | None = None  # None => keep file under build/; "" => extract into dest root


# Pinned SHA-256 digests from the official Freed v2.0.0 GitHub Release.
RELEASE_ASSETS: dict[str, ReleaseAsset] = {
    "bundle": ReleaseAsset(
        key="bundle",
        filename="Freed-v2.0.0-win-x64-universal.zip",
        sha256="D1B330074C22E4D0A7F4E47466F251AAD787019A86233066329D5023AF96F816",
        size_bytes=2_667_040,
        description="Universal 6-tier x86-64 Windows bundle (15 DLLs + U3B2 NNUE model)",
        extract_subdir="",
    ),
    "book": ReleaseAsset(
        key="book",
        filename="Freed-v2.0.0-doe-opening-book.mkbook.gz",
        sha256="90296EEBB09E27EEAE5D81CCAE75C641720AD6CFED3015308BE05458BB12DFC1",
        size_bytes=143_292,
        description="6,000-position DOE Opening Book V2 (default OFF)",
        extract_subdir=None,
    ),
    "pgns": ReleaseAsset(
        key="pgns",
        filename="Freed-v2.0.0-verified-pgns.zip",
        sha256="A880C28953534C7EFCB815933A25C63DD40F6BDBAA8A2CD8116DDAC918B00E6E",
        size_bytes=156_318,
        description="400 verified V2 benchmark games (PDN/PGN archive)",
        extract_subdir="build/verified_pgns",
    ),
}


def sha256_file(path: Path, *, chunk_bytes: int = _CHUNK_BYTES) -> str:
    """Compute the uppercase SHA-256 hex digest of ``path``."""
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        while True:
            chunk = handle.read(chunk_bytes)
            if not chunk:
                break
            digest.update(chunk)
    return digest.hexdigest().upper()


def _validate_url(url: str) -> str:
    parsed = urllib.parse.urlparse(url)
    if parsed.scheme.lower() not in _ALLOWED_URL_SCHEMES:
        raise ValueError(
            f"Unsupported download URL scheme '{parsed.scheme}': only https, http, and file are allowed"
        )
    return url


def download_verified_file(
    url: str,
    dest_path: Path,
    *,
    expected_sha256: str | None = None,
    force: bool = False,
    timeout_sec: float = 60.0,
    progress_callback: Callable[[int, int | None], None] | None = None,
) -> tuple[Path, str, bool]:
    """Download ``url`` to ``dest_path`` with atomic rename and fail-closed SHA-256 check.

    Returns ``(dest_path, sha256_upper, downloaded)`` where ``downloaded`` is
    ``False`` when an existing file already matches ``expected_sha256``.
    """
    _validate_url(url)
    dest_path = dest_path.resolve()
    dest_path.parent.mkdir(parents=True, exist_ok=True)
    expected = expected_sha256.strip().upper() if expected_sha256 else None

    if dest_path.is_file() and not force:
        existing_sha = sha256_file(dest_path)
        if expected is None or existing_sha == expected:
            return dest_path, existing_sha, False

    part_path = dest_path.with_name(dest_path.name + ".part")
    request = urllib.request.Request(
        url,
        headers={"User-Agent": "Freed-Setup/2.0 (https://github.com/1112eee2/Freed)"},
    )
    digest = hashlib.sha256()
    downloaded_bytes = 0
    try:
        with urllib.request.urlopen(request, timeout=timeout_sec) as response:
            raw_len = response.headers.get("Content-Length") if response.headers else None
            total_bytes = int(raw_len) if raw_len and raw_len.isdigit() else None
            with part_path.open("wb") as out:
                while True:
                    chunk = response.read(_CHUNK_BYTES)
                    if not chunk:
                        break
                    out.write(chunk)
                    digest.update(chunk)
                    downloaded_bytes += len(chunk)
                    if progress_callback is not None:
                        progress_callback(downloaded_bytes, total_bytes)
        actual_sha = digest.hexdigest().upper()
        if expected is not None and actual_sha != expected:
            raise ValueError(
                f"SHA-256 mismatch for {dest_path.name}: expected {expected}, got {actual_sha}"
            )
        os.replace(part_path, dest_path)
        return dest_path, actual_sha, True
    except BaseException:
        try:
            if part_path.exists():
                part_path.unlink()
        except OSError:
            pass
        raise


def safe_extract_zip(
    zip_path: Path,
    dest_dir: Path,
    *,
    force: bool = False,
    skip_existing_root_docs: bool = True,
) -> list[Path]:
    """Extract ``zip_path`` into ``dest_dir`` while rejecting Zip Slip paths and symlinks."""
    dest_root = dest_dir.resolve()
    dest_root.mkdir(parents=True, exist_ok=True)
    extracted: list[Path] = []

    with zipfile.ZipFile(zip_path, "r") as archive:
        # Validate every archive entry BEFORE writing any file to disk.
        planned: list[tuple[zipfile.ZipInfo, Path]] = []
        for info in archive.infolist():
            raw_name = info.filename.replace("\\", "/")
            if not raw_name or raw_name.startswith("/"):
                raise ValueError(f"Unsafe absolute zip path: {info.filename}")
            # Reject Unix symlinks (mode 0120000 in upper 16 bits of external_attr).
            unix_mode = (info.external_attr >> 16) & 0o170000
            if unix_mode == 0o120000:
                raise ValueError(f"Refusing to extract symlink from zip: {info.filename}")
            parts = Path(raw_name).parts
            if any(part in ("..", "") for part in parts) or (parts and ":" in parts[0]):
                raise ValueError(f"Unsafe zip path traversal entry: {info.filename}")
            target = contained_path(dest_root, raw_name)
            planned.append((info, target))

        for info, target in planned:
            if info.is_dir():
                target.mkdir(parents=True, exist_ok=True)
                continue
            rel = target.relative_to(dest_root).as_posix()
            if (
                skip_existing_root_docs
                and not force
                and rel in _ARCHIVE_ROOT_DOCS
                and target.is_file()
            ):
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(info, "r") as src, target.open("wb") as dst:
                shutil.copyfileobj(src, dst, length=_CHUNK_BYTES)
            extracted.append(target)

    return extracted


def _load_expected_tb6_sha256(root: Path) -> str:
    """Resolve the canonical TB6 SHA-256 from TABLEBASE_PROVENANCE.json or pinned default."""
    provenance_path = root / "TABLEBASE_PROVENANCE.json"
    if provenance_path.is_file():
        try:
            data = json.loads(provenance_path.read_text(encoding="utf-8"))
            for item in data.get("artifacts", ()):
                if item.get("file_name") == TB6_FILENAME and item.get("sha256"):
                    return str(item["sha256"]).strip().upper()
        except (OSError, ValueError, TypeError):
            pass
    return TB6_SHA256


def join_tb6_parts(
    directory: Path,
    *,
    expected_sha256: str | None = None,
    force: bool = False,
    remove_parts: bool = False,
    output: TextIO | None = None,
) -> tuple[Path, str]:
    """Stream-concatenate ``tb6_np80.compact.bin.part1..3`` and verify SHA-256."""
    target_dir = directory.resolve()
    dest = target_dir / TB6_FILENAME
    expected = (
        expected_sha256.strip().upper()
        if expected_sha256 is not None
        else _load_expected_tb6_sha256(target_dir.parent)
    )

    if dest.is_file() and not force:
        existing_sha = sha256_file(dest)
        if existing_sha == expected:
            if output is not None:
                output.write(f"[ok] {dest.name} already present and verified ({existing_sha[:12]}...)\n")
            return dest, existing_sha
        raise ValueError(
            f"Existing {dest} failed SHA-256 check (got {existing_sha}, expected {expected}); "
            "pass --force to rebuild from parts"
        )

    part_paths = [target_dir / name for name in TB6_PARTS]
    missing = [str(p.name) for p in part_paths if not p.is_file()]
    if missing:
        raise FileNotFoundError(
            f"Missing TB6 split part(s) in {target_dir}: {', '.join(missing)}"
        )

    tmp_dest = target_dir / (TB6_FILENAME + ".part")
    digest = hashlib.sha256()
    total_written = 0
    try:
        with tmp_dest.open("wb") as out_file:
            for part_path in part_paths:
                if output is not None:
                    output.write(f"[join] appending {part_path.name}...\n")
                with part_path.open("rb") as in_file:
                    while True:
                        chunk = in_file.read(_JOIN_CHUNK_BYTES)
                        if not chunk:
                            break
                        out_file.write(chunk)
                        digest.update(chunk)
                        total_written += len(chunk)
        actual_sha = digest.hexdigest().upper()
        if actual_sha != expected:
            raise ValueError(
                f"Joined {TB6_FILENAME} SHA-256 mismatch: expected {expected}, got {actual_sha}"
            )
        os.replace(tmp_dest, dest)
    except BaseException:
        try:
            if tmp_dest.exists():
                tmp_dest.unlink()
        except OSError:
            pass
        raise

    if remove_parts:
        for part_path in part_paths:
            try:
                part_path.unlink()
            except OSError:
                pass

    if output is not None:
        output.write(
            f"[ok] joined {dest} ({total_written:,} bytes, SHA-256 {actual_sha[:12]}...)\n"
        )
    return dest, actual_sha


def verify_installed_assets(
    root: Path,
    *,
    full_tb_hash: bool = False,
) -> dict[str, object]:
    """Offline integrity audit of installed release binaries, model, book, and tablebases."""
    root = root.resolve()
    pointer, resolved_root = resolve_default_release_location(root=root)
    report: dict[str, object] = {
        "root": str(resolved_root),
        "pointer": str(pointer),
        "ok": True,
        "checks": [],
        "errors": [],
        "missing": [],
    }
    checks: list[dict[str, object]] = report["checks"]  # type: ignore[assignment]
    errors: list[str] = report["errors"]  # type: ignore[assignment]
    missing: list[str] = report["missing"]  # type: ignore[assignment]

    if not pointer.is_file():
        report["ok"] = False
        missing.append(str(pointer))
        return report

    selection = json.loads(pointer.read_text(encoding="utf-8"))
    manifest_path = contained_path(resolved_root, selection["manifest"])
    if not manifest_path.is_file():
        report["ok"] = False
        missing.append(str(manifest_path))
        return report

    manifest_sha = sha256_file(manifest_path)
    expected_manifest_sha = str(selection["manifest_sha256"]).upper()
    if manifest_sha != expected_manifest_sha:
        report["ok"] = False
        errors.append(
            f"manifest SHA-256 mismatch: expected {expected_manifest_sha}, got {manifest_sha}"
        )
        return report
    checks.append({"item": "release_manifest", "status": "ok", "sha256": manifest_sha})

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))

    # Ruleset
    ruleset_path = resolved_root / "RULESET.json"
    if ruleset_path.is_file():
        actual = sha256_file(ruleset_path)
        if actual == str(manifest["rules_sha256"]).upper():
            checks.append({"item": "RULESET.json", "status": "ok", "sha256": actual})
        else:
            report["ok"] = False
            errors.append(f"RULESET.json SHA-256 mismatch: {actual}")
    else:
        report["ok"] = False
        missing.append(str(ruleset_path))

    # CPUID helper
    cpuid = manifest.get("cpuid_helper")
    if isinstance(cpuid, dict) and cpuid.get("path"):
        cpuid_path = contained_path(resolved_root, cpuid["path"])
        if cpuid_path.is_file():
            actual = sha256_file(cpuid_path)
            if actual == str(cpuid["sha256"]).upper():
                checks.append({"item": cpuid["path"], "status": "ok", "sha256": actual})
            else:
                report["ok"] = False
                errors.append(f"{cpuid['path']} SHA-256 mismatch: {actual}")
        else:
            report["ok"] = False
            missing.append(cpuid["path"])

    # NNUE profile model + variants
    nnue = manifest.get("profiles", {}).get("nnue", {})
    model_rel = nnue.get("nnue_model")
    if model_rel:
        model_path = contained_path(resolved_root, model_rel)
        if model_path.is_file():
            actual = sha256_file(model_path)
            if actual == str(nnue["nnue_model_sha256"]).upper():
                checks.append({"item": model_rel, "status": "ok", "sha256": actual})
            else:
                report["ok"] = False
                errors.append(f"{model_rel} SHA-256 mismatch: {actual}")
        else:
            report["ok"] = False
            missing.append(model_rel)

    for variant_group in ("native_library_variants", "native_endgame_library_variants"):
        variants = nnue.get(variant_group) or {}
        for tier, entry in variants.items():
            rel = entry["path"]
            artifact = contained_path(resolved_root, rel)
            if not artifact.is_file():
                missing.append(rel)
                continue
            actual = sha256_file(artifact)
            if actual == str(entry["sha256"]).upper():
                checks.append({"item": f"{variant_group}:{tier}", "status": "ok", "sha256": actual})
            else:
                report["ok"] = False
                errors.append(f"{rel} SHA-256 mismatch: {actual}")

    # Optional Opening Book (checked if present)
    book_asset = RELEASE_ASSETS["book"]
    book_path = resolved_root / "build" / book_asset.filename
    if book_path.is_file():
        actual = sha256_file(book_path)
        if actual == book_asset.sha256:
            checks.append({"item": book_asset.filename, "status": "ok", "sha256": actual})
        else:
            report["ok"] = False
            errors.append(f"{book_asset.filename} SHA-256 mismatch: {actual}")

    # Tablebases from manifest (size check by default; optional full SHA-256)
    for tb in manifest.get("tablebases", ()):
        rel = tb["path"]
        tb_path = contained_path(resolved_root, rel)
        if not tb_path.is_file():
            missing.append(rel)
            continue
        actual_size = tb_path.stat().st_size
        if actual_size != int(tb["bytes"]):
            report["ok"] = False
            errors.append(f"{rel} size mismatch: expected {tb['bytes']}, got {actual_size}")
            continue
        if full_tb_hash:
            actual = sha256_file(tb_path)
            if actual != str(tb["sha256"]).upper():
                report["ok"] = False
                errors.append(f"{rel} SHA-256 mismatch: {actual}")
                continue
            checks.append({"item": rel, "status": "ok", "sha256": actual})
        else:
            checks.append({"item": rel, "status": "ok", "bytes": actual_size})

    if missing:
        report["ok"] = False
    return report


def run_setup(
    *,
    dest: Path = DEFAULT_PROJECT_ROOT,
    assets: tuple[str, ...] = (),
    base_url: str = DEFAULT_GITHUB_DOWNLOAD_BASE,
    join_tb6_dir: Path | None = None,
    verify_only: bool = False,
    full_tb_hash: bool = False,
    force: bool = False,
    dry_run: bool = False,
    remove_tb6_parts: bool = False,
    output: TextIO | None = None,
) -> int:
    """Execute ``freed setup`` actions and return a process exit code (0 = OK)."""
    stream = sys.stdout if output is None else output
    dest_root = dest.resolve()

    if verify_only:
        report = verify_installed_assets(dest_root, full_tb_hash=full_tb_hash)
        checks = report["checks"]
        errors = report["errors"]
        missing = report["missing"]
        stream.write(f"Freed Asset Verification ({report['root']})\n")
        stream.write(f"  verified : {len(checks)}\n")
        stream.write(f"  missing  : {len(missing)}\n")
        stream.write(f"  errors   : {len(errors)}\n")
        for item in missing:
            stream.write(f"  [missing] {item}\n")
        for err in errors:
            stream.write(f"  [error]   {err}\n")
        return 0 if report["ok"] else 1

    if join_tb6_dir is not None:
        if dry_run:
            stream.write(f"[dry-run] would join {TB6_FILENAME} in {join_tb6_dir.resolve()}\n")
        else:
            join_tb6_parts(
                join_tb6_dir,
                force=force,
                remove_parts=remove_tb6_parts,
                output=stream,
            )

    selected = assets
    if not selected and join_tb6_dir is None:
        selected = ("bundle",)

    base = base_url.rstrip("/")
    downloads_dir = dest_root / "build" / ".downloads"

    for key in selected:
        if key not in RELEASE_ASSETS:
            raise ValueError(f"Unknown setup asset key: {key}")
        asset = RELEASE_ASSETS[key]
        url = f"{base}/{asset.filename}"
        if dry_run:
            stream.write(f"[dry-run] download {url} (SHA-256 {asset.sha256[:12]}...)\n")
            if asset.extract_subdir is not None:
                extract_to = dest_root / asset.extract_subdir if asset.extract_subdir else dest_root
                stream.write(f"[dry-run] extract  {asset.filename} -> {extract_to}\n")
            else:
                stream.write(f"[dry-run] save     -> {dest_root / 'build' / asset.filename}\n")
            continue

        if asset.extract_subdir is None:
            target_file = dest_root / "build" / asset.filename
        else:
            target_file = downloads_dir / asset.filename

        stream.write(f"[fetch] {asset.filename} ({asset.size_bytes:,} bytes)...\n")
        saved, actual_sha, downloaded = download_verified_file(
            url,
            target_file,
            expected_sha256=asset.sha256,
            force=force,
        )
        status = "downloaded" if downloaded else "cached"
        stream.write(f"[ok] {asset.filename} ({status}, SHA-256 {actual_sha[:12]}...)\n")

        if asset.extract_subdir is not None:
            extract_target = (
                dest_root / asset.extract_subdir if asset.extract_subdir else dest_root
            )
            extracted = safe_extract_zip(saved, extract_target, force=force)
            stream.write(f"[ok] extracted {len(extracted)} file(s) into {extract_target}\n")

    return 0


def command_setup(args) -> int:
    selected: list[str] = []
    if getattr(args, "all", False):
        selected.extend(("bundle", "book"))
    else:
        if getattr(args, "bundle", False):
            selected.append("bundle")
        if getattr(args, "book", False):
            selected.append("book")
    if getattr(args, "pgns", False) and "pgns" not in selected:
        selected.append("pgns")

    dest = Path(args.dest) if args.dest else DEFAULT_PROJECT_ROOT
    join_dir = Path(args.join_tb6) if args.join_tb6 is not None else None
    try:
        return run_setup(
            dest=dest,
            assets=tuple(selected),
            base_url=args.base_url,
            join_tb6_dir=join_dir,
            verify_only=bool(args.verify),
            full_tb_hash=bool(args.full_tb_hash),
            force=bool(args.force),
            dry_run=bool(args.dry_run),
            remove_tb6_parts=bool(args.remove_parts),
        )
    except (OSError, ValueError) as error:
        sys.stderr.write(f"setup error: {error}\n")
        return 1
