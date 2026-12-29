"""On-demand Piper process for an already running game. No network before consent."""

import argparse
import ctypes
import hashlib
import json
import os
import ssl
import sys
import tempfile
import time
import traceback
from pathlib import Path
from types import SimpleNamespace
from urllib.request import urlopen

import narrator
import narrator_piper as piper

MODELS = json.loads(
    Path(__file__).with_name("piper_models.json").read_text(encoding="utf-8")
)


def publish(root, message):
    temp = root / "status.tmp"
    temp.write_text(message + "\n", encoding="utf-8")
    for attempt in range(10):
        try:
            temp.replace(root / "status")
            return
        except PermissionError:
            if attempt == 9:
                raise
            time.sleep(0.02)


def parent_alive(pid):
    if os.name == "nt":
        api = ctypes.WinDLL("kernel32", use_last_error=True)
        api.OpenProcess.restype = ctypes.c_void_p
        handle = ctypes.c_void_p(api.OpenProcess(0x100000, False, pid))
        return lambda: bool(handle.value) and api.WaitForSingleObject(handle, 0) == 258

    # The one-file bootloader is an intermediate process.
    def alive():
        try:
            os.kill(pid, 0)
            return True
        except ProcessLookupError:
            return False

    return alive


def download(url):
    if getattr(sys, "frozen", False):
        import certifi

        context = ssl.create_default_context(cafile=certifi.where())
        return urlopen(url, timeout=25, context=context)
    return urlopen(url, timeout=25)


def matches(path, info):
    if not path.is_file() or path.stat().st_size != info["bytes"]:
        return False
    digest = hashlib.sha256()
    with path.open("rb") as src:
        for chunk in iter(lambda: src.read(262144), b""):
            digest.update(chunk)
    return digest.hexdigest() == info["sha256"]


def install(directory, voice, report, running):
    files = MODELS[voice]
    total = sum(item["bytes"] for item in files)
    directory.mkdir(parents=True, exist_ok=True)
    done = 0
    last = -1
    with tempfile.TemporaryDirectory(dir=directory) as tmp:
        for ext, info in zip((".onnx", ".onnx.json"), files, strict=True):
            if not running():
                return False
            target = Path(tmp) / (voice + ext)
            with download(info["url"]) as source, target.open("wb") as out:
                while data := source.read(131072):
                    if not running():
                        return False
                    if out.tell() + len(data) > info["bytes"]:
                        raise ValueError("Invalid download size")
                    out.write(data)
                    done += len(data)
                    percent = done * 100 // total
                    if percent != last:
                        last = percent
                        report(percent)
            if not matches(target, info):
                raise ValueError("Voice file failed verification")
        if not running():
            return False
        piper.publish_voice(Path(tmp), directory, voice)
    return True


def run(root, game, directory, alive):
    def running():
        return alive() and not (root / "stop").exists()

    loc = piper.detected(game)
    if not loc:
        publish(root, "ERROR Select a language in the game first, then retry.")
        return
    family = loc.split("_")[0]
    voice = "en_US-lessac-medium" if loc == "en_US" else piper.DEFAULTS[family]
    try:
        pref = json.loads((directory / "preferences.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        pref = {}
    selected = pref.get("voice")
    if selected in piper.installed(directory) and selected.startswith(family + "_"):
        voice = selected
    elif voice not in piper.installed(directory):
        local = piper.choices(directory, loc)
        if local:
            voice = local[0]
    names = {
        "en": "English",
        "pl": "Polish",
        "hr": "Croatian",
        "cs": "Czech",
        "el": "Greek",
        "ru": "Russian",
        "de": "German",
        "fr": "French",
        "nl": "Dutch",
        "it": "Italian",
        "es": "Spanish",
        "pt": "Portuguese",
        "da": "Danish",
        "fi": "Finnish",
        "no": "Norwegian",
        "sv": "Swedish",
    }
    title = f"{names[family]} / {voice.partition('-')[2].split('-')[0].capitalize()}"
    model = directory / (voice + ".onnx")
    if voice in MODELS:
        files = MODELS[voice]
        if not all(
            matches(directory / (voice + ext), info)
            for ext, info in zip((".onnx", ".onnx.json"), files, strict=True)
        ):
            size = sum(item["bytes"] for item in files) / 1e6
            publish(root, f"ASK {title} ({size:.1f} MB)")
            while not (root / "confirm").exists():
                if not running():
                    return
                time.sleep(0.08)
            if not running() or piper.detected(game) != loc:
                publish(root, "ERROR Language changed. Please try again.")
                return

            def progress(n):
                publish(root, f"BUSY {title}   {n}%")

            progress(0)
            try:
                if not install(directory, voice, progress, running):
                    return
            except (OSError, ValueError, EOFError):
                traceback.print_exc()
                publish(
                    root,
                    "ERROR Download or file verification failed. Check connection and disk space, then retry.",
                )
                return
    if not running():
        return
    publish(root, f"BUSY Loading {title}")
    args = SimpleNamespace(
        engine="piper",
        language=family,
        model=model,
        reference=None,
        transcript=None,
        toolkit=None,
        speaker=int(pref.get("speaker", 0)) if selected == voice else 0,
        speed=float(pref.get("speed", 1)),
        cache=piper.HOME / "cache",
    )
    speak = narrator.load(args)
    render = narrator.renderer(args, speak)
    (root / "silent.txt").write_text(
        "\n".join(sorted(narrator.silent_ids(game))), encoding="ascii"
    )
    if not running():
        return
    publish(root, "READY " + title)
    narrator.serve(root, render, running)
    narrator.trim(args.cache)


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        import onnxruntime
        from piper_tts import PiperVoice
        from piper_tts.phonemize_espeak import EspeakPhonemizer

        assert MODELS and PiperVoice and onnxruntime.get_available_providers()
        assert EspeakPhonemizer().phonemize("en-us", "Hello")
        sys.exit(0)

    parser = argparse.ArgumentParser()
    parser.add_argument("session", type=Path)
    parser.add_argument("game", type=Path)
    parser.add_argument("pid", type=int)
    args = parser.parse_args()
    alive = parent_alive(args.pid)
    folder = args.game.parent / "voices"
    if not (args.game.parent / "piper-env").is_dir():
        folder = piper.HOME / "voices"
    try:
        run(args.session, args.game, folder, alive)
    except Exception:  # noqa: BLE001 - send startup failures back to the overlay
        traceback.print_exc()
        publish(
            args.session,
            "ERROR Piper could not load this voice. Check the installation and retry.",
        )
    finally:
        if not alive():
            for name in (
                "question",
                "reading",
                "status",
                "silent.txt",
                "confirm",
                "stop",
            ):
                (args.session / name).unlink(missing_ok=True)
            try:
                args.session.rmdir()
            except OSError:
                pass
