#!/usr/bin/env python3
"""Write the on-device build recipe of the Android game module.

    module_recipe.py COMPILE_COMMANDS WORKSPACE REPO SYSROOT OUT

COMPILE_COMMANDS comes from a split build (-PbuzzGameModule=true) of the
workspace's game version; the libbuzzgame entries are the exact commands the
device must run. Paths become placeholders the device resolves:

    @WS@       the BuzzPrepare workspace on the device
    @SRC@      repository sources/headers shipped in the module kit
    @SYSROOT@  the NDK sysroot shipped in the module kit
    @GEN@      the CMake build directory (only optional include paths)

The compiler path, outputs and dependency-file flags are dropped; the device
adds -resource-dir, -c, -o. Identical flag lists are stored once. The recipe
holds file names and flags only, never game content.
"""
import json
import os
import shlex
import sys


def main():
    commands, workspace, repo, sysroot, out = sys.argv[1:6]
    workspace = os.path.realpath(workspace)
    repo = os.path.realpath(repo)
    sysroot = os.path.realpath(sysroot)
    entries = json.load(open(commands))
    module = [e for e in entries if "libbuzzgame.dir" in e.get("output", e["command"])]
    if not module:
        raise SystemExit("no libbuzzgame entries: configure with -PbuzzGameModule=true")
    build_dir = os.path.realpath(module[0]["directory"])
    generation = json.load(open(os.path.join(workspace, "analysis", "game-generation.json")))

    roots = sorted([(workspace, "@WS@"), (repo, "@SRC@"), (sysroot, "@SYSROOT@"),
                    (build_dir, "@GEN@")], key=lambda r: len(r[0]), reverse=True)

    def place(path):
        real = os.path.realpath(path) if os.path.isabs(path) else path
        for root, token in roots:
            if real == root or real.startswith(root + "/"):
                return token + real[len(root):]
        return None

    def rewrite(arg):
        for prefix in ("-I", "-isystem", "--sysroot=", "-include", "-iquote"):
            if arg.startswith(prefix) and len(arg) > len(prefix):
                mapped = place(arg[len(prefix):])
                if mapped is None:
                    raise SystemExit(f"unmapped path in {arg}")
                return prefix + mapped
        if arg.startswith("/"):
            mapped = place(arg)
            if mapped is None:
                raise SystemExit(f"unmapped path {arg}")
            return mapped
        return arg

    sets, units = [], []
    for entry in module:
        args = shlex.split(entry["command"])[1:]
        source = os.path.realpath(os.path.join(entry["directory"], entry["file"]))
        flags, skip = [], False
        for i, arg in enumerate(args):
            if skip:
                skip = False
                continue
            if arg in ("-o", "-MF", "-MT"):
                skip = True
                continue
            if arg in ("-c", "-MD") or os.path.realpath(os.path.join(entry["directory"], arg)) == source:
                continue
            flags.append(rewrite(arg))
        if flags not in sets:
            sets.append(flags)
        unit = {"source": place(source), "flags": sets.index(flags)}
        if source == os.path.join(build_dir, "buzz_game_family.c"):
            unit = {"source": "buzz_game_family.c", "generated": "family", "flags": sets.index(flags)}
        if unit["source"] is None:
            raise SystemExit(f"unmapped source {source}")
        unit["size"] = os.path.getsize(source) if os.path.exists(source) else 0
        units.append(unit)
    # Largest first: the long translation units start early on the device.
    units.sort(key=lambda u: u["size"], reverse=True)
    recipe = {"format": "buzz-android-module-recipe", "version": 1,
              "family": generation["family"], "elf_sha256": generation["elf_sha256"],
              "flag_sets": sets, "units": units}
    with open(out, "w", newline="\n") as f:
        json.dump(recipe, f, indent=1)
        f.write("\n")
    print(f"{out}: {len(units)} units, {len(sets)} flag sets")


if __name__ == "__main__":
    main()
