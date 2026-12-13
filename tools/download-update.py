"""BuzzSetup helper for verified PS3 game updates."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from launcher.game_updates import download


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--cancel-file", type=Path)
    args = parser.parse_args()

    class Cancel:
        def is_set(self):
            return args.cancel_file is not None and args.cancel_file.exists()

    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8", errors="replace")
    try:
        package = download(args.game, args.output_dir, Cancel(), lambda msg: print(msg, flush=True))
    except (OSError, ValueError, RuntimeError) as exc:
        print(f"Update download stopped: {exc}", file=sys.stderr)
        return 1
    print(f"UPDATE_PKG={package}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
