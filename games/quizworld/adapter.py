"""Quiz World source qualification uses the launcher's reviewed executable matrix."""
from launcher.game_profiles import identify

MANIFEST = "analysis/game-generation.json"


def identify_source(family, report):
    if (report["format"] != "buzz-native-game-sources" or report["version"] != 1
            or report["family"] != family):
        raise ValueError(f"Expected a generated {family} manifest")
    profile = identify(report["title_id"], report["elf_sha256"])
    if not profile.buildable or profile.adapter_family != family:
        raise ValueError(f"Unverified title or executable for {family}")
    return profile.title_id
