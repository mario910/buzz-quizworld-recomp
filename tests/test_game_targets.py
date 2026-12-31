"""Profile admission and separate CMake child builds, without game data."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from games.check_profile import check, describe, verify, verify_media, versions
from games.catalog import compare, discover, identify, profiles
from games.spu import registrations
from launcher.game_profiles import EU100, US100, UPDATE102, PROFILES, QUIZ_WORLD

PREP = os.environ.get("PORT_PREPARATION_EXECUTABLE") or shutil.which("BuzzPrepare")
TV = "83c333d44a36f2c6fc7b3f3dcf56df2ce7899b39ea5b89170205e831f441bab9"


def write_world(root, profile, **changes):
    report = dict(format="buzz-native-game-sources", version=1, family=profile.adapter_family,
                  title_id=profile.title_id, elf_sha256=profile.elf_sha256)
    report.update(changes)
    path = root / "analysis/game-generation.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(report))


class GameTargets(unittest.TestCase):
    @unittest.skipUnless(PREP, "BuzzPrepare unavailable")
    def test_native_catalog(self):
        def catalog(*args):
            return subprocess.check_output([PREP, "--catalog", *args])

        source = (ROOT / "config/game-profiles.json").read_text(encoding="utf-8")
        self.assertEqual(json.loads(catalog("list")), json.loads(source))
        report = json.loads(catalog("compare", "quizworld-eu100", "quizworld-us100"))
        self.assertEqual(len(report["matching_fingerprints"]), 24)
        self.assertFalse(report["same_media_bindings"])
        self.assertEqual(set(catalog("versions", "quizworld").decode().strip().split(";")),
                         {"eu100", "us100", "102-verified"})
        with self.assertRaises(subprocess.CalledProcessError):
            catalog("versions", "unknown")

    def test_executables_are_shared_across_editions(self):
        self.assertEqual(set(versions("quizworld")), {"eu100", "us100", "102-verified"})
        self.assertEqual(len(PROFILES), 12)
        self.assertEqual(len(QUIZ_WORLD.editions), 6)
        self.assertEqual(len(identify(UPDATE102.elf_sha256)), 6)
        self.assertEqual(len(identify(EU100.elf_sha256)), 5)
        self.assertEqual(len(identify(US100.elf_sha256)), 1)
        for edition in QUIZ_WORLD.editions:
            disc = US100 if edition.title_id == "BCUS98209" else EU100
            self.assertIs(QUIZ_WORLD.resolve(edition.title_id, disc.elf_sha256)[1], disc)
            self.assertIs(QUIZ_WORLD.resolve(edition.title_id, UPDATE102.elf_sha256)[1], UPDATE102)
        self.assertIn("AU", QUIZ_WORLD.resolve("BCES00440", EU100.elf_sha256)[0].regions)
        with self.assertRaises(ValueError):
            identify(US100.elf_sha256, "BCES00647")

    def test_program_identity_is_independent_of_ppu_and_slot(self):
        report = compare(EU100.adapter_family, US100.adapter_family)
        self.assertFalse(report["same_media_bindings"])
        self.assertEqual(len(report["matching_fingerprints"]), 24)
        self.assertFalse(compare("quiztv-100", UPDATE102.adapter_family)["matching_fingerprints"])
        for profile in profiles().values():
            self.assertEqual(len(profile.spu), len({p.image for p in profile.spu}))
            for program in profile.spu:
                self.assertRegex(program.sha256, "^[0-9a-f]{64}$")
        a = 'spu_workload_register_img(0x0000000000000001ULL, job_spu_func_00000010, 34, "job");'
        b = a.replace("0001ULL", "0002ULL")
        self.assertEqual(registrations(a + "\n" + b), registrations(b + "\n" + a))
        self.assertNotEqual(registrations(a), registrations(b))
        with self.assertRaises(ValueError):
            registrations(a.replace('"job"', '"other"'))

    def test_media_rejects_wrong_game_or_disc(self):
        verify_media(ROOT / "port", UPDATE102.media)
        verify_media(ROOT / "games/quiztv", profiles()["quiztv-100"].media)
        for wrong in (EU100, US100, profiles()["quiztv-100"]):
            with self.assertRaises(ValueError):
                verify_media(ROOT / "port", wrong.media)

    def test_stale_spu_registration_does_not_pass_build_check(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "probe.json").write_text(json.dumps(dict(elf_sha256=TV)))
            path = root / "port/spu/jobmods_register.c"
            path.parent.mkdir(parents=True)
            path.write_text('spu_workload_register_img(0x0000000000000001ULL, job_spu_func_00000010, 34, "job");')
            self.assertEqual(check("quiztv-100", root), "BCES00305")
            with self.assertRaisesRegex(ValueError, "SPU profile mismatch"):
                verify("quiztv-100", root, "BCES00305")

    def test_library_discovery(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            write_world(root / "world", PROFILES[0])
            (root / "tv").mkdir()
            (root / "tv/probe.json").write_text(json.dumps(dict(elf_sha256=TV)))
            self.assertEqual({x["family"] for x in discover(root)}, {"quiztv-100", UPDATE102.adapter_family})
            (root / "world/probe.json").write_text(json.dumps(dict(elf_sha256=TV)))
            with self.assertRaises(ValueError):
                list(discover(root))

    def test_world_profiles(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for profile in PROFILES:
                with self.subTest(profile=profile.key):
                    write_world(root, profile)
                    self.assertEqual(check(profile.adapter_family, root), profile.title_id)
                    options = describe(profile.adapter_family, root)["options"]
                    if profile.version == "1.02":
                        self.assertFalse(any("PORT_NATIVE_JOB_PROFILE" in x for x in options))
                    else:
                        self.assertIn("-DPORT_NATIVE_JOB_PROFILE=" + profile.adapter_family.split("-")[1]
                                      + "-vulkan-native-v1", options)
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
            for report in (dict(elf_sha256=TV, game_version="1.02"),
                           dict(elf_sha256=TV, title_id="BCES00647"),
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

    @unittest.skipUnless(PREP and shutil.which("cmake") and shutil.which("ninja"), "requires BuzzPrepare, CMake and Ninja")
    def test_library_requires_explicit_selection_for_shared_elf(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            write_world(root / "first", PROFILES[0])
            write_world(root / "second", PROFILES[1])
            args = ["cmake", "-S", str(ROOT), "-B", str(root/"out"), "-G", "Ninja",
                    f"-DPORT_PREPARATION_EXECUTABLE={PREP}",
                    f"-DBUZZ_LIBRARY_DIR={root}"]
            result = subprocess.run(args, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Multiple editions", result.stderr)
            subprocess.run(args + [f"-DBUZZ_QUIZWORLD_102_VERIFIED_DIR={root/'second'}"],
                           capture_output=True, check=True)

    @unittest.skipUnless(PREP and shutil.which("cmake") and shutil.which("ninja"), "requires BuzzPrepare, CMake and Ninja")
    def test_targets_and_reconfiguration(self):
        with tempfile.TemporaryDirectory(prefix="buzz builds ") as tmp:
            root = Path(tmp)
            build = root / "build"
            args = ["cmake", "-S", str(ROOT), "-B", str(build), "-G", "Ninja",
                    f"-DPORT_PREPARATION_EXECUTABLE={PREP}"]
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
            self.assertIn("--catalog verify", commands)
            self.assertIn("CMAKE_DISABLE_FIND_PACKAGE_Python3=ON", commands)
            write_world(root/"quizworld-us100", families["quizworld-eu100"])
            result = subprocess.run(args, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Invalid game profile", result.stderr)


if __name__ == "__main__":
    unittest.main()
