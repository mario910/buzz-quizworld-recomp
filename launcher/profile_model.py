"""Immutable game metadata shared by the desktop launcher and developer builds."""
from dataclasses import dataclass
import json
from pathlib import Path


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

# Legacy Python consumers share the same data embedded in BuzzPrepare.
CATALOG = json.loads((Path(__file__).resolve().parents[1] / "config/game-profiles.json").read_text(encoding="utf-8"))
if CATALOG["schema"] != 1:
    raise ValueError("Unsupported game profile catalog")


def _load():
    sets = {key: tuple(SpuProgram(**p) for p in programs)
            for key, programs in CATALOG["spu_sets"].items()}
    executables = {}
    for family, spec in CATALOG["executables"].items():
        fields = spec.copy()
        fields.pop("bindings")
        media = fields.pop("media").copy()
        media["video_push_returns"] = tuple(media["video_push_returns"])
        for key in ("formats", "optimizations", "build_switches"):
            fields[key] = tuple(fields[key])
        fields["runtime_defaults"] = tuple(map(tuple, fields["runtime_defaults"]))
        programs = sets[fields.pop("spu_set")]
        executables[family] = ExecutableProfile(adapter_family=family, media=MediaBindings(**media),
                                                spu=programs, **fields)
    games = {}
    for spec in CATALOG["games"]:
        editions = tuple(Edition(e["title"], tuple(e["regions"]),
                                 tuple(executables[key] for key in e["profiles"]),
                                 tuple(e["update_languages"])) for e in spec["editions"])
        games[spec["game"]] = Game(spec["game"], spec["name"], editions)
    return games, executables


GAMES, EXECUTABLES = _load()
