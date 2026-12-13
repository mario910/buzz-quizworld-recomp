"""Synthetic cross-region identities and generated-image alias safety."""
import hashlib
import runpy
from pathlib import Path
from types import SimpleNamespace
import tempfile
import unittest

from launcher.game_profiles import PROFILES, identify, identify_elf
from tools.codegen.disc100_profiles import (EU100_SHA256, US100_SHA256,
                                   US_EMBEDDED_ALIASES, canonicalize_embedded, extra_disc_entries,
                                   DISC100_ENTRY_PROFILES)


class DiscProfileTests(unittest.TestCase):
    def test_continuations_are_bound_to_program_content_not_disc_offset(self):
        blob = bytes(16) + b'\x40\x80\x20\x10' + bytes(12)
        profiles = {'role': (hashlib.sha256(blob).hexdigest(), ((16, 0x40802010),))}
        self.assertEqual(extra_disc_entries('role', blob, 32, profiles=profiles), (16,))
        # A changed byte outside the entry must still invalidate the program.
        with self.assertRaisesRegex(ValueError, 'Unreviewed'):
            extra_disc_entries('role', blob[:-1] + b'1', 32, profiles=profiles)
        for bound in (0, 16, 19):
            with self.assertRaises(ValueError):
                extra_disc_entries('role', blob, bound, profiles=profiles)
        for entry in ((16, 0), (17, 0x40802010), (32, 0)):
            bad = {'role': (hashlib.sha256(blob).hexdigest(), (entry,))}
            with self.assertRaises(ValueError):
                extra_disc_entries('role', blob, 32, profiles=bad)
        self.assertEqual(extra_disc_entries('unprofiled', blob, 32), ())
        self.assertEqual(len(DISC100_ENTRY_PROFILES), 7)
        self.assertIn('buzz_job_6eba', DISC100_ENTRY_PROFILES)
        self.assertIn('buzz_job_abe1', DISC100_ENTRY_PROFILES)

    def test_desktop_defaults_cover_every_supported_game(self):
        build = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/build-linux.py"))
        with self.assertRaisesRegex(ValueError, "No reviewed ARM64 adapters"):
            build["macos_build_defaults"](SimpleNamespace(adapter_family="unknown"))
        for profile in PROFILES:
            with self.subTest(profile=profile.key):
                defaults = build["linux_build_defaults"](profile)
                for option in ("native_jobs", "renderer_cpu", "renderer_bundle", "dma_diagnostics_optin"):
                    self.assertTrue(defaults[option])
                self.assertTrue(defaults["media_cpu"])
                self.assertTrue(defaults["audio_x86_rtz"])
                for option in ("geometry_cpu", "image39_native"):
                    self.assertTrue(defaults[option])
                disc = profile.adapter_family in ("quizworld-eu100", "quizworld-us100")
                mac = build["macos_build_defaults"](profile)
                self.assertTrue(mac["arm64_native"] and mac["renderer_cpu"])
                self.assertTrue(mac["renderer_bundle"])
                for option in ("arm64_animation", "media_cpu", "geometry_cpu"):
                    self.assertTrue(mac[option])
                self.assertEqual(mac["image39_native"], disc)

    def test_regions_and_families_are_not_interchangeable(self):
        us = identify("BCUS98209", US100_SHA256)
        self.assertTrue(us.buildable)
        self.assertEqual(us.adapter_family, "quizworld-us100")
        self.assertEqual(identify_elf(US100_SHA256), us)
        self.assertEqual(dict(us.runtime_defaults)["BUZZ_NATIVE_COMPLETION"], "2")
        self.assertEqual(us.compiler_options(), identify("BCES00647", EU100_SHA256).compiler_options())
        for title, digest in (("BCUS98209", EU100_SHA256), ("BCES00647", US100_SHA256),
                              ("BCUS98209", "0" * 64)):
            with self.assertRaises(ValueError):
                identify(title, digest)

    def test_aliases_verify_every_blob_before_mutating_anything(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "actual1.elf").write_bytes(b"synthetic1")
            (root / "actual2.elf").write_bytes(b"synthetic2")
            aliases = [("actual1.elf", "role1.elf", hashlib.sha256(b"synthetic1").hexdigest()),
                       ("actual2.elf", "role2.elf", "0" * 64)]
            with self.assertRaisesRegex(ValueError, "differs"):
                canonicalize_embedded(root, aliases)
            self.assertTrue((root / "actual1.elf").is_file())
            self.assertFalse((root / "role1.elf").exists())
            aliases[1] = ("actual2.elf", "role2.elf", hashlib.sha256(b"synthetic2").hexdigest())
            evidence = canonicalize_embedded(root, aliases)
            self.assertEqual(len(evidence), 2)
            self.assertEqual((root / "role2.elf").read_bytes(), b"synthetic2")
            self.assertFalse((root / "actual1.elf").exists())

    def test_alias_paths_collisions_and_duplicate_roles_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            digest = hashlib.sha256(b"synthetic").hexdigest()
            (root / "actual.elf").write_bytes(b"synthetic")
            (root / "role.elf").write_bytes(b"keep")
            for aliases in ([("actual.elf", "role.elf", digest)],
                            [("../actual.elf", "new.elf", digest)],
                            [("actual.elf", "a.elf", digest), ("ACTUAL.ELF", "b.elf", digest)],
                            [("a.elf", "role.elf", digest), ("b.elf", "ROLE.ELF", digest)]):
                with self.assertRaises(ValueError):
                    canonicalize_embedded(root, aliases)
            self.assertEqual((root / "role.elf").read_bytes(), b"keep")
            self.assertEqual(len(US_EMBEDDED_ALIASES), 8)


if __name__ == "__main__":
    unittest.main()
