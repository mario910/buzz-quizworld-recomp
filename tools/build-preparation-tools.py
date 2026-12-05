"""Build the native player tool bundle on the release build machine."""

import argparse
import hashlib
from importlib.metadata import distribution
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory
from urllib.request import urlopen

from preparation_tool_bundle import validate_tool_bundle


ROOT = Path(__file__).resolve().parents[1]
DEPS = {
    "ps3_vk_headers": "LICENSE.md",
    "ps3_spirv_headers": "LICENSE",
    "ps3_spirv_tools": "LICENSE",
    "ps3_glslang": "LICENSE.txt",
    "imgui": "LICENSE.txt",
}
LLVM_VERSION = "21.1.5"
LLVM_LICENSES = {
    "llvm": "8d85c1057d742e597985c7d4e6320b015a9139385cff4cbae06ffc0ebe89afee",
    "clang": "ebcd9bbf783a73d05c53ba4d586b8d5813dcdf3bbec50265860ccc885e606f47",
    "lld": "f7891568956e34643eb6a0db1462db30820d40d7266e2a78063f2fe233ece5a0",
    "compiler-rt": "1a8f1058753f1ba890de984e48f0242a3a5c29a6a8f2ed9fd813f36985387e8d",
}


def source_pins():
    # Read the same pinned inputs used by the port's source build.
    config = (ROOT / "ps3recomp/cmake/VulkanDependencies.cmake").read_text()
    config += (ROOT / "cmake/BuzzImGui.cmake").read_text()
    return dict((name, (url, digest)) for name, url, digest in re.findall(
        r"FetchContent_Declare\((\w+)\s+URL (https://\S+)\s+URL_HASH SHA256=([a-f0-9]{64})", config
    ))


def fetch(url, digest, output):
    with urlopen(url, timeout=60) as response, output.open("wb") as stream:
        shutil.copyfileobj(response, stream)
    actual = hashlib.sha256()
    with output.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            actual.update(block)
    if digest != actual.hexdigest():
        raise ValueError(f"{url} did not match its pinned SHA-256.")


def source_tree(name, pin, scratch):
    archive = scratch / f"{name}.tar.gz"
    fetch(*pin, archive)
    directory = scratch / "unpack"
    directory.mkdir()
    with tarfile.open(archive, "r:gz") as source:
        source.extractall(directory, filter="data")
    (root,) = directory.iterdir()
    destination = scratch / name
    root.rename(destination)
    directory.rmdir()
    return destination


def install(source, build, prefix, jobs, *options):
    subprocess.run(["cmake", "-S", source, "-B", build, "-G", "Ninja",
                    "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_SHARED_LIBS=OFF",
                    f"-DCMAKE_INSTALL_PREFIX={prefix.as_posix()}", *options], check=True)
    subprocess.run(["cmake", "--build", build, "--parallel", str(jobs)], check=True)
    subprocess.run(["cmake", "--install", build], check=True)


def stage_windows(output):
    import cmake
    import ninja
    from clang_tool_chain.wrapper import get_platform_binary_dir

    llvm = Path(get_platform_binary_dir()).parent
    version = subprocess.check_output([llvm / "bin/clang-cl.exe", "--version"], text=True).splitlines()[0]
    if not version.startswith(f"clang version {LLVM_VERSION}"):
        raise ValueError(f"Update the pinned LLVM notices for {version}.")
    shutil.copytree(Path(cmake.CMAKE_BIN_DIR).parent, output / "cmake")
    (output / "ninja").mkdir()
    shutil.copy2(Path(ninja.BIN_DIR) / "ninja.exe", output / "ninja/ninja.exe")
    (output / "llvm/bin").mkdir(parents=True)
    for binary in ("clang-cl.exe", "lld-link.exe", "llvm-lib.exe"):
        shutil.copy2(llvm / "bin" / binary, output / "llvm/bin" / binary)
    shutil.copytree(llvm / "lib/clang", output / "llvm/lib/clang")
    for name in ("cmake", "ninja"):
        package = distribution(name)
        destination = output / "licenses" / name
        destination.mkdir()
        for notice in package.files:
            if notice.parent.name == "licenses" and notice.parts[0].endswith(".dist-info"):
                shutil.copy2(package.locate_file(notice), destination / notice.name)
    for module, digest in LLVM_LICENSES.items():
        fetch(f"https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-{LLVM_VERSION}/{module}/LICENSE.TXT",
              digest, output / f"licenses/{module}.txt")


def build(output, jobs):
    if output.exists():
        raise ValueError(f"Choose a new bundle directory: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="buzz-tools-", dir=output.parent) as temp:
        scratch = Path(temp)
        bundle = scratch / "bundle"
        licenses = bundle / "licenses"
        licenses.mkdir(parents=True)
        pins = source_pins()
        sources = {name: source_tree(name, pins[name], scratch) for name in DEPS}
        for name, license_name in DEPS.items():
            shutil.copy2(sources[name] / license_name, licenses / f"{name}.txt")
        # Vulkan-Headers' LICENSE.md refers to the license texts by name.
        shutil.copytree(sources["ps3_vk_headers"] / "LICENSES", licenses / "Vulkan-Headers")
        shutil.copytree(sources["ps3_vk_headers"] / "include", bundle / "vulkan/include")
        shutil.copytree(sources["imgui"], bundle / "imgui",
                        ignore=shutil.ignore_patterns(".git*", "examples", "docs", "misc"))
        prefix = bundle / "shader"
        install(sources["ps3_spirv_tools"], scratch / "spv-build", prefix, jobs,
                f"-DSPIRV-Headers_SOURCE_DIR={sources['ps3_spirv_headers'].as_posix()}",
                f"-DPython3_EXECUTABLE={Path(sys.executable).as_posix()}",
                "-DSPIRV_SKIP_TESTS=ON", "-DSPIRV_SKIP_EXECUTABLES=ON",
                "-DSPIRV_TOOLS_BUILD_STATIC=ON", "-DSPIRV_CHECK_CONTEXT=OFF", "-DSPIRV_WERROR=OFF")
        install(sources["ps3_glslang"], scratch / "glslang-build", prefix, jobs,
                f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}", "-DGLSLANG_TESTS=OFF",
                "-DGLSLANG_ENABLE_INSTALL=ON", "-DENABLE_GLSLANG_BINARIES=OFF",
                "-DENABLE_HLSL=ON", "-DALLOW_EXTERNAL_SPIRV_TOOLS=ON", "-DENABLE_OPT=ON")
        windows = os.name == "nt"
        if windows:
            stage_windows(bundle)
        validate_tool_bundle(bundle, windows=windows)
        bundle.rename(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    build(args.out.resolve(), args.jobs)


if __name__ == "__main__":
    main()
