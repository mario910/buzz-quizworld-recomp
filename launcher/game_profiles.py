"""Exact executable identities; detection is NOT the same as build compatibility."""
from dataclasses import dataclass

from launcher.paths import EXPECTED_ELF_SHA256
from launcher.profile_model import Edition, ExecutableProfile, Game, MediaBindings
from launcher import quizworld_spu


@dataclass(frozen=True)
class Profile:
    key: str
    title_id: str
    version: str
    elf_sha256: str
    buildable: bool
    note: str
    adapter_family: str = "unvalidated"
    build_switches: tuple[str, ...] = ()
    native_spu_float: bool = False  # Unreviewed versions must not inherit an optimized default.
    runtime_defaults: tuple[tuple[str, str], ...] = ()

    def compiler_options(self):
        return {"NativeSpuFloat": self.native_spu_float, **{name: True for name in self.build_switches}}


# Language banks shipped by each verified 1.02 PKG. All use the same ELF.
UPDATE_102_LANGUAGES = {
    "BCES00647": ("CRO", "CZE", "GRC", "POL", "RUS"),
    "BCES00644": ("DEU", "FRA", "INE", "ITA", "NLD"),
    "BCES00645": ("ESP", "INE", "PRT"),
    "BCES00440": ("AUS", "GBR", "INE"),
    "BCES00646": ("DNK", "FIN", "INE", "NOR", "SWE"),
    "BCUS98209": ("USA",),
}


_SWITCHES = ("NativeCompletion", "NativeImage40", "NativeImage39", "NativeImage36",
             "ResultGuardFP", "StageF", "NativeImage7", "MStreamModules")
_FORMATS = ("PAK", "SDAT", "EDGE", "Sofdec", "MultiStream")
_NATIVE = ("geometry", "animation", "video", "audio", "completion")


def _disc(family, digest, media, note, job_profile):
    return ExecutableProfile(family, "1.00", digest, media, quizworld_spu.DISC, _FORMATS, _NATIVE,
                             note, build_switches=_SWITCHES, native_spu_float=True,
                             runtime_defaults=(("BUZZ_NATIVE_COMPLETION", "2"),),
                             native_job_profile=job_profile)


EU100 = _disc(
    "quizworld-eu100", "6b07344c81a669174586ea637634f3b522eb91a7824e9e88623581b88d0405a8",
    MediaBindings(0x335430, (0x4A3A34, 0x4A3D9C), 0x4A40F0),
    "EU 1.00 experimental profile. Menus and native job replay tested on Polish assets; "
    "other language assets and full gameplay still need validation.", "eu100-vulkan-native-v1")
US100 = _disc(
    "quizworld-us100", "fb78b9e6d30ba5eaa76b7e31bc3afa838736dcb5cde40fc602a628f2305ebb5d",
    MediaBindings(0x335058, (0x4A365C, 0x4A39C4), 0x4A3D18),
    "US original-disc profile: menus, fresh profiles and standard two-player questions/scoring tested. "
    "See README for remaining limitations.", "us100-vulkan-native-v1")
UPDATE102 = ExecutableProfile(
    "quizworld-102-verified", "1.02", EXPECTED_ELF_SHA256,
    MediaBindings(0x333340, (0x4906D4, 0x490A30), 0x490D84), quizworld_spu.UPDATE,
    _FORMATS, _NATIVE, "Verified generation/native-adapter profile; see README for gameplay limitations.",
    build_switches=_SWITCHES, native_spu_float=True, common_vulkan_defaults=True)

# BCES00440 carries both UK and Australian assets. Neither changes the EBOOT.
QUIZ_WORLD = Game("quizworld", "Buzz! Quiz World", (
    Edition("BCES00647", ("EU",), (EU100, UPDATE102), UPDATE_102_LANGUAGES["BCES00647"]),
    Edition("BCES00644", ("EU",), (EU100, UPDATE102), UPDATE_102_LANGUAGES["BCES00644"]),
    Edition("BCES00645", ("EU",), (EU100, UPDATE102), UPDATE_102_LANGUAGES["BCES00645"]),
    Edition("BCES00440", ("EU", "AU"), (EU100, UPDATE102), UPDATE_102_LANGUAGES["BCES00440"]),
    Edition("BCES00646", ("EU",), (EU100, UPDATE102), UPDATE_102_LANGUAGES["BCES00646"]),
    Edition("BCUS98209", ("US",), (US100, UPDATE102), UPDATE_102_LANGUAGES["BCUS98209"]),
))


def _launcher_profile(edition, executable):
    # Preserve the serialized setup state, display versions and installation keys.
    update = executable is UPDATE102
    suffix = "102" if update else "disc"
    return Profile(f"{edition.title_id.lower()}-{suffix}", edition.title_id,
                   executable.version if update else "1.00 / original disc",
                   executable.elf_sha256, executable.buildable, executable.note,
                   executable.adapter_family, executable.build_switches,
                   executable.native_spu_float, executable.runtime_defaults)


PROFILES = tuple(_launcher_profile(edition, executable)
                 for executable in (UPDATE102, EU100, US100)
                 for edition in QUIZ_WORLD.editions if executable in edition.executables)

KNOWN_TITLE_IDS = frozenset(profile.title_id for profile in PROFILES)


def identify_elf(digest):
    """Identify executable code without inventing a disc region for ELF-only checks."""
    matches = [profile for profile in PROFILES if profile.elf_sha256 == digest]
    if not matches or len({profile.adapter_family for profile in matches}) != 1:
        raise ValueError("Unsupported or ambiguous executable SHA-256: " + digest)
    return matches[0]


def identify(title_id, digest):
    for profile in PROFILES:
        if profile.title_id == title_id and profile.elf_sha256 == digest:
            return profile
    raise ValueError(f"Unsupported executable for {title_id}: SHA-256 {digest}. "
                     "Another region/language release needs its own tested profile; hash guards are not bypassed.")
