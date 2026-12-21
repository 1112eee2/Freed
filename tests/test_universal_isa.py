"""Tests for Freed Universal Multi-ISA CPUID detection, manifest selection & provenance."""
from __future__ import annotations

import ctypes
import hashlib
import io
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from makhos import cli, engine_manager, uci
from makhos.gui_release import (
    ISA_ENV_VAR,
    ISA_TIERS,
    detect_host_isa_tier,
    load_release,
)
from makhos.search import Engine
from tests._native_test_helpers import (
    find_c_compiler,
    find_clang,
    native_shared_ext,
    posix_shared_compile_flags,
    repo_root,
    unload_cdll,
)

PROJECT_ROOT = repo_root()
ORCHESTRATOR = PROJECT_ROOT / "tools" / "build" / "build_orchestrator.ps1"

# Feature bits matching native/makhos_cpuid.c
FEAT_SSE41         = 1 << 0
FEAT_POPCNT        = 1 << 1
FEAT_V2_MISC       = 1 << 2
FEAT_AVX           = 1 << 3
FEAT_FMA           = 1 << 4
FEAT_AVX2          = 1 << 5
FEAT_BMI1          = 1 << 6
FEAT_BMI2          = 1 << 7
FEAT_FAST_BMI2     = 1 << 8
FEAT_LZCNT         = 1 << 9
FEAT_MOVBE         = 1 << 10
FEAT_AVXVNNI       = 1 << 11
FEAT_AVX512F       = 1 << 12
FEAT_AVX512DQ      = 1 << 13
FEAT_AVX512CD      = 1 << 14
FEAT_AVX512BW      = 1 << 15
FEAT_AVX512VL      = 1 << 16
FEAT_AVX512VNNI    = 1 << 17
FEAT_AMD_SLOW_PEXT = 1 << 18


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _unload_cdll(lib: ctypes.CDLL) -> None:
    unload_cdll(lib)


class CpuidHelperNativeTests(unittest.TestCase):
    """Compile and exercise native/makhos_cpuid.c directly via build_orchestrator or POSIX CC."""

    build_dir: Path | None = None
    cpuid_dll: Path | None = None

    @classmethod
    def setUpClass(cls) -> None:
        cls.build_dir = PROJECT_ROOT / "build" / f"_test_cpuid_{os.getpid()}"
        if sys.platform == "win32":
            if find_clang() is None or not ORCHESTRATOR.is_file():
                raise unittest.SkipTest("Windows LLVM Clang and build_orchestrator required")
            ps_exe = shutil.which("pwsh") or "powershell"
            result = subprocess.run(
                [
                    ps_exe,
                    "-NoProfile",
                    "-ExecutionPolicy",
                    "Bypass",
                    "-File",
                    str(ORCHESTRATOR),
                    "-Variant",
                    "cpuid",
                    "-OutputDirectory",
                    str(cls.build_dir),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            if result.returncode != 0:
                raise AssertionError(f"cpuid build failed:\n{result.stdout}\n{result.stderr}")
            cls.cpuid_dll = cls.build_dir / "makhos_cpuid.dll"
        else:
            compiler = find_c_compiler()
            if compiler is None:
                raise unittest.SkipTest("a C compiler is required to build makhos_cpuid")
            cls.build_dir.mkdir(parents=True, exist_ok=True)
            cls.cpuid_dll = cls.build_dir / f"makhos_cpuid{native_shared_ext()}"
            result = subprocess.run(
                [
                    compiler,
                    "-O2",
                    "-std=c17",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-shared",
                    *posix_shared_compile_flags(),
                    str(PROJECT_ROOT / "native" / "makhos_cpuid.c"),
                    "-o",
                    str(cls.cpuid_dll),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            if result.returncode != 0:
                raise AssertionError(f"cpuid build failed:\n{result.stdout}\n{result.stderr}")

    @classmethod
    def tearDownClass(cls) -> None:
        if cls.build_dir is not None and cls.build_dir.exists():
            shutil.rmtree(cls.build_dir, ignore_errors=True)

    def test_cpuid_live_and_feature_tier_matrix(self) -> None:
        assert self.cpuid_dll is not None and self.cpuid_dll.is_file()
        lib = ctypes.CDLL(str(self.cpuid_dll))
        try:
            lib.makhos_cpuid_api_version.argtypes = []
            lib.makhos_cpuid_api_version.restype = ctypes.c_int
            lib.makhos_cpu_features.argtypes = []
            lib.makhos_cpu_features.restype = ctypes.c_uint32
            lib.makhos_detect_isa_tier.argtypes = []
            lib.makhos_detect_isa_tier.restype = ctypes.c_char_p
            lib.makhos_detect_isa_tier_from_features.argtypes = [ctypes.c_uint32]
            lib.makhos_detect_isa_tier_from_features.restype = ctypes.c_char_p

            self.assertEqual(lib.makhos_cpuid_api_version(), 1)
            live_tier = lib.makhos_detect_isa_tier().decode("ascii")
            tier_of = lambda mask: lib.makhos_detect_isa_tier_from_features(mask).decode("ascii")

            if platform.machine().lower() in ("arm64", "aarch64"):
                self.assertIn(live_tier, ("arm64-dotprod", "arm64-neon"))
                self.assertEqual(tier_of(0), "arm64-neon")
                self.assertEqual(tier_of(1 << 19), "arm64-neon")
                self.assertEqual(tier_of((1 << 19) | (1 << 20)), "arm64-dotprod")
                return

            self.assertIn(live_tier, ISA_TIERS)

            v2 = FEAT_SSE41 | FEAT_POPCNT | FEAT_V2_MISC
            avx2 = v2 | FEAT_AVX | FEAT_FMA | FEAT_AVX2 | FEAT_BMI1 | FEAT_LZCNT | FEAT_MOVBE
            bmi2 = avx2 | FEAT_BMI2 | FEAT_FAST_BMI2
            zen2_slow_pext = avx2 | FEAT_BMI2 | FEAT_AMD_SLOW_PEXT
            avxvnni = bmi2 | FEAT_AVXVNNI
            avx512vnni = (
                bmi2
                | FEAT_AVX512F
                | FEAT_AVX512DQ
                | FEAT_AVX512CD
                | FEAT_AVX512BW
                | FEAT_AVX512VL
                | FEAT_AVX512VNNI
            )
            plain_avx512_no_vnni = avx512vnni & ~FEAT_AVX512VNNI

            self.assertEqual(tier_of(0), "x86-64")
            self.assertEqual(tier_of(FEAT_SSE41), "x86-64")
            self.assertEqual(tier_of(v2), "sse41-popcnt")
            self.assertEqual(tier_of(avx2), "avx2")
            # Zen 1/2 slow PEXT MUST fall back to avx2 (not bmi2).
            self.assertEqual(tier_of(zen2_slow_pext), "avx2")
            self.assertEqual(tier_of(bmi2), "bmi2")
            self.assertEqual(tier_of(avxvnni), "avxvnni")
            # Plain AVX-512 without VNNI must NOT select avx512vnni.
            self.assertEqual(tier_of(plain_avx512_no_vnni), "bmi2")
            self.assertEqual(tier_of(avx512vnni), "avx512vnni")
        finally:
            _unload_cdll(lib)


class UniversalReleaseDispatchTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.pointer = self.root / "pointer.json"
        self.manifest = self.root / "manifest.json"
        self.model = self.root / "model.mknnue"
        self.model.write_bytes(b"frozen model bytes")
        (self.root / "RULESET.json").write_bytes(b"frozen rules")
        self.cpuid = self.root / "makhos_cpuid.dll"
        self.cpuid.write_bytes(b"dummy cpuid helper")

        self.search_files: dict[str, Path] = {}
        self.endgame_files: dict[str, Path] = {}
        search_variants: dict[str, dict[str, str]] = {}
        endgame_variants: dict[str, dict[str, str]] = {}
        for tier in ("x86-64", "sse41-popcnt", "avx2", "bmi2", "avxvnni", "avx512vnni"):
            s_path = self.root / f"search_{tier}.dll"
            e_path = self.root / f"endgame_{tier}.dll"
            s_bytes = f"search-payload-{tier}".encode("ascii")
            e_bytes = f"endgame-payload-{tier}".encode("ascii")
            s_path.write_bytes(s_bytes)
            e_path.write_bytes(e_bytes)
            self.search_files[tier] = s_path
            self.endgame_files[tier] = e_path
            search_variants[tier] = {"path": s_path.name, "sha256": _sha256_bytes(s_bytes)}
            endgame_variants[tier] = {"path": e_path.name, "sha256": _sha256_bytes(e_bytes)}

        nnue_profile = {
            "native_library": "search_x86-64.dll",
            "native_library_sha256": search_variants["x86-64"]["sha256"],
            "native_library_variants": search_variants,
            "native_endgame_library": "endgame_x86-64.dll",
            "native_endgame_library_sha256": endgame_variants["x86-64"]["sha256"],
            "native_endgame_library_variants": endgame_variants,
            "nnue_model": "model.mknnue",
            "nnue_model_sha256": _sha256_bytes(self.model.read_bytes()),
            "nnue_enabled": True,
            "native_search_abi": 5,
            "nnue_feature_abi": "thai-makhos-pair-921-v3",
        }
        hce_profile = {
            "native_library": "search_x86-64.dll",
            "native_library_sha256": search_variants["x86-64"]["sha256"],
            "nnue_model": None,
            "nnue_model_sha256": None,
            "nnue_enabled": False,
            "native_search_abi": 5,
            "nnue_feature_abi": None,
        }
        self.bundle = {
            "format": "thai-makhos-gui-release-v1",
            "release_id": "universal-test",
            "cpuid_helper": {
                "path": self.cpuid.name,
                "sha256": _sha256_bytes(self.cpuid.read_bytes()),
            },
            "profiles": {"nnue": nnue_profile, "hce": hce_profile},
            "rules_sha256": _sha256_bytes((self.root / "RULESET.json").read_bytes()),
            "settings": {"threads": 12, "hash_mb_total": 512},
            "tablebases": [],
        }
        self.publish()

    def publish(self) -> None:
        self.manifest.write_text(json.dumps(self.bundle), encoding="utf-8")
        self.pointer.write_text(
            json.dumps(
                {
                    "format": "thai-makhos-gui-release-pointer-v1",
                    "manifest": "manifest.json",
                    "profile": "nnue",
                    "manifest_sha256": _sha256_bytes(self.manifest.read_bytes()),
                }
            ),
            encoding="utf-8",
        )

    def load(self, **kwargs):
        return load_release(self.pointer, root=self.root, **kwargs)

    def test_auto_selects_detected_tier_and_matching_endgame(self) -> None:
        with patch.dict(os.environ, {}, clear=False):
            os.environ.pop(ISA_ENV_VAR, None)
            with patch("makhos.gui_release.detect_host_isa_tier", return_value="bmi2") as detect:
                rel = self.load()
        detect.assert_called_once_with(self.cpuid.resolve())
        self.assertEqual(rel["selected_isa_tier"], "bmi2")
        self.assertEqual(rel["detected_host_isa_tier"], "bmi2")
        self.assertEqual(rel["native_library"], self.search_files["bmi2"].resolve())
        self.assertEqual(rel["native_endgame_library"], self.endgame_files["bmi2"].resolve())

    def test_auto_fallback_walks_down_hierarchy_without_promoting(self) -> None:
        # Remove avx512vnni & avxvnni from variants: host avx512vnni -> bmi2.
        del self.bundle["profiles"]["nnue"]["native_library_variants"]["avx512vnni"]
        del self.bundle["profiles"]["nnue"]["native_library_variants"]["avxvnni"]
        self.publish()
        with patch.dict(os.environ, {}, clear=False):
            os.environ.pop(ISA_ENV_VAR, None)
            with patch("makhos.gui_release.detect_host_isa_tier", return_value="avx512vnni"):
                rel = self.load()
        self.assertEqual(rel["selected_isa_tier"], "bmi2")
        self.assertEqual(rel["native_library"], self.search_files["bmi2"].resolve())

        # Host avx2 (Zen 2 slow-PEXT) must NEVER pick bmi2 even if avx2 is removed -> sse41-popcnt.
        del self.bundle["profiles"]["nnue"]["native_library_variants"]["avx2"]
        self.publish()
        with patch.dict(os.environ, {}, clear=False):
            os.environ.pop(ISA_ENV_VAR, None)
            with patch("makhos.gui_release.detect_host_isa_tier", return_value="avx2"):
                rel2 = self.load()
        self.assertEqual(rel2["selected_isa_tier"], "sse41-popcnt")

    def test_selective_sha256_only_verifies_selected_variant_and_cpuid_helper(self) -> None:
        # Corrupt an unselected tier (avx512vnni) -> loading bmi2 succeeds.
        self.search_files["avx512vnni"].write_bytes(b"corrupted unselected tier")
        self.endgame_files["avx512vnni"].write_bytes(b"corrupted unselected endgame")
        with patch.dict(os.environ, {}, clear=False):
            os.environ.pop(ISA_ENV_VAR, None)
            with patch("makhos.gui_release.detect_host_isa_tier", return_value="bmi2"):
                rel = self.load()
        self.assertEqual(rel["selected_isa_tier"], "bmi2")

        # Corrupt the selected tier -> fails closed.
        self.search_files["bmi2"].write_bytes(b"tampered bmi2")
        with patch("makhos.gui_release.detect_host_isa_tier", return_value="bmi2"):
            with self.assertRaisesRegex(ValueError, "native_library checksum mismatch"):
                self.load()

    def test_tampered_cpuid_helper_fails_closed_before_loading(self) -> None:
        self.cpuid.write_bytes(b"tampered cpuid")
        with patch("makhos.gui_release.detect_host_isa_tier") as detect:
            with self.assertRaisesRegex(ValueError, "cpuid_helper checksum mismatch"):
                self.load()
        detect.assert_not_called()

    def test_cpuid_helper_path_escape_fails_closed(self) -> None:
        self.bundle["cpuid_helper"]["path"] = "../outside_cpuid.dll"
        self.publish()
        with self.assertRaisesRegex(ValueError, "escapes"):
            self.load()

    def test_explicit_isa_override_and_env_precedence(self) -> None:
        with patch.dict(os.environ, {ISA_ENV_VAR: "sse41-popcnt"}, clear=False):
            rel_env = self.load()
            self.assertEqual(rel_env["selected_isa_tier"], "sse41-popcnt")
            self.assertEqual(rel_env["native_library"], self.search_files["sse41-popcnt"].resolve())

            # Explicit argument beats FREED_ISA_TIER env var.
            rel_cli = self.load(isa_tier="avx2")
            self.assertEqual(rel_cli["selected_isa_tier"], "avx2")
            self.assertEqual(rel_cli["native_library"], self.search_files["avx2"].resolve())

        with self.assertRaisesRegex(ValueError, "Requested ISA tier 'bogus'"):
            self.load(isa_tier="bogus")

    def test_legacy_hce_profile_without_variants_remains_compatible(self) -> None:
        with patch.dict(os.environ, {}, clear=False):
            os.environ.pop(ISA_ENV_VAR, None)
            rel = self.load(profile="hce")
        self.assertIsNone(rel["selected_isa_tier"])
        self.assertEqual(rel["native_library"], self.search_files["x86-64"].resolve())
        with self.assertRaisesRegex(ValueError, "requires a release with native_library_variants"):
            self.load(profile="hce", isa_tier="avx2")

    def test_provenance_records_selected_isa_tier_and_cli_forwards_isa(self) -> None:
        fake_release = {
            "release_id": "universal-test",
            "manifest_sha256": "A" * 64,
            "selected_isa_tier": "bmi2",
        }
        engine = Engine()
        with patch.object(engine_manager, "GUI_RELEASE", fake_release), patch.object(
            engine_manager,
            "GLOBAL_ENGINE_PROVENANCE",
            {"native_library": "search_bmi2.dll", "native_library_sha256": "B" * 64},
        ):
            prov = engine_manager.engine_search_provenance(engine)
        self.assertEqual(prov["selected_isa_tier"], "bmi2")
        self.assertEqual(prov["native_library_sha256"], "B" * 64)

        with self.assertRaisesRegex(ValueError, "explicit native files or a release"):
            engine_manager.configure_engine_release(
                native_library=self.search_files["bmi2"], isa_tier="bmi2"
            )

        args_uci = cli.build_parser().parse_args(["uci", "--isa", "avx2"])
        self.assertEqual(args_uci.isa, "avx2")

        with patch.object(engine_manager, "configure_engine_release", return_value=None) as cfg, patch.object(
            engine_manager, "close_global_engine"
        ):
            rc = uci.run_protocol(io.StringIO("quit\n"), io.StringIO(), isa_tier="avx2")
        self.assertEqual(rc, 0)
        self.assertEqual(cfg.call_args.kwargs["isa_tier"], "avx2")


class PortabilityAndThreadCapTests(unittest.TestCase):
    def test_native_library_suffix_and_name_cross_platform(self) -> None:
        from makhos.native import native_library_name, native_library_suffix

        self.assertEqual(native_library_suffix("win32"), ".dll")
        self.assertEqual(native_library_suffix("linux"), ".so")
        self.assertEqual(native_library_suffix("darwin"), ".dylib")
        self.assertEqual(native_library_name("makhos_native", "win32"), "makhos_native.dll")
        self.assertEqual(native_library_name("makhos_native", "linux"), "makhos_native.so")
        self.assertEqual(native_library_name("makhos_native", "darwin"), "makhos_native.dylib")

    def test_clockless_directory_resolves_git_worktree_without_hardcoded_drive(self) -> None:
        from makhos.native_clockless import _shared_clockless_directory

        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            main_repo = base / "main_repo"
            wt = base / "worktree_x"
            (main_repo / ".git" / "worktrees" / "worktree_x").mkdir(parents=True)
            wt.mkdir()
            (wt / ".git").write_text(
                f"gitdir: {main_repo / '.git' / 'worktrees' / 'worktree_x'}\n",
                encoding="utf-8",
            )
            self.assertEqual(
                _shared_clockless_directory(wt),
                main_repo.resolve() / "build" / "tb_clockless_v2",
            )
            standalone = base / "standalone"
            standalone.mkdir()
            self.assertEqual(
                _shared_clockless_directory(standalone),
                standalone / "build" / "tb_clockless_v2",
            )

    def test_max_parallel_native_threads_bounds(self) -> None:
        from makhos.parallel_native import MAX_PARALLEL_NATIVE_THREADS

        self.assertGreaterEqual(MAX_PARALLEL_NATIVE_THREADS, 12)
        self.assertLessEqual(MAX_PARALLEL_NATIVE_THREADS, 1024)
        self.assertEqual(MAX_PARALLEL_NATIVE_THREADS, min(1024, max(12, os.cpu_count() or 12)))


if __name__ == "__main__":
    unittest.main()
