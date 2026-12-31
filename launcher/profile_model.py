"""Immutable game metadata shared by the desktop launcher and developer builds."""
from dataclasses import dataclass


@dataclass(frozen=True)
class MediaBindings:
    inflate_return: int
    video_push_returns: tuple[int, int]
    video_init_return: int
    queue_bytes: int = 128
    item_bytes: int = 16
    owner_offset: int = 0x74


@dataclass(frozen=True)
class SpuProgram:
    image: int
    name: str
    # Embedded image bytes or the sorted list of raw workload FNV registrations.
    kind: str
    sha256: str


@dataclass(frozen=True)
class ExecutableProfile:
    adapter_family: str
    version: str
    elf_sha256: str
    media: MediaBindings
    spu: tuple[SpuProgram, ...]
    formats: tuple[str, ...]
    optimizations: tuple[str, ...]
    note: str
    buildable: bool = True
    build_switches: tuple[str, ...] = ()
    native_spu_float: bool = False
    runtime_defaults: tuple[tuple[str, str], ...] = ()
    native_job_profile: str = ""
    common_vulkan_defaults: bool = False


@dataclass(frozen=True)
class Edition:
    title_id: str
    regions: tuple[str, ...]
    executables: tuple[ExecutableProfile, ...]
    update_languages: tuple[str, ...] = ()


@dataclass(frozen=True)
class Game:
    key: str
    name: str
    editions: tuple[Edition, ...]

    def matches(self, digest, title_id=None):
        return tuple((edition, profile)
                     for edition in self.editions
                     if title_id is None or edition.title_id == title_id
                     for profile in edition.executables if profile.elf_sha256 == digest)

    def resolve(self, title_id, digest):
        matches = self.matches(digest, title_id)
        if not title_id or len(matches) != 1:
            raise ValueError(f"Unsupported or ambiguous executable for {title_id}: SHA-256 {digest}")
        return matches[0]
