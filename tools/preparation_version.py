"""Identify the stable release a preparation source snapshot was built from."""
import hashlib
import os
import re
import subprocess


# Files that feed the desktop game's code generation, compiler or shipped executable.
# Keep this list in sync when adding build inputs. Setup UI, release packaging and
# Question Studio changes do not feed the game. Submodule entries include their pins.
GAME_BUILD_PATHS = (
    "port", "games/quiztv", "ps3recomp", "cmake", "config", "third_party", "requirements.txt",
    "launcher/profile_model.py", "launcher/game_profiles.py", "launcher/paths.py", "launcher/setup_pipeline.py",
    "scripts/Build-Buzz.ps1", "scripts/build-windows.ps1", "scripts/build-native-game.ps1", "scripts/generate.ps1",
    "scripts/find-vc-runtime.ps1", "scripts/buzz-paths.ps1", "scripts/buzz-runtime-defaults.ps1",
    "tools/build-linux.py", "tools/desktop_adapters.py", "tools/codegen",
    "tools/verify-game.py", "tools/regional_ppu.py", "tools/regional_ppu_signatures.json",
    "preparation/src/common.cpp", "preparation/src/game_catalog.h", "preparation/src/game_catalog.cpp", "preparation/src/quiztv_prepare.cpp",
    "preparation/src/quiztv_codegen.cpp", "preparation/src/quiztv_templates.inc", "preparation/src/quiztv_bindings.inc",
    "preparation/src/buzz-setup.ico", "preparation/src/hle_nids.cpp", "preparation/src/hle_nids.h",
    "preparation/src/game_generate.cpp", "preparation/src/game_generate.h", "preparation/src/game_build.cpp",
    "preparation/src/elf.cpp", "preparation/src/elf.h", "preparation/src/ppu_loader.cpp",
    "preparation/src/ppu_decode.cpp", "preparation/src/ppu_decode.h", "preparation/src/ppu_emit.cpp",
    "preparation/src/ppu_emit.h", "preparation/src/ppu_functions.cpp", "preparation/src/ppu_functions.h",
    "preparation/src/ppu_scalar.cpp", "preparation/src/ppu_scalar.h", "preparation/src/ppu_templates.inc",
    "preparation/src/ppu_vector.cpp", "preparation/src/ppu_vector.h",
    "preparation/src/spu_decode.cpp", "preparation/src/spu_decode.h", "preparation/src/spu_images.cpp",
    "preparation/src/spu_images.h", "preparation/src/spu_lift.cpp", "preparation/src/spu_lift.h",
    "preparation/src/spu_workloads.cpp", "preparation/src/spu_header.inc", "preparation/src/spu_opcodes.inc",
    "preparation/src/spu_raw_profiles.inc", "preparation/src/spu_trace_exclusions.inc",
    "tools/build-preparation-tools.py",
)


def game_build_fingerprint(repo, revision):
    entries = subprocess.check_output(
        ["git", "-C", str(repo), "ls-tree", "-r", "-z", revision, "--", *GAME_BUILD_PATHS]
    )
    return hashlib.sha256(b"Buzz desktop game build v1\0" + entries).hexdigest()


def source_inventory(repo, revision, pins, files):
    releases = release_revisions(repo)
    fingerprints = {commit: game_build_fingerprint(repo, commit)
                    for commit in dict.fromkeys((revision, *releases))}
    return {"revision": revision, "base_release": base_release(repo), "releases": releases,
            "game_build_fingerprints": fingerprints, "submodules": pins, "files": sorted(files)}


def base_release(repo):
    tag = os.environ.get("GITHUB_REF_NAME", "") if os.environ.get("GITHUB_REF_TYPE") == "tag" else ""
    if not tag:
        result = subprocess.run(["git", "-C", str(repo), "describe", "--tags", "--abbrev=0",
                                 "--match", "v[0-9]*"], text=True, capture_output=True)
        tag = result.stdout.strip()
    return tag if re.fullmatch(r"v[0-9]+[.][0-9]+[.][0-9]+(?:-[1-9][0-9]*)?", tag) else None


def release_revisions(repo):
    """Resolve lightweight and annotated stable tags for older game manifests."""
    refs = subprocess.check_output([
        "git", "-C", str(repo), "for-each-ref", "--merged=HEAD", "--sort=version:refname",
        "--format=%(refname:short) %(objectname) %(*objectname)", "refs/tags/v*"
    ], text=True)
    releases = {}
    for line in refs.splitlines():
        tag, *objects = line.split()
        if re.fullmatch(r"v[0-9]+[.][0-9]+[.][0-9]+(?:-[1-9][0-9]*)?", tag):
            releases[objects[-1]] = tag
    return releases
