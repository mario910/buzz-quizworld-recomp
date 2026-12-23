"""Build a stored .buzzmod from a trusted source folder using only Python 3."""
import argparse
import json
from pathlib import Path
from zipfile import ZipFile, ZipInfo


def build(root, output):
    root, output = root.resolve(strict=True), output.resolve()
    if root in output.parents or output.suffix != ".buzzmod":
        raise ValueError("Choose a .buzzmod output outside the source folder")
    files = sorted(root.rglob("*"))
    if any(p.is_symlink() for p in files):
        raise ValueError("Links are not supported")
    manifest = json.loads((root / "manifest.json").read_text(encoding="utf-8"))
    api = manifest["apiVersion"]
    if api in (4, 5) and {"event", "events", "hooks"} & manifest.keys():
        raise ValueError("Declare API 4 events and hooks in Lua")
    if api not in (1, 2, 3, 4, 5):
        raise ValueError("Unknown API version")
    if api == 5 and manifest.get("type") == "studio":
        if not (root / manifest["studio"]["entry"]).is_file():
            raise ValueError("Missing Studio tool")
    elif api == 5 and manifest.get("type") == "assets":
        if not manifest.get("resources", {}).get("id") or not (root / manifest["studio"]["entry"]).is_file():
            raise ValueError("Missing resource provider or Studio tool")
    elif api == 2 and manifest.get("type") == "assets":
        import re
        paths = [p.relative_to(root).as_posix() for p in files if p.is_file() and p != root / "manifest.json"]
        allowed = re.compile(
            r"assets/(?:GLOBAL(?:SCRIPTS)?[.]PAK|CHRSND[0-9]{2}[.]PAK|"
            r"BCES00647_(?:GLOBALSCRIPTS[.]SDAT|(?:POL|CRO|CZE|GRC|RUS)(?:[.]EDAT|SCRIPTS[.]SDAT)))"
        )
        if not paths or any(not allowed.fullmatch(p) for p in paths):
            raise ValueError("Invalid asset layout")
    elif api == 3 and manifest.get("type") == "scriptPatch":
        if not isinstance(manifest.get("patches"), list) or not manifest["patches"]:
            raise ValueError("Missing source patches")
    elif api in (4, 5) and manifest.get("type") == "roundLibrary":
        if root / manifest["entry"] not in files:
            raise ValueError("Missing library entry")
    elif api >= 2:
        if manifest.get("type") != "gameplay" and not (api >= 3 and manifest.get("type") == "frontend"):
            raise ValueError("Unknown gameplay package type")
        entry = manifest["entry"]
        if not entry.startswith("scripts/") or not entry.endswith(".lua") or root / entry not in files:
            raise ValueError("Missing gameplay entry point")
    with ZipFile(output, "x") as archive:
        for path in files:
            if path.is_file():
                archive.writestr(ZipInfo(path.relative_to(root).as_posix()), path.read_bytes())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    build(args.folder, args.output)
