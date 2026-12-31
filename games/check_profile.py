"""Verify the title, executable and source family before configuring an SDK."""
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from launcher.game_profiles import identify


def check(family, root):
    if family == "quiztv-100":
        report = json.loads((root / "probe.json").read_text(encoding="utf-8"))
        if (report["elf_sha256"] != "83c333d44a36f2c6fc7b3f3dcf56df2ce7899b39ea5b89170205e831f441bab9"
                or report.get("title_id", "BCES00305") != "BCES00305"):
            raise ValueError("Expected Quiz TV BCES00305 1.00")
        return "BCES00305"
    report = json.loads((root / "analysis/game-generation.json").read_text(encoding="utf-8"))
    if (report["format"] != "buzz-native-game-sources" or report["version"] != 1
            or report["family"] != family):
        raise ValueError(f"Expected a generated {family} manifest")
    profile = identify(report["title_id"], report["elf_sha256"])
    if not profile.buildable or profile.adapter_family != family:
        raise ValueError(f"Unverified title or executable for {family}")
    return profile.title_id


if __name__ == "__main__":
    try:
        title = check(sys.argv[1], Path(sys.argv[2]))
        if len(sys.argv) > 3 and title != sys.argv[3]:
            raise ValueError("Title changed, reconfigure the parent build")
        print(title)
    except (ValueError, KeyError, TypeError, OSError) as exc:
        sys.exit(f"Invalid game profile: {exc}")
