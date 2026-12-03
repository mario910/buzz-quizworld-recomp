"""Unattended entry point to the same private pipeline as the setup wizard."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import threading

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from launcher.setup_pipeline import Inputs, fingerprint, firmware_identity, prepare

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--recomplauncher", action="store_true", help=argparse.SUPPRESS)
parser.add_argument("--game", default="")
parser.add_argument("--firmware", default="")
parser.add_argument("--keys", default="", help="Private JSON/scetool key file; required for encrypted SELF/PUP inputs")
parser.add_argument("--update", default="")
parser.add_argument("--jobs", type=int, default=6)
parser.add_argument("--upscaler", action="store_true", help="Install the optional Real-ESRGAN texture tool")
parser.add_argument("--resume", type=Path)
parser.add_argument("--cancel-file", type=Path, help=argparse.SUPPRESS)
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--import-only", action="store_true")
mode.add_argument("--dist", action="store_true", help="Build and publish the standalone game")
parser.add_argument("--accept-rebuilt", action="store_true", help="Explicitly verify/register a rebuilt EXE against its build manifest")
parser.add_argument("--keep-build-files", action="store_true",
                    help="Retain the standalone session's generated sources, build output and imports after publication")
args = parser.parse_args()
if args.recomplauncher and (not args.dist or sys.platform != "win32"):
    parser.error("--recomplauncher requires --dist on Windows")
if not args.recomplauncher and (not args.game or not args.firmware):
    parser.error("--game and --firmware are required")
if args.keep_build_files and not args.dist:
    parser.error("--keep-build-files applies to --dist")
cancel = threading.Event()
if args.cancel_file:
    def watch_cancel():
        while not cancel.wait(0.25):
            if args.cancel_file.exists():
                cancel.set()
    threading.Thread(target=watch_cancel, daemon=True).start()
def log(message):
    print(message, flush=True)


def rebuild_managed(project):
    from launcher.game_update import update_game

    # A launcher update can omit the inputs and rebuild from the installed copy.
    # An explicit new selection must never silently rebuild the old copy instead.
    if args.game:
        if not args.firmware:
            raise ValueError("Select the original firmware in Easy Setup to verify the chosen inputs.")
        record = project / "dist/runtime/recomplauncher-inputs.json"
        if not record.is_file():
            raise ValueError("This copy was prepared outside Easy Setup. Play the existing build or use a separate installation to prepare another disc.")
        saved = json.loads(record.read_text(encoding="utf-8"))
        selected = {
            "game": fingerprint(args.game, cancel, log),
            "firmware": firmware_identity(args.firmware),
            "keys": fingerprint(args.keys, cancel) if args.keys else None,
            "update": fingerprint(args.update, cancel) if args.update else None,
        }
        if any(saved.get(key) != value for key, value in selected.items()):
            raise ValueError("The chosen inputs differ from this installed copy. Use a separate installation to prepare different files.")
    updated = update_game(project, project / "dist", args.jobs, log, cancel, bundled_only=True)
    log("progress 1 Ready" if updated else "progress 1 Already built")


project = Path(__file__).resolve().parents[1]


def download_keys():
    from launcher.ps3_crypto import KeyStore
    from launcher.setup_pipeline import reject_links_below

    keyfile = project / "runtime/keys/downloaded/ps3.keys"
    reject_links_below(project, keyfile)
    if keyfile.is_file():
        try:
            cached = KeyStore(keyfile)
            cached.named_key("pup_hmac", 64)
            for name in ("np_klic_key", "np_klic_free"):
                cached.named_key(name, 16)
            if all(cached.candidates(category, kind, 0) for category, kind in ((1, 4), (1, 8), (3, 0))):
                log("Using the cached PS3 system key file.")
                return str(keyfile)
        except ValueError:
            pass
    log("Downloading and verifying the shared PS3 system key sources.")
    native = project.parent / "BuzzPrepare.exe"
    try:
        result = subprocess.run([native, "--download-shared-keys", project], check=False, timeout=40,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    except subprocess.TimeoutExpired as exc:
        raise ValueError("PS3 key retrieval timed out. Retry or select a PS3 system key file in Easy Setup.") from exc
    if result.returncode or not keyfile.is_file():
        raise ValueError("Automatic PS3 key retrieval failed. Retry or select a PS3 system key file in Easy Setup.")
    return str(keyfile)


try:
    if args.recomplauncher and (project / "dist").exists():
        rebuild_managed(project)
        sys.exit(0)
    session, state = prepare(Inputs(args.game, args.firmware, args.keys, args.update, args.jobs, args.upscaler),
                             project, log,
                             cancel, resume=args.resume, build=not args.import_only, accept_rebuilt=args.accept_rebuilt,
                             standalone=args.dist, keep_build_files=args.keep_build_files,
                             automatic_keys=download_keys if args.recomplauncher else None)
    print("SESSION=" + str(session))
    print("PROFILE=" + state["profile"]["key"])
    if args.recomplauncher:
        log("progress 1 Ready")
except (ValueError, OSError, RuntimeError) as exc:
    print("Preparation stopped: " + str(exc), file=sys.stderr)
    sys.exit(1)
