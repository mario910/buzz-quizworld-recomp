"""Synthetic ISO/SELF/process fixtures: no games, real emulator or UI input."""
from dataclasses import replace
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import platform
import struct
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch
from types import SimpleNamespace
from urllib.error import URLError

import pycdlib
from Crypto.Cipher import AES
from launcher import disc_keys
from launcher import game_updates
from launcher import setup_pipeline as pipeline
from launcher.disc_image import PS3_MARKER, SECTOR_SIZE, _SectorReader, encrypted_regions
from launcher.game_profiles import identify
from launcher.paths import EXPECTED_ELF_SHA256
from tools.codegen.disc100_profiles import EU100_SHA256


def sfo(title="BCES00647"):
    key, value = b"TITLE_ID\0", title.encode() + b"\0"
    return (b"\0PSF" + struct.pack("<IIII", 0x101, 36, 36 + len(key), 1)
            + struct.pack("<HHIII", 0, 0x204, len(value), len(value), 0) + key + value)


def make_iso(path, title="BCES00647", udf=False, joliet=False, *, eboot=b"SCE\0synthetic", icon=None):
    image = pycdlib.PyCdlib()
    options = dict(interchange_level=3)
    if udf:
        options["udf"] = "2.60"
    if joliet:
        options["joliet"] = 3
    image.new(**options)
    extra = lambda path: {**({"udf_path": path} if udf else {}), **({"joliet_path": path} if joliet else {})}
    image.add_directory(iso_path="/PS3_GAME", **extra("/PS3_GAME"))
    image.add_directory(iso_path="/PS3_GAME/USRDIR", **extra("/PS3_GAME/USRDIR"))
    buffers = []
    files = [("PARAM.SFO", sfo(title)), ("USRDIR/EBOOT.BIN", eboot)]
    if icon is not None:
        files.append(("ICON0.PNG", icon))
    for name, data in files:
        buffer = io.BytesIO(data)
        buffers.append(buffer)
        image.add_fp(buffer, len(data), iso_path="/PS3_GAME/" + name + ";1",
                     **({"udf_path": "/PS3_GAME/" + name} if udf else {}),
                     **({"joliet_path": "/PS3_GAME/" + name + ";1"} if joliet else {}))
    image.write(str(path))
    image.close()


def cipher_sectors(data, key, first, stop):
    for lba in range(first, stop):
        sector = slice(lba * SECTOR_SIZE, (lba + 1) * SECTOR_SIZE)
        data[sector] = AES.new(key, AES.MODE_CBC, lba.to_bytes(16, "big")).encrypt(data[sector])


def make_encrypted_iso(path, key, eboot, icon, **options):
    make_iso(path, eboot=eboot, icon=icon, **options)
    image = pycdlib.PyCdlib()
    image.open(str(path))
    first, stop = path.stat().st_size // SECTOR_SIZE, 0
    for name in ("PARAM.SFO", "USRDIR/EBOOT.BIN", "ICON0.PNG"):
        record = image.get_record(iso_path="/PS3_GAME/" + name + ";1")
        lba = record.extent_location()
        first = min(first, lba)
        stop = max(stop, lba + (record.get_data_length() + SECTOR_SIZE - 1) // SECTOR_SIZE)
    image.close()
    data = bytearray(path.read_bytes())
    # Keep a final plaintext run even when the fixture has file data at EOF.
    if stop == len(data) // SECTOR_SIZE:
        data.extend(bytes(SECTOR_SIZE))
    struct.pack_into(">I8xIII", data, 0, 2, first - 1, stop, len(data) // SECTOR_SIZE - 1)
    data[SECTOR_SIZE:SECTOR_SIZE + len(PS3_MARKER)] = PS3_MARKER
    plain = bytes(data)
    cipher_sectors(data, key, first, stop)
    path.write_bytes(data)
    return plain


standalone_host = unittest.skipUnless((os.name == "nt" or sys.platform == "linux") and
                                     platform.machine().lower() in {"amd64", "x86_64"}, "standalone build host")


def make_standalone_exe(path, profile):
    path.parent.mkdir()
    path.write_bytes(b"portable game")
    path.with_name("game-build.json").write_text(json.dumps(dict(
        standalone=True, renderer="vulkan", elf_sha256=profile.elf_sha256,
        exe_sha256=pipeline.fingerprint(path)["sha256"])))


class SetupTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.cancel = threading.Event()
        self.logs = []

    def tearDown(self):
        self.temp.cleanup()

    def test_update_regions_and_assets(self):
        for title, pkg in game_updates.PACKAGES.items():
            with self.subTest(title=title):
                self.assertEqual(identify(title, EXPECTED_ELF_SHA256).key, title.lower() + "-102")
                self.assertIn(title, pkg.path)
                native = (Path(__file__).resolve().parents[1] / "preparation/src/game_patch.cpp").read_text()
                self.assertIn(f'"{title}", "{pkg.path}",\n     {pkg.size}, "{pkg.sha256}"', native)
                self.assertEqual(len(bytes.fromhex(pkg.sha256)), 32)
                source, workspace = self.root / title, self.root / (title + "-out")
                source.mkdir()
                workspace.mkdir()
                for name in pipeline.update_files(title):
                    (source / name).write_bytes(b"fixture")
                (source / "other.dat").write_bytes(b"unrelated")
                pipeline.stage_update_content(source, workspace, self.cancel, self.logs.append, title)
                target = workspace / "runtime/dev_hdd0/game" / title / "USRDIR/Patched"
                self.assertEqual(sorted(p.name for p in target.iterdir()), sorted(pipeline.update_files(title)))
                self.assertEqual(len(list(target.iterdir())), 2 * (1 + len(pkg.languages)))

    def test_download_uses_disc_identity_and_rechecks_cache(self):
        game = self.root / "wrong-BCES00647.iso"
        make_iso(game, "BCUS98209")
        payload = b"fixture"
        package = replace(game_updates.PACKAGES["BCUS98209"], size=len(payload),
                          sha256=hashlib.sha256(payload).hexdigest())
        dest = self.root / "updates"
        with patch.dict(game_updates.PACKAGES, BCUS98209=package), patch.object(game_updates, "build_opener") as factory:
            response = io.BytesIO(payload)
            response.status = 200
            factory.return_value.open.return_value = response
            result = game_updates.download(game, dest, self.cancel, self.logs.append)
            self.assertIn("/BCUS98209/", factory.return_value.open.call_args.args[0])
            self.assertEqual(result.name, "BCUS98209-1.02.pkg")
            self.assertEqual(result.read_bytes(), payload)
            self.assertEqual(game_updates.download(game, dest, self.cancel, self.logs.append), result)
            result.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "Existing file"):
                game_updates.download(game, dest, self.cancel, self.logs.append)
            self.assertEqual(result.read_bytes(), b"changed")
            factory.assert_called_once()

    def test_bad_update_and_cancellation_leave_no_partial_file(self):
        game = Path(self.inputs().game)
        dest = self.root / "updates"
        package = replace(game_updates.PACKAGES["BCES00647"], size=3, sha256="0" * 64)
        with patch.dict(game_updates.PACKAGES, BCES00647=package), patch.object(game_updates, "build_opener") as factory:
            for content in (b"xx", b"xxx", b"xxxx"):
                response = io.BytesIO(content)
                response.status = 200
                factory.return_value.open.return_value = response
                with self.assertRaisesRegex(ValueError, "size"):
                    game_updates.download(game, dest, self.cancel, self.logs.append)
                self.assertEqual(list(dest.iterdir()), [])
            self.cancel.set()
            with self.assertRaises(pipeline.Cancelled):
                game_updates.download(game, dest, self.cancel, self.logs.append)
            self.assertEqual(list(dest.iterdir()), [])

    def test_catalog_match_works_without_reading_encrypted_sfo(self):
        game = self.root / "encrypted.iso"
        game.write_bytes(b"ciphertext")
        key = (game.stat().st_size, hashlib.sha1(game.read_bytes()).hexdigest())
        with patch.dict(disc_keys.DISCS, {key: disc_keys.DiscKey("BCES00645", "0"*64)}):
            self.assertEqual(game_updates.disc_title(game, self.cancel, self.logs.append), "BCES00645")

    def test_unknown_title_is_rejected_before_network(self):
        game = self.root / "BCES00647.iso"
        make_iso(game, "OTHER00001")
        with patch.object(game_updates, "build_opener") as factory, self.assertRaises(ValueError):
            game_updates.download(game, self.root / "updates", self.cancel, self.logs.append)
        factory.assert_not_called()

    def test_wrong_region_update_stops_before_iso_extraction(self):
        inputs = self.inputs()
        game, pkg = self.root / "game.iso", self.root / "update.pkg"
        game.write_bytes(b"synthetic disc")
        pkg.write_bytes(b"synthetic package")
        key = (game.stat().st_size, hashlib.sha1(game.read_bytes()).hexdigest())
        wrong = replace(game_updates.PACKAGES["BCES00644"], sha256=hashlib.sha256(pkg.read_bytes()).hexdigest())
        inputs = replace(inputs, game=str(game), update=str(pkg))
        with patch.dict(disc_keys.DISCS, {key: disc_keys.DiscKey("BCUS98209", "0" * 64)}), \
                patch.dict(game_updates.PACKAGES, BCES00644=wrong), patch.object(pipeline, "extract_iso") as extract:
            with self.assertRaisesRegex(ValueError, "BCES00644.*BCUS98209"):
                pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False)
            extract.assert_not_called()
    def test_build_activity_skips_compiler_warnings_and_preserves_full_failed_build(self):
        workspace = self.root / "workspace"
        log_dir = self.root / "logs"
        log_dir.mkdir()
        logfile = log_dir / "buzz-build-test.log"
        generated = b"Generated translations.\n"
        logfile.write_bytes(generated)
        # Put the first warning across the tail reader's 8 KiB chunk boundary.
        progress = b"[1/2] Building native game".ljust(8179) + b"\n"
        warnings = (
            b"C:\\source\\example.cpp(19,4): warning: unsafe buffer access [-Wunsafe-buffer-usage]\r\n"
            b"  19 |     example[i];\r\n"
            b"     |     ^~~~~~~~~~\r\n"
            b"C:\\source\\example.cpp(19,4): note: compiler warning detail\r\n"
            b"1 warning generated.\r\n"
            b"example.cpp:19:4: warning: unused value [-Wunused-value]\n"
            b"  19 |     example[i];\n"
            b"C:\\source\\example.cpp(20): warning C4100: unreferenced parameter\r\n"
        )
        diagnostics = (
            b"WARNING: Ignoring a certificate file that is missing.\n"
            b"Windows SDK selected by Visual Studio: 10.0.26100.0\n"
            b"example.cpp:21:3: fatal error: 'windows.h' file not found\n"
            b"  21 | #include <windows.h>\n"
            b"     |   ^~~~~~~~~~~~~~~~\n"
            b"1 error generated."
        )
        output = progress + warnings + diagnostics
        code = f"import sys; sys.stdout.buffer.write({output!r}); sys.exit(7)"
        with self.assertRaises(pipeline.ProcessFailure) as failure:
            pipeline.process([sys.executable, "-c", code], workspace, self.logs.append, self.cancel,
                             logfile=logfile, quiet_warnings=True)

        self.assertEqual(failure.exception.code, 7)
        self.assertEqual(failure.exception.logfile, logfile)
        self.assertEqual(logfile.read_bytes(), generated + output)
        self.assertEqual("".join(self.logs), (progress + diagnostics).decode("utf-8"))

    def test_unfiltered_process_keeps_compiler_warnings_in_command_line_output(self):
        output = "example.cpp:19:4: warning: unused value"
        pipeline.process([sys.executable, "-c", f"print({output!r})"],
                         self.root, self.logs.append, self.cancel)
        self.assertIn(output, "".join(self.logs))

    def test_build_log_is_shared_by_generation_and_compiler_in_the_install_log_folder(self):
        project = self.root / "build-files"
        project.mkdir()
        (project / "release-sources.json").write_text("{}", encoding="utf-8")
        tool = self.root / "workspace/tools/build-linux.py"
        tool.parent.mkdir(parents=True)
        tool.write_text("import sys\nprint('output from ' + sys.argv[1])\n"
                        "if sys.argv[1] == 'build': sys.exit(7)\n", encoding="utf-8")
        for managed in (False, True):
            data = self.root / "recompdata" if managed else self.root
            with patch.object(pipeline, "launcher_data", return_value=data if managed else None):
                with self.assertRaises(pipeline.ProcessFailure) as failure:
                    pipeline.build_workspace(project, tool.parents[1], None, 2, self.logs.append,
                                             self.cancel, lambda _, action: action(), True, True)
            logfile, = (data / "logs").glob("buzz-build-*.log")
            self.assertEqual(failure.exception.logfile, logfile)
            self.assertEqual(logfile.read_text(encoding="utf-8"), "output from generate\noutput from build\n")
            self.assertIn(f"Full build log: {logfile}", self.logs)

    def test_recomplauncher_checks_the_supported_disc_editions(self):
        from launcher.disc_keys import DISCS
        from launcher.game_profiles import KNOWN_TITLE_IDS

        profile = json.loads((Path(__file__).resolve().parents[1] / "recomplauncher.json").read_text(encoding="utf-8"))
        game = next(item for item in profile["inputs"] if item.get("role") == "game")
        self.assertEqual(set(game["check"]["ids"]), KNOWN_TITLE_IDS)
        self.assertEqual({item["type"] for item in game["formats"]}, {"file", "folder"})
        expected_sizes = {size for size, _ in DISCS}
        self.assertEqual({dump["size"] for dump in game["dumps"]}, expected_sizes)
        for size in expected_sizes:
            self.assertEqual(len({dump["crc32"] for dump in game["dumps"] if dump["size"] == size}), 2)
        for dump in game["dumps"]:
            self.assertRegex(dump["crc32"], r"^[0-9a-f]{8}$")

    def test_source_snapshot_from_release_without_git(self):
        workspace = self.root / "runtime/setup/workspace"
        listed = ("tools/prepare-game.py", "ps3recomp/LICENSE", "third_party/zlib/LICENSE")
        for name in listed:
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name, encoding="utf-8")
        (self.root / "buzz-paths.json").write_text("private paths", encoding="utf-8")
        manifest = self.root / "release-sources.json"
        manifest.write_text(json.dumps({"files": listed}), encoding="utf-8")
        with patch.object(pipeline.subprocess, "check_output", side_effect=AssertionError("Git was invoked")):
            pipeline.copy_sources(self.root, workspace)
        self.assertEqual({path.relative_to(workspace).as_posix()
                          for path in workspace.rglob("*") if path.is_file()}, set(listed))

        manifest.write_text(json.dumps({"files": ["../outside"]}), encoding="utf-8")
        with self.assertRaises(ValueError):
            pipeline.copy_sources(self.root, workspace)

    def test_release_sources_dated_in_the_future_are_clamped(self):
        # A UTC-packaged ZIP extracted west of UTC: Ninja would loop forever.
        workspace = self.root / "runtime/setup/workspace"
        future, past = time.time() + 6 * 3600, time.time() - 24 * 3600
        for name, stamp in (("CMakeLists.txt", future), ("cmake/old.cmake", past)):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name, encoding="utf-8")
            os.utime(path, (stamp, stamp))
        (self.root / "release-sources.json").write_text(
            json.dumps({"files": ["CMakeLists.txt", "cmake/old.cmake"]}), encoding="utf-8")
        pipeline.copy_sources(self.root, workspace)
        self.assertLessEqual((workspace / "CMakeLists.txt").stat().st_mtime, time.time())
        self.assertAlmostEqual((workspace / "cmake/old.cmake").stat().st_mtime, past, delta=2)

    def test_windows_build_path_length_is_checked_before_building(self):
        # A RecompLauncher library folder that failed with "Build step for
        # ps3_vk_headers failed": it fits once sessions use short names.
        sessions = Path(r"R:\Recompilator Games\buzz-quizworld-recomp\build-files\runtime\setup\sessions")
        session = pipeline.new_session(self.root)
        self.assertEqual(len(session.name), 8)
        pipeline.check_build_path_length(sessions / session.name / "workspace", print, long_paths=False)
        too_long = sessions / ("x" * 32) / "workspace"
        with self.assertRaisesRegex(ValueError, "too long .* by 18 characters"):
            pipeline.check_build_path_length(too_long, print, long_paths=False)
        notes = []
        pipeline.check_build_path_length(too_long, notes.append, long_paths=True)
        self.assertIn("long paths are enabled", notes[0])

    def test_publish_distribution_is_local_and_keeps_existing_copy(self):
        workspace = self.root / "workspace"
        exe = workspace / "build/BuzzQuizWorldRecomp.exe"
        game = self.root / "game"
        flash = self.root / "dev_flash"
        elf = self.root / "EBOOT.elf"
        files = {exe: b"game exe", exe.with_name("BuzzNarrator.exe"): b"helper",
                 exe.with_name("BuzzPackMap.exe"): b"map", exe.with_name("vcruntime140.dll"): b"dll",
                 game / "PS3_GAME/PARAM.SFO": sfo(), flash / "sys/external/test.sprx": b"firmware",
                 elf: b"elf", workspace / "runtime/dev_hdd0/game/test.edat": b"update"}
        for path, data in files.items():
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        paths = {"game_root": str(game), "dev_flash": str(flash), "eboot_elf": str(elf)}
        def publish(**kwargs):
            return pipeline.publish_distribution(self.root, workspace, paths, exe, self.logs.append,
                                                 self.cancel, **kwargs)
        self.cancel.set()
        with self.assertRaises(pipeline.Cancelled):
            publish()
        self.assertFalse((self.root / "dist").exists())
        self.assertEqual(list(self.root.glob(".dist-*")), [])

        self.cancel.clear()
        with self.assertRaisesRegex(ValueError, "staged game executable"):
            publish(expected_exe_hash="0" * 64)
        self.assertEqual(exe.read_bytes(), b"game exe")
        self.assertFalse((self.root / "dist").exists())
        self.assertEqual(list(self.root.glob(".dist-*")), [])
        with patch.dict(os.environ, RECOMPLAUNCHER_DATA=""):
            dist = publish()
        self.assertEqual({str(path.relative_to(dist).as_posix()) for path in dist.rglob("*") if path.is_file()}, {
            exe.name, "BuzzNarrator.exe", "BuzzPackMap.exe", "vcruntime140.dll", "runtime/EBOOT.elf", "runtime/disc/PS3_GAME/PARAM.SFO",
            "runtime/dev_flash/sys/external/test.sprx", "runtime/dev_hdd0/game/test.edat"})
        with self.assertRaisesRegex(ValueError, "existing distribution"):
            publish()
        self.assertEqual((dist / exe.name).read_bytes(), b"game exe")

        portable = self.root / "portable/build-files"
        portable.mkdir(parents=True)
        (portable / "release-sources.json").write_text("{}", encoding="utf-8")
        with patch.dict(os.environ, RECOMPLAUNCHER_DATA=""):
            portable_dist = pipeline.publish_distribution(portable, workspace, paths, exe, self.logs.append,
                                                          self.cancel)
            self.assertEqual(portable_dist, portable.parent / "game")
            self.assertEqual(pipeline.install_logs(portable), portable.parent / "logs")

        managed = self.root / "managed"
        managed.mkdir()
        with patch.dict(os.environ, RECOMPLAUNCHER_DATA=str(managed / "recompdata")):
            restored = managed / "recompdata/saves/dev_hdd0/home/00000001/savedata/save"
            restored.parent.mkdir(parents=True)
            restored.write_bytes(b"restored save")
            managed_dist = pipeline.publish_distribution(managed, workspace, paths, exe, self.logs.append,
                                                         self.cancel)
            self.assertEqual(restored.read_bytes(), b"restored save")
            self.assertEqual(pipeline.install_logs(managed), managed / "recompdata/logs")
        self.assertEqual(managed_dist, managed / "recompdata/game")
        self.assertEqual((managed_dist / "runtime/pc-settings.ini").read_text(encoding="utf-8"), "version=2\n")

    @unittest.skipUnless(os.name == "nt", "Windows Easy Setup migration")
    def test_move_prepared_game_preserves_saves_and_refuses_existing_destination(self):
        from launcher.game_update import move_prepared_game

        project = self.root / "build-files"
        legacy = project / "dist"
        save_path = Path("runtime/gamedata/dev_hdd0/home/00000001/savedata/profile/profile.dat")
        save = legacy / save_path
        save.parent.mkdir(parents=True)
        save.write_bytes(b"existing save")
        (legacy / "BuzzQuizWorldRecomp.exe").write_bytes(b"game exe")
        (legacy / "runtime/pc-settings.ini").write_text("version=2\nfullscreen=0\n", encoding="utf-8")
        (project / "release-sources.json").write_text("{}", encoding="utf-8")
        data = self.root / "recompdata"
        with patch.dict(os.environ, RECOMPLAUNCHER_DATA=str(data)):
            self.assertEqual(pipeline.prepared_game_directory(project), legacy)
            destination = pipeline.game_destination(project)
            destination.mkdir(parents=True)
            with self.assertRaisesRegex(ValueError, "existing|incomplete"):
                move_prepared_game(legacy, destination)
            self.assertEqual(save.read_bytes(), b"existing save")
            destination.rmdir()
            move_prepared_game(legacy, destination)
            self.assertEqual(pipeline.prepared_game_directory(project), destination)
        self.assertFalse(legacy.exists())
        saved_to = data / "saves" / save_path.relative_to("runtime/gamedata")
        self.assertEqual(saved_to.read_bytes(), b"existing save")
        self.assertIn("fullscreen=0", (destination / "runtime/pc-settings.ini").read_text(encoding="utf-8"))
        retained = destination / save_path
        retained.parent.mkdir(parents=True)
        retained.write_bytes(b"second legacy save")
        self.assertEqual(move_prepared_game(destination, destination), destination / "runtime/gamedata")
        self.assertEqual(retained.read_bytes(), b"second legacy save")
        self.assertEqual(saved_to.read_bytes(), b"existing save")
        manifest = json.loads((Path(__file__).resolve().parents[1] / "recomplauncher.json").read_text(encoding="utf-8"))
        self.assertEqual(manifest["name"], "Buzz! Quiz World Recomp")
        self.assertEqual([Path(value.replace("{data}", str(data))) for value in manifest["saves"]],
                         [saved_to.parent.parent])
        self.assertEqual([Path(value.replace("{data}", str(data))) for value in manifest["prepare"]["done"]],
                         [destination / "BuzzQuizWorldRecomp.exe", destination / "game-build.json"])

    @standalone_host
    def test_standalone_iso_assembles_disc_after_build_and_resumes(self):
        image = self.root / "disc.iso"
        elf = b"\x7fELF\x02\x02synthetic"
        icon = b"\x89PNG\r\n\x1a\n" + bytes(range(255)) * 5
        key = bytes(range(16))
        make_encrypted_iso(image, key, elf, icon, udf=True, joliet=True)
        inputs = replace(self.inputs(), game=str(image))
        original = image.read_bytes()
        disc = disc_keys.DiscKey("BCES00647", hashlib.sha256(key).hexdigest())
        catalog = b"BCES00647\t" + key.hex().encode() + b"\n"
        profile = identify("BCES00647", EU100_SHA256)
        vswhere = self.root / "Microsoft Visual Studio/Installer/vswhere.exe"
        vswhere.parent.mkdir(parents=True)
        vswhere.touch()
        builds = []

        def build(project, workspace, profile, jobs, log, cancel, stage, standalone, linux):
            source = Path(json.loads((workspace / "buzz-paths.json").read_text())["game_root"])
            self.assertEqual({p.name for p in source.rglob("*") if p.is_file()}, {"PARAM.SFO", "EBOOT.BIN"})
            exe = workspace / "out/game.exe"

            def compile_game():
                builds.append(exe)
                make_standalone_exe(exe, profile)

            stage("build test game", compile_game)
            return exe

        def stop_during_publication(message):
            if message.startswith("ISO:") and list(self.root.glob(".dist-*/runtime/disc/PS3_GAME")):
                self.cancel.set()

        with patch.dict(os.environ, {"ProgramFiles(x86)": str(self.root)}), \
             patch.object(disc_keys, "DISCS", {(len(original), hashlib.sha1(original).hexdigest()): disc}), \
             patch.object(disc_keys, "urlopen", side_effect=lambda *a, **kw: io.BytesIO(catalog)) as download, \
             patch.object(pipeline, "identify", return_value=profile), patch.object(pipeline, "firmware_validator"), \
             patch.object(pipeline, "copy_sources", side_effect=lambda _, target: target.mkdir()), \
             patch.object(pipeline, "build_workspace", side_effect=build):
            with self.assertRaises(pipeline.Cancelled):
                pipeline.prepare(inputs, self.root, stop_during_publication, self.cancel, standalone=True)
            self.assertFalse((self.root / "dist").exists())
            self.assertEqual(list(self.root.glob(".dist-*")), [])
            session, = (self.root / "runtime/setup/sessions").iterdir()
            self.assertTrue((session / "boot/PS3_GAME/USRDIR/EBOOT.BIN").is_file())
            self.assertTrue(builds[0].is_file())
            self.cancel.clear()
            _, state = pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, standalone=True, resume=session)
        self.assertEqual(download.call_count, 2)  # Once per run, shared by build and publication.
        self.assertEqual(len(builds), 1)
        self.assertEqual({p.name for p in session.iterdir()}, {"state.json"})
        self.assertEqual(json.loads((session / "state.json").read_text()), json.loads(json.dumps(state)))
        self.assertEqual(pipeline.fingerprint(self.root / "dist/game.exe"), state["built_exe"])
        game = self.root / "dist/runtime/disc/PS3_GAME"
        self.assertTrue(game.parent.samefile(state["paths"]["game_root"]))
        self.assertEqual(Path(state["paths"]["eboot_elf"]).read_bytes(), elf)
        self.assertTrue(Path(state["paths"]["dev_flash"]).is_dir())
        self.assertEqual((game / "PARAM.SFO").read_bytes(), sfo())
        self.assertEqual((game / "USRDIR/EBOOT.BIN").read_bytes(), elf)
        self.assertEqual((game / "ICON0.PNG").read_bytes(), icon)
        self.assertEqual(image.read_bytes(), original)

    @standalone_host
    def test_keep_build_files_retains_a_fresh_standalone_workspace(self):
        inputs = self.inputs()
        profile = identify("BCES00647", EU100_SHA256)
        vswhere = self.root / "Microsoft Visual Studio/Installer/vswhere.exe"
        vswhere.parent.mkdir(parents=True)
        vswhere.touch()

        def build(project, workspace, *args):
            exe = workspace / "out/game.exe"
            make_standalone_exe(exe, profile)
            return exe

        with patch.dict(os.environ, {"ProgramFiles(x86)": str(self.root)}), \
             patch.object(pipeline, "identify", return_value=profile), patch.object(pipeline, "firmware_validator"), \
             patch.object(pipeline, "copy_sources", side_effect=lambda _, target: target.mkdir()), \
             patch.object(pipeline, "build_workspace", side_effect=build):
            session, state = pipeline.prepare(inputs, self.root, self.logs.append, self.cancel,
                                              standalone=True, keep_build_files=True)
        self.assertEqual(Path(state["built_exe"]["path"]), session / "workspace/out/game.exe")
        self.assertTrue(Path(state["built_exe"]["path"]).is_file())
        self.assertTrue((session / "executable/EBOOT.elf").is_file())
        self.assertTrue((self.root / "dist/game.exe").is_file())

    def test_cleanup_is_scoped_to_private_build_directories(self):
        session = self.root / "runtime/setup/sessions/selected"
        protected = session / "import/original.pup"
        inputs = replace(self.inputs(), firmware=str(protected))
        keep = [protected, session / "notes.txt", session.parent / "other/workspace/keep.o",
                self.root / "toolenv/keep", self.root / "dist/runtime/dev_hdd0/savedata/save"]
        for file in keep + [session / "workspace/build-vulkan-windows/discard.o"]:
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(b"test")
        pipeline.clean_published_build(self.root, session, inputs, self.logs.append)
        self.assertFalse((session / "workspace").exists())
        self.assertTrue(all(file.read_bytes() == b"test" for file in keep))

    def test_cleanup_preserves_nested_mount(self):
        inputs = self.inputs()
        session = self.root / "runtime/setup/sessions/selected"
        mount = session / "workspace/shared cache"
        mount.mkdir(parents=True)
        mount_record = b"41 35 0:22 / " + os.fsencode(mount).replace(b" ", rb"\040") + b" rw - tmpfs tmpfs rw\n"
        with patch.object(sys, "platform", "linux"), patch("builtins.open", return_value=io.BytesIO(mount_record)):
            pipeline.clean_published_build(self.root, session, inputs, self.logs.append)
        self.assertTrue(mount.is_dir())

    @standalone_host
    def test_standalone_reuses_an_existing_full_iso_import(self):
        image = self.root / "disc.iso"
        make_iso(image, eboot=b"\x7fELF\x02\x02synthetic", icon=b"disc asset")
        inputs = replace(self.inputs(), game=str(image))
        profile = identify("BCES00647", EU100_SHA256)
        exe = self.root / "out/game.exe"
        make_standalone_exe(exe, profile)
        vswhere = self.root / "Microsoft Visual Studio/Installer/vswhere.exe"
        vswhere.parent.mkdir(parents=True)
        vswhere.touch()
        with patch.dict(os.environ, {"ProgramFiles(x86)": str(self.root)}), \
             patch.object(pipeline, "identify", return_value=profile), patch.object(pipeline, "firmware_validator"):
            session, _ = pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False)
            with patch.object(pipeline, "open_game_iso", side_effect=AssertionError("ISO reopened")), \
                 patch.object(pipeline, "copy_sources", side_effect=lambda _, target: target.mkdir()), \
                 patch.object(pipeline, "build_workspace", return_value=exe):
                pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, standalone=True, resume=session)
        for game in (session / "game", self.root / "dist/runtime/disc"):
            self.assertEqual((game / "PS3_GAME/ICON0.PNG").read_bytes(), b"disc asset")

    def test_update_content_staging_is_complete_and_does_not_copy_saves(self):
        source, workspace = self.root / "Patched", self.root / "workspace"
        source.mkdir()
        workspace.mkdir()
        files = [lang + suffix for lang in ("GLOBAL", "CRO", "CZE", "GRC", "POL", "RUS")
                 for suffix in (".EDAT", "SCRIPTS.SDAT")]
        for name in files:
            (source / name).write_bytes(b"synthetic update")
        (source / "GLOBAL.EDAT.dec").write_bytes(b"stale plaintext cache")
        (source / "profile.dat").write_bytes(b"not an update asset")
        pipeline.stage_update_content(source, workspace, self.cancel, self.logs.append, "BCES00647")
        target = workspace / "runtime/dev_hdd0/game/BCES00647/USRDIR/Patched"
        self.assertEqual(sorted(p.name for p in target.iterdir()), sorted(files))
        pipeline.stage_update_content(source, workspace, self.cancel, self.logs.append)  # safe resume
        (target / "GLOBAL.EDAT").write_bytes(b"user modified")
        with self.assertRaisesRegex(ValueError, "changed"):
            pipeline.stage_update_content(source, workspace, self.cancel, self.logs.append, "BCES00647")
        self.assertEqual((target / "GLOBAL.EDAT").read_bytes(), b"user modified")

    def test_regional_update_banks_are_installed_under_the_disc_title(self):
        for title, banks in (("BCES00440", ("AUS", "GBR", "INE")),
                             ("BCES00644", ("DEU", "FRA", "INE", "ITA", "NLD")),
                             ("BCES00646", ("DNK", "FIN", "INE", "NOR", "SWE")),
                             ("BCUS98209", ("USA",))):
            with self.subTest(title=title):
                source = self.root / title
                source.mkdir()
                workspace = self.root / "workspace"
                names = {bank + suffix for bank in ("GLOBAL", *banks)
                         for suffix in (".EDAT", "SCRIPTS.SDAT")}
                for name in names:
                    (source / name).write_text(name)
                (source / "POL.EDAT").write_bytes(b"unrelated")
                pipeline.stage_update_content(source, workspace, self.cancel, self.logs.append, title)
                installed = workspace / "runtime/dev_hdd0/game" / title / "USRDIR/Patched"
                self.assertEqual({f.name for f in installed.iterdir()}, names)
                self.assertFalse((workspace / "runtime/dev_hdd0/game/BCES00647").exists())

    def test_missing_update_content_is_rejected_before_any_copy(self):
        source, workspace = self.root / "Patched", self.root / "workspace"
        source.mkdir()
        workspace.mkdir()
        (source / "GLOBAL.EDAT").write_bytes(b"only one asset")
        with self.assertRaisesRegex(ValueError, "complete Patched assets"):
            pipeline.stage_update_content(source, workspace, self.cancel, self.logs.append, "BCES00647")
        self.assertEqual(list(workspace.iterdir()), [])

    def test_profiles_do_not_confuse_detected_with_buildable(self):
        self.assertTrue(identify("BCES00647", EXPECTED_ELF_SHA256).buildable)
        self.assertTrue(identify("BCES00647", EU100_SHA256).buildable)
        self.assertTrue(identify("BCES00647", EU100_SHA256).compiler_options()["NativeSpuFloat"])
        for title in ("BCES00644", "BCES00645", "BCES00440", "BCES00646"):
            self.assertEqual(identify(title, EU100_SHA256).adapter_family, "quizworld-eu100")
        for title in ("BCES00645", "BCES00440", "BCES00644", "BCES00646", "BCUS98209"):
            profile = identify(title, EXPECTED_ELF_SHA256)
            reference = identify("BCES00647", EXPECTED_ELF_SHA256)
            self.assertEqual(profile.adapter_family, reference.adapter_family)
            self.assertEqual(profile.compiler_options(), reference.compiler_options())
            self.assertEqual(profile.runtime_defaults, reference.runtime_defaults)
        with self.assertRaises(ValueError):
            identify("OTHER00001", EXPECTED_ELF_SHA256)
        with self.assertRaises(ValueError):
            identify("BCES00646", "0" * 64)

    def test_iso_and_udf_extract_only_game(self):
        for udf, joliet in ((False, False), (True, False), (False, True)):
            image = self.root / f"synthetic-{udf}-{joliet}.iso"
            destination = self.root / f"extract-{udf}-{joliet}"
            make_iso(image, udf=udf, joliet=joliet)
            before = pipeline.fingerprint(image)
            pipeline.extract_iso(image, destination, self.logs.append, self.cancel)
            self.assertEqual((destination / "PS3_GAME/PARAM.SFO").read_bytes(), sfo())
            self.assertEqual((destination / "PS3_GAME/USRDIR/EBOOT.BIN").read_bytes(), b"SCE\0synthetic")
            self.assertEqual(pipeline.fingerprint(image), before)

    def test_catalog_ps3_iso_import_and_offline_resume(self):
        image = self.root / "arbitrary filename.iso"
        key = bytes(range(16))
        elf = b"\x7fELF\x02\x02" + bytes(range(256)) * 30
        icon = b"\x89PNG\r\n\x1a\n" + bytes(range(255)) * 5
        make_encrypted_iso(image, key, elf, icon, udf=True, joliet=True)
        before = image.read_bytes()
        disc = disc_keys.DiscKey("BCES00647", hashlib.sha256(key).hexdigest())
        entries = {(len(before), hashlib.sha1(before).hexdigest()): disc}
        catalog = io.BytesIO(b"ANOTHER00\t" + b"1" * 32 + b"\nBCES00647\t" + key.hex().encode() + b"\n")
        inputs = replace(self.inputs(), game=str(image))
        with patch.object(disc_keys, "DISCS", entries), \
             patch.object(disc_keys, "urlopen", side_effect=[URLError("offline"), catalog]) as download, \
             patch.object(pipeline, "identify", return_value=identify("BCES00647", EU100_SHA256)), patch.object(pipeline, "firmware_validator"):
            with self.assertRaisesRegex(ValueError, "Could not reach the PS3 disc key catalog"):
                pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False)
            session, = (self.root / "runtime/setup/sessions").iterdir()
            self.assertFalse((session / "game").exists())
            self.assertEqual(json.loads((session / "state.json").read_text())["done"], [])
            _, state = pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False, resume=session)
            _, resumed = pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False, resume=session)
        self.assertEqual(download.call_count, 2)
        self.assertEqual(download.call_args.args, (disc_keys.CATALOG_URL,))
        self.assertEqual(resumed["done"], state["done"])
        self.assertEqual(state["identities"]["game"], pipeline.fingerprint(image))
        game = Path(state["paths"]["game_root"])
        self.assertEqual((game / "PS3_GAME/PARAM.SFO").read_bytes(), sfo())
        self.assertEqual((game / "PS3_GAME/ICON0.PNG").read_bytes(), icon)
        self.assertEqual(Path(state["paths"]["eboot_elf"]).read_bytes(), elf)
        self.assertEqual(image.read_bytes(), before)
        self.assertNotIn(key.hex(), "\n".join(self.logs))

    def test_ps3_regions_alone_never_trigger_key_download(self):
        image = self.root / "disc.iso"
        elf = b"\x7fELF\x02\x02synthetic"
        key = bytes(range(16))
        plain = make_encrypted_iso(image, key, elf, b"\x89PNG\r\n\x1a\nsynthetic")
        encrypted = image.read_bytes()
        disc = disc_keys.DiscKey("BCES00647", hashlib.sha256(key).hexdigest())
        entries = {(len(encrypted), hashlib.sha1(encrypted).hexdigest()): disc}
        image.write_bytes(encrypted[:-1] + bytes([encrypted[-1] ^ 1]))
        inputs = replace(self.inputs(), game=str(image))
        with patch.object(disc_keys, "DISCS", entries), \
             patch.object(disc_keys, "urlopen", side_effect=AssertionError("unexpected download")), \
             patch.object(pipeline, "identify", return_value=identify("BCES00647", EU100_SHA256)), patch.object(pipeline, "firmware_validator"):
            with self.assertRaisesRegex(ValueError, "encrypted or damaged.*do not match"):
                pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False)
            incomplete, = (self.root / "runtime/setup/sessions").iterdir()
            self.assertFalse((incomplete / "game").exists())
            image.write_bytes(plain)
            _, state = pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False)
        self.assertEqual(Path(state["paths"]["eboot_elf"]).read_bytes(), elf)

    def test_catalog_key_and_decrypted_headers_are_checked_before_extraction(self):
        image, output = self.root / "disc.iso", self.root / "output"
        key, wrong = bytes(range(16)), bytes(range(16, 32))
        make_encrypted_iso(image, key, b"\x7fELF\x02\x02synthetic", b"\x89PNG\r\n\x1a\nsynthetic")
        for expected, message in ((key, "No verified disc key"), (wrong, "did not produce a readable EBOOT.BIN")):
            disc = disc_keys.DiscKey("BCES00647", hashlib.sha256(expected).hexdigest())
            catalog = io.BytesIO(b"BCES00647\t" + wrong.hex().encode() + b"\n")
            with patch.object(disc_keys, "urlopen", return_value=catalog):
                with self.assertRaisesRegex(ValueError, message):
                    pipeline.extract_iso(image, output, self.logs.append, self.cancel, disc=disc)
            self.assertFalse(output.exists())

    def test_ps3_sector_reader_crosses_plain_and_encrypted_boundaries(self):
        size = SECTOR_SIZE * 8
        key = bytes(range(16))
        data = bytearray(b"".join(bytes([i]) * SECTOR_SIZE for i in range(8)))
        struct.pack_into(">I8xIIIII", data, 0, 3, 1, 3, 4, 7, 7)
        regions = encrypted_regions(data[:SECTOR_SIZE], size)
        self.assertEqual(regions, ((2, 3), (5, 7)))
        self.assertEqual(encrypted_regions(data[:SECTOR_SIZE], size - SECTOR_SIZE), ())
        plain = bytes(data)
        for first, stop in regions:
            cipher_sectors(data, key, first, stop)
        with io.BufferedReader(_SectorReader(io.BytesIO(data), size, regions, key), SECTOR_SIZE) as stream:
            start = 2 * SECTOR_SIZE - 11
            stream.seek(start)
            self.assertEqual(stream.read(size), plain[start:])
            self.assertEqual(stream.read(16), b"")
            stream.seek(6 * SECTOR_SIZE + 3)
            self.assertEqual(stream.read(16), bytes([6]) * 16)

    def test_iso_rejects_other_title_before_creating_output(self):
        image, destination = self.root / "other.iso", self.root / "out"
        make_iso(image, "BCES00367")
        with self.assertRaises(ValueError):
            pipeline.extract_iso(image, destination, self.logs.append, self.cancel)
        self.assertFalse(destination.exists())

    def test_iso_cancel_and_safety_limits(self):
        image = self.root / "test.iso"
        make_iso(image)
        self.cancel.set()
        with self.assertRaises(pipeline.Cancelled):
            pipeline.extract_iso(image, self.root / "out", self.logs.append, self.cancel)
        self.cancel.clear()
        with patch.object(pipeline, "MAX_GAME_BYTES", 1):
            with self.assertRaisesRegex(ValueError, "safety limits"):
                pipeline.extract_iso(image, self.root / "out", self.logs.append, self.cancel)

    def test_multi_extent_lengths_cycles_and_limits(self):
        def record(size, continuation=None):
            return SimpleNamespace(get_data_length=lambda: size, is_symlink=lambda: False,
                                   data_continuation=continuation)
        tail = record(3)
        head = record(4, tail)
        self.assertEqual(pipeline.iso_file_size(head), 7)
        tail.data_continuation = head
        with self.assertRaisesRegex(ValueError, "Cyclic"):
            pipeline.iso_file_size(head)
        with self.assertRaisesRegex(ValueError, "oversized"):
            pipeline.iso_file_size(record(pipeline.MAX_GAME_BYTES, record(1)))
        with self.assertRaises(ValueError):
            pipeline.iso_file_size(record(-1))

    def test_multi_extent_extraction_and_overrun_are_checked(self):
        payloads = {"PARAM.SFO": sfo(), "USRDIR/EBOOT.BIN": b"SCE\0fixture", "USRDIR/PACK.PAK": b"partEND"}
        class Image:
            fallback_reason = ""
            has_ps3_regions = False
            def open(self, path, *, disc_key): pass
            def close(self): pass
            def has_udf(self): return False
            def has_joliet(self): return False
            def walk(self, **kwargs):
                yield "/PS3_GAME", ["USRDIR"], ["PARAM.SFO"]
                yield "/PS3_GAME/USRDIR", [], ["EBOOT.BIN", "PACK.PAK"]
            def get_record(self, **kwargs):
                name = kwargs["iso_path"].removeprefix("/PS3_GAME/")
                def record(size, continuation=None):
                    return SimpleNamespace(get_data_length=lambda: size, is_symlink=lambda: False,
                                           data_continuation=continuation)
                return record(4, record(3)) if name.endswith("PACK.PAK") else record(len(payloads[name]))
            def get_file_from_iso_fp(self, out, **kwargs):
                out.write(payloads[kwargs["iso_path"].removeprefix("/PS3_GAME/")])
        with patch("launcher.disc_image.DiscImage", Image):
            destination = self.root / "multi"
            pipeline.extract_iso(self.root / "fixture.iso", destination, self.logs.append, self.cancel)
            self.assertEqual((destination / "PS3_GAME/USRDIR/PACK.PAK").read_bytes(), b"partEND")
            payloads["USRDIR/PACK.PAK"] = b"too-many-bytes"
            with self.assertRaisesRegex(ValueError, "exceeds the planned"):
                pipeline.extract_iso(self.root / "fixture.iso", self.root / "overrun", self.logs.append, self.cancel)
    def test_windows_paths(self):
        for name in ("..", "x/y", "x\\y", "NUL", "COM1.dat", "name.", "C:foo", "bad\0name", "line\nname"):
            with self.assertRaises(ValueError):
                pipeline.safe_component(name)
        self.assertEqual(pipeline.safe_component("quiz ą.txt"), "quiz ą.txt")

    def inputs(self):
        game = self.root / "game"
        (game / "PS3_GAME/USRDIR").mkdir(parents=True)
        (game / "PS3_GAME/PARAM.SFO").write_bytes(sfo())
        (game / "PS3_GAME/USRDIR/EBOOT.BIN").write_bytes(b"\x7fELF\x02\x02synthetic")
        flash = self.root / "flash"
        (flash / "sys/external").mkdir(parents=True)
        (flash / "sys/external/flashATRAC.pic").write_bytes(b"synthetic")
        return pipeline.Inputs(str(game), str(flash))

    def test_disc_import_only_retained_without_claiming_a_completed_build(self):
        inputs = self.inputs()
        with patch.object(pipeline, "identify", return_value=identify("BCES00647", EU100_SHA256)), patch.object(pipeline, "firmware_validator"):
            pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False)
        states = list((self.root / "runtime/setup/sessions").glob("*/state.json"))
        self.assertEqual(len(states), 1)
        state = json.loads(states[0].read_text())
        self.assertTrue(state["profile"]["buildable"])
        self.assertNotIn("built_exe", state)
        self.assertFalse((states[0].parent / "running.lock").exists())
        self.assertFalse((self.root / "runtime/setup/last-ready.json").exists())

    def test_import_resume_and_changed_input(self):
        inputs = self.inputs()
        with patch.object(pipeline, "identify", return_value=identify("BCES00647", EXPECTED_ELF_SHA256)), patch.object(pipeline, "firmware_validator"):
            session, state = pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False)
            same, again = pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, resume=session, build=False)
            self.assertEqual(same, session)
            self.assertEqual(again["done"], state["done"])
            Path(inputs.game, "PS3_GAME/USRDIR/EBOOT.BIN").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "Inputs changed"):
                pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, resume=session, build=False)

    def test_resume_cannot_escape_managed_sessions(self):
        inputs = self.inputs()
        with self.assertRaisesRegex(ValueError, "own setup sessions"):
            pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, resume=self.root / "unrelated")

    def test_import_never_launches_an_external_process(self):
        inputs = self.inputs()
        with patch.object(pipeline, "process", side_effect=AssertionError("unexpected external process")), \
             patch.object(pipeline.subprocess, "Popen", side_effect=AssertionError("unexpected subprocess")), \
             patch.object(pipeline, "identify", return_value=identify("BCES00647", EU100_SHA256)), patch.object(pipeline, "firmware_validator"):
            _, state = pipeline.prepare(inputs, self.root, self.logs.append, self.cancel, build=False)
        self.assertNotIn("helper", state["inputs"])
        self.assertEqual(state["identities"]["importer"], 1)

    def test_firmware_install_uses_in_process_importer(self):
        inputs = self.inputs()
        home = self.root / "private-import"
        with patch("launcher.ps3_import.extract_firmware") as extract:
            pipeline.install_firmware(inputs, home, self.logs.append, self.cancel)
            self.assertEqual(extract.call_args.args[:2], (inputs.firmware, home))
            self.cancel.set()
            with self.assertRaises(pipeline.Cancelled):
                extract.call_args.args[-1]()

    def test_hash_cancel_is_responsive_and_input_is_unchanged(self):
        source = self.root / "data"
        source.write_bytes(b"synthetic")
        self.cancel.set()
        with self.assertRaises(pipeline.Cancelled):
            pipeline.fingerprint(source, self.cancel)
        self.assertEqual(source.read_bytes(), b"synthetic")


if __name__ == "__main__":
    unittest.main()
