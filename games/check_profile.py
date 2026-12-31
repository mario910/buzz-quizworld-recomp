"""Verify the title, executable and source family before configuring an SDK."""
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from games.quiztv import adapter as quiztv
from games.quizworld import adapter as quizworld

ADAPTERS = {"quiztv": quiztv, "quizworld": quizworld}


def describe(family, root):
    game = family.partition("-")[0]
    if game not in ADAPTERS:
        raise ValueError(f"Unknown game adapter {game}")
    adapter = ADAPTERS[game]
    report = json.loads((root / adapter.MANIFEST).read_text(encoding="utf-8"))
    return {"title": adapter.identify_source(family, report), "manifest": adapter.MANIFEST}


def check(family, root):
    return describe(family, root)["title"]


if __name__ == "__main__":
    try:
        profile = describe(sys.argv[1], Path(sys.argv[2]))
        if sys.argv[3:] == ["--describe"]:
            print(json.dumps(profile))
        else:
            if len(sys.argv) > 3 and profile["title"] != sys.argv[3]:
                raise ValueError("Title changed, reconfigure the parent build")
            print(profile["title"])
    except (ValueError, KeyError, TypeError, OSError) as exc:
        sys.exit(f"Invalid game profile: {exc}")
