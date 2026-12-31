"""Resolve a manifest to a game, an edition and an independently verified binary."""
from dataclasses import asdict
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from games.quiztv import adapter as quiztv
from games.quizworld import adapter as quizworld
from games.spu import inspect_spu

ADAPTERS = {adapter.GAME.key: adapter for adapter in (quiztv, quizworld)}


def versions(game):
    prefix = game + "-"
    profiles = {}
    for edition in ADAPTERS[game].GAME.editions:
        for profile in edition.executables:
            if not profile.buildable:
                continue
            family = profile.adapter_family
            if not family.startswith(prefix) or profiles.setdefault(family, profile) != profile:
                raise ValueError(f"Invalid or ambiguous build family {family}")
    return tuple(name[len(prefix):] for name in profiles)


def resolve(family, root):
    game = family.partition("-")[0]
    if game not in ADAPTERS:
        raise ValueError(f"Unknown game adapter {game}")
    adapter = ADAPTERS[game]
    report = json.loads((root / adapter.MANIFEST).read_text(encoding="utf-8"))
    edition, profile = adapter.identify_source(family, report)
    if report.get("game_version", profile.version) != profile.version:
        raise ValueError(f"Wrong executable version for {family}")
    if not profile.buildable or profile.adapter_family != family:
        raise ValueError(f"Unverified title or executable for {family}")
    return adapter, edition, profile


def describe(family, root):
    adapter, edition, profile = resolve(family, root)
    return dict(game=adapter.GAME.key, title=edition.title_id, regions=edition.regions,
                manifest=adapter.MANIFEST, version=profile.version, sha256=profile.elf_sha256,
                family=family, media=asdict(profile.media), formats=profile.formats,
                optimizations=profile.optimizations, options=adapter.build_options(profile))


def check(family, root):
    return resolve(family, root)[1].title_id


def verify_media(directory, media):
    # Check the final regional sources, including cached disc rebindings.
    edge = (directory / "edge_decompress.cpp").read_text(encoding="utf-8")
    video = (directory / "video_queue.cpp").read_text(encoding="utf-8")
    for source, fn, expected in ((edge, "inflate_item", (media.inflate_return,)),
                                 (video, "push", media.video_push_returns),
                                 (video, "register_video_queue", (media.video_init_return,))):
        values = re.findall(r"buzz::media::" + fn + r"\s*<([^>]+)>", source)
        if len(values) != 1 or tuple(int(x.strip().rstrip("uU"), 0) for x in values[0].split(",")) != expected:
            raise ValueError(f"PPU binding mismatch for {fn} in {directory}")


def verify(family, root, title):
    adapter, edition, profile = resolve(family, root)
    if edition.title_id != title:
        raise ValueError("Title changed, reconfigure the parent build")
    verify_media(adapter.binding_directory(root, profile), profile.media)
    actual = inspect_spu(root, adapter.IMAGES)
    if actual != profile.spu:
        changed = sorted({p.image for p in set(actual) ^ set(profile.spu)})
        raise ValueError(f"SPU profile mismatch for {family}, images {changed}. Regenerate the game sources.")
    return edition.title_id


if __name__ == "__main__":
    try:
        if sys.argv[1] == "--versions":
            print(";".join(versions(sys.argv[2])))
        else:
            family, root = sys.argv[1], Path(sys.argv[2])
            if sys.argv[3:] == ["--describe"]:
                print(json.dumps(describe(family, root)))
            elif len(sys.argv) > 3:
                print(verify(family, root, sys.argv[3]))
            else:
                print(check(family, root))
    except (ValueError, KeyError, TypeError, OSError, IndexError) as exc:
        sys.exit(f"Invalid game profile: {exc}")
