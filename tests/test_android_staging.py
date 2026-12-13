"""Check profile matching and the exact update files staged for Android."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

from launcher.game_profiles import identify_elf, PROFILES, UPDATE_102_LANGUAGES
from launcher.paths import EXPECTED_ELF_SHA256

spec = importlib.util.spec_from_file_location("android_stage", Path(__file__).resolve().parents[1] / "android/stage-runtime.py")
stage = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stage)


class AndroidStagingTests(unittest.TestCase):
    def test_region_banks_and_apk_identity(self):
        profile = identify_elf(EXPECTED_ELF_SHA256)
        with tempfile.TemporaryDirectory() as tmp:
            dist = Path(tmp)
            rt = dist / "runtime"
            for name in ("disc/PS3_GAME/PARAM.SFO", "dev_flash/sys/external/flashATRAC.pic", "EBOOT.elf"):
                path = rt / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"fixture")
            for title, languages in UPDATE_102_LANGUAGES.items():
                with self.subTest(title=title):
                    banks = rt / "dev_hdd0/game" / title / "USRDIR/Patched"
                    banks.mkdir(parents=True)
                    expected = {banks / (lang + ext) for lang in ("GLOBAL", *languages)
                                for ext in (".EDAT", "SCRIPTS.SDAT")}
                    for bank in expected:
                        bank.write_bytes(b"x")
                    (banks / "unrelated.dat").touch()
                    with patch.object(stage, "title_id", return_value=title), patch.object(stage, "identify", return_value=profile):
                        entries, size, _ = stage.validate(dist)
                        self.assertEqual(set(entries[3:]), expected)
                        self.assertEqual(size, 3 * len(b"fixture") + len(expected))
                        next(iter(expected)).unlink()
                        with self.assertRaises(FileNotFoundError):
                            stage.validate(dist)
            apk = dist / "game.apk"
            marker = {"family": profile.adapter_family, "elf_sha256": profile.elf_sha256}
            with ZipFile(apk, "w") as archive:
                archive.writestr("assets/game-generation.json", json.dumps(marker))
            stage.check_apk(apk, profile)
            other = next(p for p in PROFILES
                         if p.adapter_family == "quizworld-eu100")
            with self.assertRaisesRegex(ValueError, "different game executables"):
                stage.check_apk(apk, other)
            with ZipFile(apk, "w"):
                pass
            with self.assertRaisesRegex(ValueError, "no 1.02"):
                stage.check_apk(apk, profile)
            stage.check_apk(apk, other)

    def test_package_per_family(self):
        packages = {profile.adapter_family: stage.package_for(profile) for profile in PROFILES}
        self.assertEqual(packages["quizworld-eu100"], "org.buzzrecomp.game")
        self.assertEqual(packages["quizworld-us100"], "org.buzzrecomp.game.us100")
        self.assertEqual(packages[stage.UPDATE_FAMILY], "org.buzzrecomp.game.update102")
