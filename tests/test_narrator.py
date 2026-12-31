"""Offline regression tests for the narrator launcher. No models required."""

import io
import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import narrator_piper as piper
import piper_service as service
from narrator import silent_ids


class NarratorLanguages(unittest.TestCase):
    def test_six_discs(self):
        doc = (Path(__file__).resolve().parents[1] / "docs/game-import.md").read_text(
            encoding="utf-8"
        )
        banks = set()
        for row in doc.splitlines():
            fields = row.split("|")
            if len(fields) == 5 and fields[2].strip() in {
                "BCES00440",
                "BCES00644",
                "BCES00645",
                "BCES00646",
                "BCES00647",
                "BCUS98209",
            }:
                banks.update(fields[3].strip().split(", "))
        self.assertEqual(banks, set(piper.BANKS))
        self.assertEqual(set(piper.NAMES), set(piper.PROMPTS))
        with tempfile.TemporaryDirectory() as tmp:
            game = Path(tmp) / "game.exe"
            save = (
                game.parent
                / "runtime/dev_hdd0/game/BCES00647/USRDIR/PreviousLanguage.txt"
            )
            save.parent.mkdir(parents=True)
            for bank in banks:
                save.write_text(bank, encoding="ascii")
                loc = piper.detected(game)
                self.assertEqual(loc, piper.locale(bank))
                family = loc.split("_")[0]
                self.assertTrue(piper.DEFAULTS[family].startswith(family + "_"))
                self.assertEqual(len(piper.PROMPTS[family]), 3)

    def test_consent_before_any_network(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            game = root / "game.exe"
            save = root / "runtime/dev_hdd0/game/BCES00647/USRDIR/PreviousLanguage.txt"
            save.parent.mkdir(parents=True)
            with patch.object(service, "urlopen", side_effect=AssertionError):
                for code, loc in piper.BANKS.items():
                    save.write_text(code, encoding="ascii")
                    service.run(root, game, root / "voices", lambda: False)
                    message = (root / "status").read_text(encoding="utf-8")
                    self.assertTrue(message.startswith("ASK "), loc)
                    self.assertIn("MB", message)
                    self.assertFalse((root / "voices").exists())
                save.unlink()
                with patch.dict("os.environ", {"PS3_LANG": ""}):
                    service.run(root, game, root / "voices", lambda: False)
                    self.assertIn("ERROR", (root / "status").read_text())

    def test_language_change_invalidates_consent(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "confirm").touch()
            with (
                patch.object(piper, "detected", side_effect=["pl_PL", "de_DE"]),
                patch.object(service, "download") as fetch,
            ):
                service.run(root, root / "game.exe", root / "voices", lambda: True)
                fetch.assert_not_called()
                self.assertEqual((root / "status").read_text().strip(), "ERROR language")

    def test_saved_voice_does_not_override_another_language(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            voices = root / "voices"
            voices.mkdir()
            voice = piper.DEFAULTS["pl"]
            (voices / "preferences.json").write_text(json.dumps({"voice": voice}))
            for ext in (".onnx", ".onnx.json"):
                (voices / (voice + ext)).touch()
            with patch.object(piper, "detected", return_value="de_DE"):
                service.run(root, root / "game.exe", voices, lambda: False)
            status = (root / "status").read_text(encoding="utf-8")
            self.assertTrue(status.startswith("ASK Deutsch / Thorsten"), status)

    def test_failed_install_keeps_previous_model(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            voice = piper.DEFAULTS["pl"]
            old = root / (voice + ".onnx")
            old.write_bytes(b"old")
            with (
                patch.object(service, "urlopen", return_value=io.BytesIO(b"short")),
                self.assertRaises(ValueError),
            ):
                service.install(root, voice, lambda _: None, lambda: True)
            self.assertEqual(old.read_bytes(), b"old")
            self.assertFalse((root / (voice + ".onnx.json")).exists())

    def test_config_replace_failure_rolls_back_model(self):
        for previous in (False, True):
            with self.subTest(previous=previous), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                staged = root / "new"
                staged.mkdir()
                model = root / "test.onnx"
                if previous:
                    model.write_bytes(b"old")
                (staged / model.name).write_bytes(b"new")
                (staged / "test.onnx.json").write_bytes(b"config")
                (root / "test.onnx.json").mkdir()  # a file cannot replace this
                with self.assertRaises(OSError):
                    piper.publish_voice(staged, root, "test")
                self.assertEqual(model.exists(), previous)
                if previous:
                    self.assertEqual(model.read_bytes(), b"old")

    def test_cancelled_install_does_not_connect(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(service, "download") as fetch:
            self.assertFalse(service.install(Path(tmp), piper.DEFAULTS["pl"], None, lambda: False))
            fetch.assert_not_called()

    def test_silent_copies(self):
        with tempfile.TemporaryDirectory() as tmp:
            game = Path(tmp) / "game.exe"
            root = game.parent / "runtime/dev_hdd0/game/BCES00647/USRDIR/PACK0103"
            root.mkdir(parents=True)
            silence = (
                bytes.fromhex(
                    "05000101bb80000100001be800001be80000009800001be80000000000000000"
                )
                + (b"\xa0" + bytes(151)) * 47
            )
            prefix = "POL/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/"
            with zipfile.ZipFile(root / "POLPACK0103.edat", "w") as archive:
                archive.writestr(prefix + "6010300001.rsf", silence)
                archive.writestr(prefix + "6010300002.rsf", silence[:-1] + b"x")
                archive.writestr(prefix + "6010300003.rsf", silence)
            with zipfile.ZipFile(root / "GBRPACK0103.edat", "w") as archive:
                archive.writestr(prefix + "6010300003.rsf", b"recorded")
            self.assertEqual(silent_ids(game), {"6010300001"})

    def test_filter_and_region(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for code in [
                "en_US-lessac-medium",
                "en_GB-alan-medium",
                "pl_PL-gosia-medium",
            ]:
                (root / (code + ".onnx")).touch()
                (root / (code + ".onnx.json")).write_text(json.dumps({}))
            (root / "pl_PL-broken.onnx").touch()
            self.assertEqual(piper.choices(root, "pl"), ["pl_PL-gosia-medium"])
            self.assertEqual(piper.choices(root, "en_US")[0], "en_US-lessac-medium")
            self.assertEqual(piper.choices(root, "en_GB")[0], "en_GB-alan-medium")
            self.assertEqual(piper.choices(root, "cs"), [])
            with patch.object(piper, "urlopen", side_effect=AssertionError):
                self.assertEqual(piper.choices(root, "hr", True), ["hr_HR-f1-medium"])
                with self.assertRaises(ValueError):
                    piper.download(root, "../bad")


if __name__ == "__main__":
    unittest.main()
