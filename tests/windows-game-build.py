"""Build the packaged Windows Vulkan host with synthetic guest functions."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("sources", type=Path)
parser.add_argument("build", type=Path)
args = parser.parse_args()
sources = args.sources.resolve()
build = args.build.resolve()
tools = sources / "native-tools"
cmake = tools / "cmake/bin/cmake.exe"
clang = tools / "llvm/bin/clang-cl.exe"
worker = sources.parent / "BuzzPrepare.exe"
lift = build / "lift"
lift.mkdir(parents=True, exist_ok=True)
spu = build / "spu"
(spu / "buzz_job_6eba").mkdir(parents=True, exist_ok=True)
(spu / "buzz_job_6eba/spu_recomp.c").write_text("/* Synthetic SPU image */\n")
sys.path.insert(0, str(sources / "ps3recomp/tools"))
from ppu_lifter import HEADER_PREAMBLE

# These Lua hooks are the only named guest calls used by the reference host.
hooks = ("0046B8F8", "0046B388", "0047CD10", "0046C3F0", "0046B3A0")
(lift / "ppu_recomp.h").write_text(HEADER_PREAMBLE + "".join(
    f"void func_{pc}(ppu_context*);\n" for pc in hooks), encoding="utf-8")
(lift / "fixture.cpp").write_text('#include "ppu_recomp.h"\n' + "".join(
    f"void func_{pc}(ppu_context*) {{}}\n" for pc in hooks) +
    "const func_entry function_table[] = {{0, nullptr, nullptr}};\n"
    "const uint64_t function_table_count = 0;\n", encoding="utf-8")

sys.path.insert(0, str(sources))
from tools.desktop_adapters import desktop_options

# Configure the actual port and renderer from the extracted ZIP. The fixture
# supplies only guest entry points; all host objects and libraries are real.
flags = desktop_options(renderer_cpu=True, renderer_bundle=True, geometry_cpu=True)
flags["PORT_PPU_KERNEL_DIR"] = lift  # Also compile the native studio command handler.
env = os.environ.copy()
env["PATH"] = os.pathsep.join(path for path in env["PATH"].split(os.pathsep)
                             if not any(part in path.lower() for part in ("python", "toolenv", "windowsapps")))
assert all(shutil.which(name, path=env["PATH"]) is None for name in ("python", "python3"))
subprocess.run([cmake, "-S", sources / "port", "-B", build, "-G", "Ninja",
                "-DCMAKE_BUILD_TYPE=Release", f"-DCMAKE_C_COMPILER={clang}", f"-DCMAKE_CXX_COMPILER={clang}",
                f"-DCMAKE_MAKE_PROGRAM={tools / 'ninja/ninja.exe'}", "-DCMAKE_DISABLE_FIND_PACKAGE_Python3=TRUE",
                f"-DPORT_PREPARATION_EXECUTABLE={worker}", "-DBUZZ_USE_INSTALLED_VULKAN_DEPS=ON",
                f"-DCMAKE_PREFIX_PATH={tools / 'shader'}",
                f"-DPS3RECOMP_VULKAN_INCLUDE_DIR={tools / 'vulkan/include'}",
                f"-DFETCHCONTENT_SOURCE_DIR_IMGUI={tools / 'imgui'}", "-DFETCHCONTENT_FULLY_DISCONNECTED=ON",
                "-DBUZZ_EXPERIMENTAL_VULKAN=ON", "-DBUZZ_STANDALONE=ON", "-DBUZZ_DMA_DIAGNOSTICS_OPTIN=ON",
                f"-DPS3RECOMP_DIR={sources / 'ps3recomp'}", f"-DRECOMP_DIR={lift}", f"-DSPU_DIR={spu}", "-DPORT_SPU_ISA=avx2",
                "-DPORT_NATIVE_SPU_FLOAT=ON", "-DPORT_RTZ_RESULT_GUARD=ON",
                *(f"-D{k}={v}" for k, v in flags.items())], env=env, check=True)
subprocess.run([cmake, "--build", build, "--target", "BuzzQuizWorldRecomp", "--parallel", "4"], env=env, check=True)
exe = build / "BuzzQuizWorldRecomp.exe"
for key in ("BUZZ_STUDIO_DETAIL", "BUZZ_PRESENT_HOLD_MS"):
    env.pop(key, None)
for overrides in ({}, {"BUZZ_STUDIO_DETAIL": "original", "BUZZ_PRESENT_HOLD_MS": "8"}):
    options = ["--future-option", "--runtime-defaults"] if overrides else ["--runtime-defaults"]
    output = subprocess.check_output([exe, *options], env={**env, **overrides}, text=True, timeout=30)
    expected = {"BUZZ_STUDIO_DETAIL": "balanced", "BUZZ_PRESENT_HOLD_MS": "0", **overrides}
    for key, value in expected.items():
        assert f"{key}={value}" in output.splitlines(), f"Expected {key}={value}\n{output}"

# A synthetic ELF lets us verify runtime selection without retail data or a GPU.
with TemporaryDirectory(prefix="buzz-launch-") as directory:
    data = Path(directory)
    game = data / "game"
    runtime = game / "runtime"
    (runtime / "disc/PS3_GAME").mkdir(parents=True)
    (runtime / "disc/PS3_GAME/PARAM.SFO").touch()
    (runtime / "dev_flash").mkdir()
    (runtime / "EBOOT.elf").write_bytes(b"synthetic ELF")
    installed = Path(shutil.copy2(exe, game))
    launch_env = {**env, "RECOMPLAUNCHER": "1", "RECOMPLAUNCHER_DATA": str(data), "BUZZ_UNBUFFERED_LOG": "1"}
    log_path = data / "logs/buzz-game.log"
    (data / "launcher.ini").write_text("[Launcher]\n")
    for launch_args in ([], ["--no-gui"], ["--no-gui", "%RPCS3_GAMEID%:BCES00644"],
                        ["--future-option", "some value", "--config", "launcher.ini", "--other=default.elf"]):
        result = subprocess.run([installed, *launch_args], cwd=data, env=launch_env,
                                capture_output=True, text=True, timeout=30)
        assert result.returncode == 1 and log_path.exists(), (launch_args, result.returncode, result.stderr)
        log = log_path.read_text()
        assert "ERROR: could not load EBOOT.elf" in log, (launch_args, log)
        log_path.unlink()

    # An unsupported ELF class exercises selection under a nonstandard filename without booting it.
    (data / "guest image").write_bytes(b"\x7fELF" + bytes(60))
    for name in ("explicit.ELF", "guest image"):
        result = subprocess.run([installed, "--no-gui", "extra", name, "--another-option"], cwd=data,
                                env=launch_env, capture_output=True, text=True, timeout=30)
        assert result.returncode == 1, (result.returncode, result.stderr)
        assert f"ERROR: could not load {name}" in result.stderr, result.stderr
