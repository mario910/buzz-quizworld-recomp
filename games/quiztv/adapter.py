"""Quiz TV source qualification for the reviewed probe."""
from pathlib import Path

from launcher.profile_model import GAMES, EXECUTABLES

MANIFEST = "probe.json"
IMAGES = "images"
GAME = GAMES["quiztv"]
EU100 = EXECUTABLES["quiztv-100"]


def identify_source(family, report):
    # Older probes omitted title_id. Only infer it for an unambiguous digest.
    digest = report["elf_sha256"]
    if "title_id" not in report:
        matches = GAME.matches(digest)
        if len(matches) != 1:
            raise ValueError("Quiz TV probe requires a qualified title ID")
        return matches[0]
    return GAME.resolve(report["title_id"], digest)


def binding_directory(root, profile):
    return Path(__file__).resolve().parent


def build_options(profile):
    return ["-DQUIZTV_NAMED_BINARY=ON"]
