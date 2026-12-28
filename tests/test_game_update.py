import hashlib
import json
import os
from pathlib import Path
import tempfile
import threading
import unittest
from unittest.mock import patch

from launcher import game_update, update_sources


class UpdateTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.dist, self.build = self.root / "dist", self.root / "build"
        self.dist.mkdir()
        self.build.mkdir()
        (self.dist / "runtime").mkdir()
        self.name = "BuzzQuizWorldRecomp.exe" if os.name == "nt" else "BuzzQuizWorldRecomp"
        self.exe = self.build / self.name
        self.helper = "BuzzNarrator" + self.exe.suffix
        self.pack_map = "BuzzPackMap" + self.exe.suffix
        self.elf = "d" * 64
        for loc, contents in [(self.dist, b"old"), (self.build, b"new")]:
            (loc / self.name).write_bytes(contents)
            (loc / self.helper).write_bytes(contents + b"helper")
            (loc / self.pack_map).write_bytes(contents + b"map")
            (loc / "video.dll").write_bytes(contents + b"dll")
            (loc / "game-build.json").write_text(json.dumps(dict(standalone=True, renderer="vulkan",
                elf_sha256=self.elf, exe_sha256=hashlib.sha256(contents).hexdigest())))
        (self.build / "extra.dll").write_bytes(b"new dll")
        self.profile = self.dist / "runtime/profile"
        self.profile.write_bytes(b"custom")

    def test_numeric_hotfix_order(self):
        version = update_sources.stable_version
        self.assertLess(version("v0.3.29"), version("v0.3.29-1"))
        self.assertLess(version("v0.3.29-2"), version("v0.3.29-10"))
        self.assertLess(version("v0.3.29-10"), version("v0.3.30"))
        self.assertFalse(version("v0.3.29-beta"))

    def test_install_executable_manifest_and_libraries_preserves_runtime(self):
        game_update.install_build(self.dist, self.exe, self.elf)
        game_update.manifest_for(self.dist / self.name, self.elf)
        self.assertEqual(self.profile.read_bytes(), b"custom")
        self.assertEqual((self.dist / "video.dll").read_bytes(), b"newdll")
        self.assertEqual((self.dist / self.helper).read_bytes(), b"newhelper")
        self.assertEqual((self.dist / self.pack_map).read_bytes(), b"newmap")
        self.assertEqual((self.dist / self.name).read_bytes(), b"new")

    def test_wrong_output_leaves_installation_intact(self):
        self.exe.write_bytes(b"wrong")
        with self.assertRaises(ValueError):
            game_update.install_build(self.dist, self.exe, self.elf)
        self.assertEqual((self.dist / self.name).read_bytes(), b"old")

    def test_mid_install_error_or_interruption_rolls_back_all_files(self):
        original = os.replace
        for failure in (PermissionError, KeyboardInterrupt):
            def interrupt(source, target):
                if Path(target) == self.dist / self.name and Path(source).parent.name.startswith(".update-"):
                    raise failure()
                return original(source, target)
            with patch.object(game_update.os, "replace", interrupt), self.assertRaises(failure):
                game_update.install_build(self.dist, self.exe, self.elf)
            game_update.recover_installation(self.dist)
            game_update.manifest_for(self.dist / self.name, self.elf)
            self.assertEqual((self.dist / "video.dll").read_bytes(), b"olddll")
            self.assertEqual((self.dist / self.helper).read_bytes(), b"oldhelper")
            self.assertEqual((self.dist / self.pack_map).read_bytes(), b"oldmap")
            self.assertFalse((self.dist / "extra.dll").exists())

    def test_repeat_update_uses_verified_release_revision(self):
        import io
        import zipfile
        archive = io.BytesIO()
        revision = "a" * 40
        with zipfile.ZipFile(archive, "w") as package:
            package.writestr("BuzzPrepare/build-files/release-sources.json", json.dumps(
                {"revision": revision, "files": ["tools/build-linux.py"]}))
            package.writestr("BuzzPrepare/build-files/tools/build-linux.py", b"source")
        data = archive.getvalue()
        release = {"tag_name": "v1.2.3", "assets": [{"name": update_sources.ASSET,
                   "digest": "sha256:" + hashlib.sha256(data).hexdigest(), "size": len(data)}]}
        def get(url):
            return io.BytesIO(json.dumps(release).encode() if "api.github.com" in url else data)
        with patch.object(update_sources, "release_url", get):
            self.assertEqual(update_sources.latest_sources(self.build, None, print), (revision, "v1.2.3"))
            self.assertEqual((self.build / "tools/build-linux.py").read_bytes(), b"source")
            self.assertEqual(update_sources.latest_sources(self.dist, revision, print), (revision, "v1.2.3"))
            self.assertFalse((self.dist / "tools").exists())
            release["assets"][0]["digest"] = "sha256:" + "0" * 64
            with self.assertRaises(ValueError):
                update_sources.latest_sources(self.dist, revision, print)

    def test_automatic_update_of_legacy_install_is_offline_and_runs_once(self):
        old, new = "1" * 40, "2" * 40
        project = self.root / "build-files"
        project.mkdir()
        legacy = self.dist.rename(project / "dist")
        runtime = legacy / "runtime"
        (runtime / "EBOOT.elf").write_bytes(b"elf")
        elf_hash = hashlib.sha256(b"elf").hexdigest()
        (runtime / "dev_flash").mkdir()
        disc = runtime / "disc/PS3_GAME"
        disc.mkdir(parents=True)
        (disc / "PARAM.SFO").touch()
        inventory = {"revision": new, "releases": {old: "v0.3.9", new: "v0.3.10"},
                               "files": ["source.txt"]}
        (project / "release-sources.json").write_text(json.dumps(inventory))
        (project / "source.txt").write_text("new bundled sources")
        saves = runtime / "gamedata/dev_hdd0/home/00000001/savedata"
        saves.mkdir(parents=True)
        (saves / "profile").write_bytes(b"2026 quiz progress")
        (runtime / "pc-settings.ini").write_bytes(b"version=2\nfullscreen=0\n")
        (runtime / "game.log").write_bytes(b"legacy game output")
        (runtime / "game-error.log").write_bytes(b"legacy error output")
        logs = self.root / "logs"
        logs.mkdir()
        (logs / "buzz-game.log").write_bytes(b"latest game log")
        build_logs = project / "runtime/setup/build-logs"
        build_logs.mkdir(parents=True)
        (build_logs / "build.log").write_bytes(b"legacy compiler output")
        for path in (legacy, self.build):
            manifest = path / "game-build.json"
            data = json.loads(manifest.read_text())
            data["elf_sha256"] = elf_hash
            if path == legacy:
                data["source_revision"] = old
            manifest.write_text(json.dumps(data))

        def build(project, workspace, *args):
            self.assertEqual((workspace / "source.txt").read_text(), "new bundled sources")
            return self.exe

        destination = self.root / "game"
        def update():
            return game_update.update_standalone_game(project, 4, lambda line: None,
                                                      threading.Event(), bundled_only=True)

        with patch.object(game_update, "launcher_data", return_value=None), \
                patch("launcher.setup_pipeline.launcher_data", return_value=None), \
                patch.object(game_update.model, "title_id"), patch.object(game_update, "identify"), \
                patch.object(game_update, "build_workspace", side_effect=build) as compiler, \
                patch.object(update_sources, "release_url", side_effect=AssertionError):
            compiler.side_effect = RuntimeError("build failed")
            with self.assertRaisesRegex(RuntimeError, "build failed"):
                update()
            self.assertTrue(saves.is_dir())
            self.assertFalse(destination.exists())
            self.assertEqual(list(logs.glob("legacy-*")), [])

            compiler.side_effect = build
            compiler.reset_mock()
            with patch.object(game_update, "move_game_directory", side_effect=PermissionError("folder busy")):
                with self.assertRaisesRegex(PermissionError, "folder busy"):
                    update()
            self.assertTrue(legacy.is_dir())
            self.assertEqual(game_update.manifest_for(legacy / self.name, elf_hash)["source_revision"], new)
            self.assertFalse(update())
            self.assertFalse(update())
            compiler.assert_called_once()

        self.assertFalse(legacy.exists())
        manifest = game_update.manifest_for(destination / self.name, elf_hash)
        self.assertEqual((manifest["source_revision"], manifest["source_release"]), (new, "v0.3.10"))
        self.assertEqual((destination / "runtime/profile").read_bytes(), b"custom")
        self.assertEqual((destination / saves.relative_to(legacy) / "profile").read_bytes(), b"2026 quiz progress")
        self.assertEqual((destination / "runtime/pc-settings.ini").read_bytes(), b"version=2\nfullscreen=0\n")
        self.assertEqual((logs / "buzz-game.log").read_bytes(), b"latest game log")
        archive, = logs.glob("legacy-*")
        self.assertEqual((archive / "game.log").read_bytes(), b"legacy game output")
        self.assertEqual((archive / "game-error.log").read_bytes(), b"legacy error output")
        self.assertEqual((archive / "build/build.log").read_bytes(), b"legacy compiler output")
        self.assertFalse(build_logs.exists())

    def test_only_changes_to_game_build_inputs_invalidate_a_prepared_copy(self):
        import subprocess
        from tools.preparation_version import source_inventory

        def git(*args):
            return subprocess.check_output(["git", "-C", str(self.build), *args], text=True).strip()

        def commit(message, tag=None):
            git("add", "--all")
            git("-c", "user.name=Test", "-c", "user.email=test@invalid", "commit", "-m", message)
            if tag:
                git("tag", tag)
            return git("rev-parse", "HEAD")

        git("init", "-b", "main")
        for relative in ("port/main.cpp", "studio/main.cpp", "scripts/prepare-recomplauncher.ps1",
                         "third_party/zlib/zlib.h"):
            file = self.build / relative
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text("original")
        installed = commit("Original build", "v1.0.0")
        (self.build / "studio/main.cpp").write_text("new studio")
        (self.build / "scripts/prepare-recomplauncher.ps1").write_text("new setup")
        same = commit("Studio and setup changes", "v1.0.1")
        matching = source_inventory(self.build, same, {}, [])
        self.assertTrue(update_sources.same_game_build(matching, installed))

        for relative in ("port/main.cpp", "third_party/zlib/zlib.h"):
            (self.build / relative).write_text("game build change")
            changed = commit(f"Change {relative}")
            self.assertFalse(update_sources.same_game_build(
                source_inventory(self.build, changed, {}, []), same))
            same = changed

    def test_bundled_and_downloaded_tool_only_updates_keep_the_existing_build(self):
        import io
        import zipfile
        installed, release = "a" * 40, "b" * 40
        inventory = {
            "revision": release, "base_release": "v1.0.1",
            "releases": {installed: "v1.0.0", release: "v1.0.1"},
            "game_build_fingerprints": {installed: "d" * 64, release: "d" * 64},
        }
        (self.root / "release-sources.json").write_text(json.dumps(inventory))
        current = {"source_revision": installed, "source_release": "v1.0.0"}
        with patch.object(update_sources, "copy_sources", side_effect=AssertionError("Nothing to copy")):
            self.assertEqual(update_sources.bundled_upgrade(self.root, self.build, current),
                             (installed, "v1.0.0"))
            unused_latest = {"tag_name": "v1.0.1"}
            with patch.object(update_sources, "release_url", return_value=io.BytesIO(json.dumps(unused_latest).encode())):
                self.assertEqual(update_sources.latest_sources(self.build, installed, print, self.root),
                                 (installed, "v1.0.0"))

        archive = io.BytesIO()
        with zipfile.ZipFile(archive, "w") as package:
            package.writestr("BuzzPrepare/build-files/release-sources.json", json.dumps(inventory))
        payload = archive.getvalue()
        latest = {"tag_name": "v1.0.1", "assets": [{"name": update_sources.ASSET, "size": len(payload),
                  "digest": "sha256:" + hashlib.sha256(payload).hexdigest()}]}
        with patch.object(update_sources, "release_url", side_effect=[io.BytesIO(json.dumps(latest).encode()),
                                                                    io.BytesIO(payload)]):
            self.assertEqual(update_sources.latest_sources(self.build, installed, print), (installed, "v1.0.0"))

    def test_bundled_update_skips_unknown_builds_and_downgrades(self):
        revision = "a" * 40
        (self.root / "release-sources.json").write_text(json.dumps(
            {"revision": revision, "releases": {revision: "v0.3.9"}}))
        with patch.object(update_sources, "copy_sources") as copy:
            for release in (None, "v0.3.10", "v0.3.9"):
                installed = {"source_revision": "b" * 40, "source_release": release}
                update_sources.bundled_upgrade(self.root, self.build, installed)
            copy.assert_not_called()

    def test_clean_checkout_builds_tracked_update_without_moving_branch(self):
        import subprocess
        upstream, local = self.root / "upstream", self.root / "local"
        def git(repo, *args):
            return subprocess.check_output(["git", "-C", str(repo), *args], text=True,
                                           stderr=subprocess.DEVNULL).strip()
        upstream.mkdir()
        git(upstream, "init", "-b", "main")
        for revision in ("before", "after"):
            (upstream / "version").write_text(revision)
            git(upstream, "add", "version")
            git(upstream, "-c", "user.name=Test", "-c", "user.email=test@invalid",
                "commit", "-m", revision)
            if revision == "before":
                git(self.root, "clone", str(upstream), str(local))
        def snapshot(src, dst):
            (dst / "selected").write_bytes((src / "version").read_bytes())
        with patch.object(update_sources, "copy_sources", snapshot):
            tip, release = update_sources.select(local, self.build, None, lambda line: None)
            self.assertIsNone(release)
            self.assertEqual(tip, git(upstream, "rev-parse", "HEAD"))
            self.assertEqual((self.build / "selected").read_text(), "after")
            self.assertEqual((local / "version").read_text(), "before")
            (local / "version").write_text("my changes")
            self.assertEqual(update_sources.select(local, self.build, tip, lambda line: None), (None, None))
            self.assertEqual((self.build / "selected").read_text(), "my changes")
