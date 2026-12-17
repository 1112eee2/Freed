"""Unit tests for makhos.engine_manager."""

import unittest
from unittest.mock import Mock, patch

import makhos.engine_manager as em


class EngineManagerTests(unittest.TestCase):

    def tearDown(self) -> None:
        em.close_global_engine()

    def test_engine_manager_exposes_canonical_constants(self) -> None:
        self.assertEqual(em.DEFAULT_ENGINE_THREADS, 1)
        self.assertEqual(em.DEFAULT_ENGINE_HASH_MB, 64)
        self.assertEqual(em.GUI_SEARCH_DEPTH, 64)
        self.assertIn("project", em.RULE_PROFILES)
        self.assertIn("external-no-repetition", em.RULE_PROFILES)
        self.assertIn("invincible2", em.RULE_PROFILES)

    def test_reconfiguration_preserves_engine_identity(self) -> None:
        em.close_global_engine()
        engine_1 = em.get_default_engine(threads=1, hash_mb=16)
        with patch("makhos.engine_manager._create_native_search") as mock_create:
            mock_search = Mock()
            mock_search.abi_version = 5
            mock_search.allocated_hash_mb = 32
            mock_create.return_value = mock_search
            engine_2 = em.get_default_engine(threads=2, hash_mb=32)

        self.assertIs(engine_1, engine_2)
        self.assertIs(em.GLOBAL_ENGINE, engine_1)

    def test_closing_engine_cleans_resources_and_resets_state(self) -> None:
        em.get_default_engine(threads=1, hash_mb=16)
        self.assertIsNotNone(em.GLOBAL_ENGINE)
        em.close_global_engine()
        self.assertIsNone(em.GLOBAL_ENGINE)
        self.assertIsNone(em.GLOBAL_ENGINE_CONFIG)
        self.assertIsNone(em.GLOBAL_ENGINE_PROVENANCE)


if __name__ == "__main__":
    unittest.main()
