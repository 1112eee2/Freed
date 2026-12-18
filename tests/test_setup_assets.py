"""Offline tests for ``makhos.setup_assets`` and ``python -m makhos setup``."""

from __future__ import annotations

from contextlib import redirect_stdout
import hashlib
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from makhos import setup_assets
from makhos.cli import main


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


class SetupAssetsTests(unittest.TestCase):
    def test_download_verified_file_caches_and_rejects_mismatch(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            mirror = root / "mirror"
            mirror.mkdir()
            payload = b"freed-setup-payload-v2"
            src = mirror / "sample.bin"
            src.write_bytes(payload)
            digest = _sha256_bytes(payload)

            dest = root / "out" / "sample.bin"
            url = src.as_uri()

            saved, actual, downloaded = setup_assets.download_verified_file(
                url, dest, expected_sha256=digest
            )
            self.assertEqual(saved, dest.resolve())
            self.assertEqual(actual, digest)
            self.assertTrue(downloaded)
            self.assertEqual(dest.read_bytes(), payload)

            # Second call hits cache without re-downloading.
            _, actual2, downloaded2 = setup_assets.download_verified_file(
                url, dest, expected_sha256=digest
            )
            self.assertEqual(actual2, digest)
            self.assertFalse(downloaded2)

            # Wrong SHA-256 fails closed and cleans up .part file.
            bad_dest = root / "out" / "bad.bin"
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                setup_assets.download_verified_file(
                    url, bad_dest, expected_sha256="0" * 64
                )
            self.assertFalse(bad_dest.exists())
            self.assertFalse(bad_dest.with_name("bad.bin.part").exists())

            # Unsupported scheme is rejected before opening.
            with self.assertRaisesRegex(ValueError, "Unsupported download URL scheme"):
                setup_assets.download_verified_file("ftp://example.invalid/a.bin", bad_dest)

    def test_safe_extract_zip_blocks_zip_slip_and_symlinks(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            dest = root / "extract"

            # Path traversal entry must be rejected before writing anything.
            evil_zip = root / "evil.zip"
            with zipfile.ZipFile(evil_zip, "w") as zf:
                zf.writestr("safe/ok.txt", "hello")
                zf.writestr("../escape.txt", "boom")
            with self.assertRaisesRegex(ValueError, "Unsafe zip path traversal"):
                setup_assets.safe_extract_zip(evil_zip, dest)
            self.assertFalse((dest / "safe" / "ok.txt").exists())
            self.assertFalse((root / "escape.txt").exists())

            # Unix symlink entry must be rejected.
            sym_zip = root / "sym.zip"
            with zipfile.ZipFile(sym_zip, "w") as zf:
                info = zipfile.ZipInfo("link.txt")
                info.external_attr = (0o120777 << 16)
                zf.writestr(info, "/etc/passwd")
            with self.assertRaisesRegex(ValueError, "symlink"):
                setup_assets.safe_extract_zip(sym_zip, dest)

            # Good archive preserves existing README.md unless force=True.
            good_zip = root / "good.zip"
            with zipfile.ZipFile(good_zip, "w") as zf:
                zf.writestr("build/freed_v2_0_0/model/model.mknnue", b"nnue-bytes")
                zf.writestr("README.md", "archive-readme")
            dest.mkdir(parents=True, exist_ok=True)
            (dest / "README.md").write_text("local-readme", encoding="utf-8")

            extracted = setup_assets.safe_extract_zip(good_zip, dest, force=False)
            self.assertEqual(len(extracted), 1)
            self.assertEqual((dest / "README.md").read_text(encoding="utf-8"), "local-readme")
            self.assertEqual(
                (dest / "build/freed_v2_0_0/model/model.mknnue").read_bytes(),
                b"nnue-bytes",
            )

            setup_assets.safe_extract_zip(good_zip, dest, force=True)
            self.assertEqual((dest / "README.md").read_text(encoding="utf-8"), "archive-readme")

    def test_join_tb6_parts_verifies_sha256_and_fails_closed_on_tamper(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tb_dir = Path(tmp) / "build"
            tb_dir.mkdir()
            chunks = (b"PART-ONE-" * 100, b"PART-TWO-" * 100, b"PART-THREE-" * 100)
            combined = b"".join(chunks)
            expected_sha = _sha256_bytes(combined)

            for name, data in zip(setup_assets.TB6_PARTS, chunks):
                (tb_dir / name).write_bytes(data)

            # Corrupt hash must fail closed and leave no final or .part file.
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                setup_assets.join_tb6_parts(tb_dir, expected_sha256="F" * 64)
            self.assertFalse((tb_dir / setup_assets.TB6_FILENAME).exists())
            self.assertFalse((tb_dir / (setup_assets.TB6_FILENAME + ".part")).exists())

            # Matching hash assembles cleanly and supports --remove-parts.
            buf = io.StringIO()
            dest, actual_sha = setup_assets.join_tb6_parts(
                tb_dir,
                expected_sha256=expected_sha,
                remove_parts=True,
                output=buf,
            )
            self.assertEqual(actual_sha, expected_sha)
            self.assertEqual(dest.read_bytes(), combined)
            for name in setup_assets.TB6_PARTS:
                self.assertFalse((tb_dir / name).exists())

            # Re-running without --force validates existing file and succeeds.
            dest2, actual_sha2 = setup_assets.join_tb6_parts(
                tb_dir, expected_sha256=expected_sha, output=buf
            )
            self.assertEqual(dest2, dest)
            self.assertEqual(actual_sha2, expected_sha)

    def test_verify_installed_assets_passes_and_detects_tamper(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "config").mkdir()
            (root / "releases" / "test").mkdir(parents=True)
            (root / "build" / "cpuid").mkdir(parents=True)
            (root / "build" / "model").mkdir(parents=True)
            (root / "build" / "search").mkdir(parents=True)

            rules_bytes = b'{"name":"project"}\n'
            cpuid_bytes = b"cpuid-dll"
            model_bytes = b"nnue-model"
            dll_bytes = b"native-dll"
            tb4_bytes = b"tb4-compact-data"

            (root / "RULESET.json").write_bytes(rules_bytes)
            (root / "build/cpuid/makhos_cpuid.dll").write_bytes(cpuid_bytes)
            (root / "build/model/model.mknnue").write_bytes(model_bytes)
            (root / "build/search/native.dll").write_bytes(dll_bytes)
            (root / "build/tb4_np80.compact.bin").write_bytes(tb4_bytes)

            manifest = {
                "release_id": "test-rel",
                "rules_sha256": _sha256_bytes(rules_bytes),
                "cpuid_helper": {
                    "path": "build/cpuid/makhos_cpuid.dll",
                    "sha256": _sha256_bytes(cpuid_bytes),
                },
                "profiles": {
                    "nnue": {
                        "nnue_model": "build/model/model.mknnue",
                        "nnue_model_sha256": _sha256_bytes(model_bytes),
                        "native_library_variants": {
                            "x86-64": {
                                "path": "build/search/native.dll",
                                "sha256": _sha256_bytes(dll_bytes),
                            }
                        },
                    }
                },
                "tablebases": [
                    {
                        "path": "build/tb4_np80.compact.bin",
                        "bytes": len(tb4_bytes),
                        "sha256": _sha256_bytes(tb4_bytes),
                    }
                ],
            }
            manifest_path = root / "releases/test/manifest.json"
            manifest_bytes = json.dumps(manifest).encode("utf-8")
            manifest_path.write_bytes(manifest_bytes)
            (root / "config/gui_release.json").write_text(
                json.dumps({
                    "manifest": "releases/test/manifest.json",
                    "manifest_sha256": _sha256_bytes(manifest_bytes),
                }),
                encoding="utf-8",
            )

            ok_report = setup_assets.verify_installed_assets(root, full_tb_hash=True)
            self.assertTrue(ok_report["ok"], ok_report)
            self.assertEqual(ok_report["errors"], [])
            self.assertEqual(ok_report["missing"], [])

            # Tamper 1 byte in model and confirm fail-closed error.
            (root / "build/model/model.mknnue").write_bytes(b"nnue-modeX")
            bad_report = setup_assets.verify_installed_assets(root, full_tb_hash=True)
            self.assertFalse(bad_report["ok"])
            self.assertTrue(
                any("model.mknnue" in err for err in bad_report["errors"]),
                bad_report,
            )

    def test_cli_setup_dry_run_and_local_mirror_end_to_end(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            mirror = root / "mirror"
            dest = root / "dest"
            mirror.mkdir()

            # Build fake bundle zip + book in local mirror with matching SHA-256 overrides.
            bundle_zip = mirror / "Freed-v2.0.0-win-x64-universal.zip"
            with zipfile.ZipFile(bundle_zip, "w") as zf:
                zf.writestr("build/freed_v2_0_0/model/model.mknnue", b"synthetic-nnue")
            book_bytes = b"synthetic-opening-book"
            book_file = mirror / "Freed-v2.0.0-doe-opening-book.mkbook.gz"
            book_file.write_bytes(book_bytes)

            patched_assets = {
                "bundle": setup_assets.ReleaseAsset(
                    key="bundle",
                    filename=bundle_zip.name,
                    sha256=_sha256_bytes(bundle_zip.read_bytes()),
                    size_bytes=bundle_zip.stat().st_size,
                    description="test bundle",
                    extract_subdir="",
                ),
                "book": setup_assets.ReleaseAsset(
                    key="book",
                    filename=book_file.name,
                    sha256=_sha256_bytes(book_bytes),
                    size_bytes=len(book_bytes),
                    description="test book",
                    extract_subdir=None,
                ),
            }

            with patch.dict(setup_assets.RELEASE_ASSETS, patched_assets, clear=True):
                # Dry-run writes nothing.
                dry_out = io.StringIO()
                with redirect_stdout(dry_out):
                    rc_dry = main([
                        "setup", "--all", "--dry-run",
                        "--dest", str(dest),
                        "--base-url", mirror.as_uri(),
                    ])
                self.assertEqual(rc_dry, 0)
                self.assertIn("[dry-run]", dry_out.getvalue())
                self.assertFalse(dest.exists())

                # Real run fetches, verifies, and extracts both assets.
                run_out = io.StringIO()
                with redirect_stdout(run_out):
                    rc = main([
                        "setup", "--all",
                        "--dest", str(dest),
                        "--base-url", mirror.as_uri(),
                    ])
                self.assertEqual(rc, 0)
                self.assertIn("[ok]", run_out.getvalue())
                self.assertEqual(
                    (dest / "build/freed_v2_0_0/model/model.mknnue").read_bytes(),
                    b"synthetic-nnue",
                )
                self.assertEqual(
                    (dest / "build" / book_file.name).read_bytes(),
                    book_bytes,
                )


if __name__ == "__main__":
    unittest.main()
