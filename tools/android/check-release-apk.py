#!/usr/bin/env python3
"""Verify that the public APK contains the on-device builder and no lifted game."""

import argparse
import io
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import tempfile
import zipfile


def check(apk_path, llvm_nm):
    abi = "lib/arm64-v8a/"
    required_libraries = {
        "libmain.so",
        "libSDL2.so",
        "libbuzzprepare.so",
        "libQt6Core_arm64-v8a.so",
        "libQt6Network_arm64-v8a.so",
        "libclang.so",
        "liblld.so",
        "libc++_shared.so",
        "libbuzz_vulkan.so",
    }
    recipes = {"quizworld-eu100", "quizworld-us100", "quizworld-102-verified"}
    game_suffixes = {".elf", ".self", ".iso", ".pkg", ".pup", ".edat", ".rap", ".rif", ".sprx"}
    kit_path = "assets/buzz-module-kit.zip"
    with zipfile.ZipFile(apk_path) as apk:
        names = set(apk.namelist())
        missing = {abi + library for library in required_libraries} - names
        if missing or kit_path not in names:
            raise SystemExit(f"APK is missing the module kit or runtime libraries: {sorted(missing)}")
        for name in sorted(required_libraries):
            with apk.open(abi + name) as library:
                elf = library.read(20)
            if elf[:6] != b"\x7fELF\x02\x01" or int.from_bytes(elf[18:20], "little") != 183:
                raise SystemExit(f"APK library is not an ARM64 ELF: {name}")
        with tempfile.TemporaryDirectory() as work:
            shell = Path(work) / "libmain.so"
            with apk.open(abi + shell.name) as src, shell.open("wb") as dest:
                shutil.copyfileobj(src, dest)
            symbols = subprocess.check_output(
                [llvm_nm, "--dynamic", "--defined-only", "--format=posix", shell], text=True)
            required_exports = {"buzz_audio_compressor_run", "spu_native_extra_fp_mode",
                                "spu_native_image39_fp_mode", "spu_indirect_branch_mt"}
            exports = {line.split()[0] for line in symbols.splitlines() if line}
            if missing := required_exports - exports:
                raise SystemExit(f"APK shell is missing module dependencies: {sorted(missing)}")
        with zipfile.ZipFile(io.BytesIO(apk.read(kit_path))) as kit:
            kit_names = set(kit.namelist())
            required = {f"recipes/{family}.json" for family in recipes}
            required |= {"src/port/CMakeLists.txt", "sysroot/usr/include/stdio.h",
                         "lib/clang/21/include/stddef.h", "licenses/THIRD_PARTY_NOTICES.md",
                         "licenses/llvm/llvm.txt", "licenses/android-ndk/NOTICE"}
            if missing := required - kit_names:
                raise SystemExit(f"Module kit is incomplete: {sorted(missing)}")
        for name in names | kit_names:
            path = PurePosixPath(name.lower())
            if (path.suffix in game_suffixes or
                    path.name in {"libbuzzgame.so", "game-generation.json", "android-adapters.json"} or
                    {"recompiled", "fw_spu", "host-disc100"} & set(path.parts)):
                raise SystemExit(f"APK contains game-derived or firmware input: {name}")
    print("Verified ARM64 shell, preparation libraries and all three recipes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("apk")
    parser.add_argument("--llvm-nm", required=True, help="Host llvm-nm from the Android NDK")
    args = parser.parse_args()
    check(args.apk, args.llvm_nm)
