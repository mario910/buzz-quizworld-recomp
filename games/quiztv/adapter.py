"""Quiz TV source qualification for the reviewed probe."""
from pathlib import Path

from launcher.profile_model import Edition, ExecutableProfile, Game, MediaBindings
from games.quiztv.profiles_spu import DISC

MANIFEST = "probe.json"
IMAGES = "images"

EU100 = ExecutableProfile(
    "quiztv-100", "1.00", "83c333d44a36f2c6fc7b3f3dcf56df2ce7899b39ea5b89170205e831f441bab9",
    MediaBindings(0x4BAE2C, (0x441D9C, 0x442104), 0x442458), DISC,
    ("PAK", "EDGE", "Sofdec", "MultiStream"), ("geometry", "animation", "video", "audio"),
    "Developer probe for the Polish Special Edition. Launcher installation is not supported.")
GAME = Game("quiztv", "Buzz! Quiz TV", (Edition("BCES00305", ("EU",), (EU100,)),))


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
