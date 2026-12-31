"""Profile admission and separate CMake child builds, without game data."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from games.check_profile import check
from launcher.game_profiles import PROFILES

TV = "83c333d44a36f2c6fc7b3f3dcf56df2ce7899b39ea5b89170205e831f441bab9"


def write_world(root, profile, **changes):
    report = dict(format="buzz-native-game-sources", version=1, family=profile.adapter_family,
                  title_id=profile.title_id, elf_sha256=profile.elf_sha256)
    report.update(changes)
    path = root / "analysis/game-generation.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(report))


class GameTargets(unittest.TestCase):
    def test_world_profiles(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for profile in PROFILES:
                with self.subTest(profile=profile.key):
                    write_world(root, profile)
                    self.assertEqual(check(profile.adapter_family, root), profile.title_id)
                    for mismatch in (dict(elf_sha256=TV), dict(title_id="BCES00305"),
                                     dict(family="quiztv-100"), dict(version=2)):
                        write_world(root, profile, **mismatch)
                        with self.assertRaises(ValueError):
                            check(profile.adapter_family, root)

    def test_tv(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            path = root / "probe.json"
            path.write_text(json.dumps(dict(elf_sha256=TV)))
            self.assertEqual(check("quiztv-100", root), "BCES00305")
            for family in ("quiztv-102", "other-100"):
                with self.assertRaises(ValueError):
                    check(family, root)
            for report in (dict(elf_sha256=TV, title_id="BCES00647"),
                           dict(elf_sha256=PROFILES[0].elf_sha256)):
                path.write_text(json.dumps(report))
                with self.assertRaises(ValueError):
                    check("quiztv-100", root)

    @unittest.skipUnless(shutil.which("cmake"), "requires CMake")
    def test_optimizer_sources(self):
        with tempfile.TemporaryDirectory(prefix="buzz inputs ") as tmp:
            root = Path(tmp).as_posix()
            report = Path(tmp) / "analysis/desktop-options.json"
            report.parent.mkdir()
            for item, valid in [(f"{root}/b.cpp", True), ("b.cpp", False),
                                (f"{root}/../other/b.cpp", False)]:
                with self.subTest(item=item):
                    arg = f"-DPORT_REGIONAL_PPU_SOURCES={root}/a.cpp;{item}"
                    report.write_text(json.dumps(dict(ok=True, cmake_options=[arg])))
                    result = subprocess.run(
                        ["cmake", f"-DBUZZ_NATIVE_GENERATION_DIR={root}", "-P",
                         str(ROOT / "games/quizworld/DesktopOptions.cmake")],
                        capture_output=True, text=True)
                    self.assertEqual(result.returncode == 0, valid, result.stderr)

    @unittest.skipUnless(shutil.which("cmake") and shutil.which("ninja"), "requires CMake and Ninja")
    def test_targets_and_reconfiguration(self):
        with tempfile.TemporaryDirectory(prefix="buzz builds ") as tmp:
            root = Path(tmp)
            build = root / "build"
            args = ["cmake", "-S", str(ROOT), "-B", str(build), "-G", "Ninja"]
            families = {p.adapter_family: p for p in PROFILES}
            for family, profile in families.items():
                write_world(root / family, profile)
                key = family.upper().replace("-", "_")
                args.append(f"-DBUZZ_{key}_DIR={root/family}")
            (root/"probe.json").write_text(json.dumps(dict(elf_sha256=TV)))
            args.append(f"-DBUZZ_QUIZTV_100_DIR={root}")
            subprocess.run(args, check=True, capture_output=True)
            targets = subprocess.check_output(["ninja", "-C", str(build), "-t", "targets", "all"], text=True)
            for name in (*families, "quiztv-100", "quiztv", "quizworld"):
                self.assertIn(name + ": phony", targets)
            commands = subprocess.check_output(
                ["ninja", "-C", str(build), "-t", "commands", "quiztv-100-configure"], text=True)
            self.assertIn("games/quiztv/port.cmake", commands.replace("\\", "/"))
            self.assertIn("port/recompiled", commands)
            self.assertNotIn("@INPUT@", commands)
            self.assertNotIn("BUZZ_RPCN", commands)
            write_world(root/"quizworld-us100", families["quizworld-eu100"])
            result = subprocess.run(args, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Invalid game profile", result.stderr)


if __name__ == "__main__":
    unittest.main()
