"""Read-only inventory of Buzz profiles, local executables and prepared games."""
import argparse
from dataclasses import asdict
import json
from pathlib import Path
import sys

from games.check_profile import ADAPTERS, describe, verify
from games.spu import fingerprint


def profiles():
    return {p.adapter_family: p for adapter in ADAPTERS.values()
            for e in adapter.GAME.editions for p in e.executables}


def inventory():
    return {
        "games": [
            dict(game=game.key, name=game.name, editions=[
                dict(title=e.title_id, regions=e.regions, update_languages=e.update_languages,
                     profiles=[p.adapter_family for p in e.executables])
                for e in game.editions])
            for game in (adapter.GAME for adapter in ADAPTERS.values())],
        "executables": {family: asdict(profile) for family, profile in profiles().items()},
    }


def identify(digest, title=None):
    # A shared ELF alone cannot establish the region or the installed languages.
    matches = [dict(game=a.GAME.key, title=e.title_id, family=p.adapter_family, version=p.version)
               for a in ADAPTERS.values() for e, p in a.GAME.matches(digest, title)]
    if not matches:
        raise ValueError(f"No supported executable for SHA-256 {digest}")
    return matches


def discover(directory):
    if not directory.is_dir():
        raise ValueError(f"Missing library directory {directory}")
    for root in sorted(directory.iterdir()):
        if not root.is_dir():
            continue
        manifests = [root / a.MANIFEST for a in ADAPTERS.values() if (root / a.MANIFEST).is_file()]
        if not manifests:
            continue
        if len(manifests) != 1:
            raise ValueError(f"Mixed generation manifests in {root}")
        data = json.loads(manifests[0].read_text(encoding="utf-8"))
        matches = identify(data["elf_sha256"], data.get("title_id"))
        if len(matches) != 1:
            raise ValueError(f"Ambiguous edition in {root}")
        family = matches[0]["family"]
        info = describe(family, root)
        if root / info["manifest"] != manifests[0]:
            raise ValueError(f"Wrong manifest type in {root}")
        yield dict(root=root.resolve().as_posix(), **info)


def compare(first, second):
    known = profiles()
    a, b = known[first], known[second]
    matches = [dict(kind=x.kind, first=x.image, second=y.image, sha256=x.sha256)
               for x in a.spu for y in b.spu if (x.kind, x.sha256) == (y.kind, y.sha256)]
    return dict(first=first, second=second, same_media_bindings=a.media == b.media,
                common_formats=sorted(set(a.formats) & set(b.formats)),
                common_optimizations=sorted(set(a.optimizations) & set(b.optimizations)),
                matching_fingerprints=matches)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--elf", type=Path)
    mode.add_argument("--compare", nargs=2, choices=profiles())
    mode.add_argument("--scan", type=Path)
    parser.add_argument("--title")
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if args.title and not args.elf:
        parser.error("--title requires --elf")
    if args.verify and not args.scan:
        parser.error("--verify requires --scan")
    try:
        if args.elf:
            result = identify(fingerprint(args.elf), args.title)
        elif args.compare:
            result = compare(*args.compare)
        elif args.scan:
            result = list(discover(args.scan))
            if args.verify:
                for entry in result:
                    verify(entry["family"], Path(entry["root"]), entry["title"])
                    entry["verified"] = True
        else:
            result = inventory()
    except (OSError, KeyError, TypeError, ValueError) as exc:
        sys.exit(f"Invalid Buzz library: {exc}")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
