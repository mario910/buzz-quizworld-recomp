"""Exact executable identities; detection is NOT the same as build compatibility."""
from dataclasses import dataclass

from launcher.profile_model import EXECUTABLES, GAMES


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


QUIZ_WORLD = GAMES["quizworld"]
EU100 = EXECUTABLES["quizworld-eu100"]
US100 = EXECUTABLES["quizworld-us100"]
UPDATE102 = EXECUTABLES["quizworld-102-verified"]
UPDATE_102_LANGUAGES = {e.title_id: e.update_languages for e in QUIZ_WORLD.editions}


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
