"""Quiz World source qualification uses the launcher's reviewed executable matrix."""
from pathlib import Path

from launcher.game_profiles import QUIZ_WORLD as GAME

MANIFEST = "analysis/game-generation.json"
IMAGES = "analysis/spu-images"


def identify_source(family, report):
    if (report["format"] != "buzz-native-game-sources" or report["version"] != 1
            or report["family"] != family):
        raise ValueError(f"Expected a generated {family} manifest")
    return GAME.resolve(report["title_id"], report["elf_sha256"])


def binding_directory(root, profile):
    if profile.native_job_profile:
        return root / "analysis/host-disc100/port"
    return Path(__file__).resolve().parents[2] / "port"


def build_options(profile):
    options = []
    if profile.native_job_profile:
        options.append("-DPORT_NATIVE_JOB_PROFILE=" + profile.native_job_profile)
    flag = "@VULKAN@" if profile.common_vulkan_defaults else "OFF"
    options.append("-DBUZZ_DEVELOPER_COMMON_DEFAULTS=" + flag)
    return options
