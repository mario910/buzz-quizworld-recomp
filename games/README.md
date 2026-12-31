# Versioned desktop builds

The root CMake project is a developer entry point. Each supplied directory
enables one version target. The launcher and the existing standalone
builds keep their own entry points.

| CMake cache path | Target | Input |
| --- | --- | --- |
| `BUZZ_QUIZWORLD_EU100_DIR` | `quizworld-eu100` | EU disc 1.00 |
| `BUZZ_QUIZWORLD_US100_DIR` | `quizworld-us100` | US disc 1.00 |
| `BUZZ_QUIZWORLD_102_VERIFIED_DIR` | `quizworld-102-verified` | Verified 1.02 update |
| `BUZZ_QUIZTV_100_DIR` | `quiztv-100` | BCES00305 1.00 |

Use one generated directory per executable. Quiz World matches the title
ID and ELF digest in the generation report against the launcher profiles.
Quiz TV checks the probe digest. These checks assume trusted local tools
and reports. Regenerate after changing the game files. To build several
regions of one family concurrently, use separate root build directories.

## Prepare the inputs

For Quiz World, use the same BuzzPrepare build and port sources for both
steps. This example uses Windows cmd and a local BCES00647 update.
Save optimizer stdout as UTF-8 JSON with the generated sources.
The optimizer records absolute paths, so rerun it after moving a tree.

```bat
BuzzPrepare --generate-game "%ELF%" --title-id BCES00647 --firmware "%FLASH%" --port-sources port --out "%WORLD%"
BuzzPrepare --optimize-game "%WORLD%" --port-sources port > "%WORLD%/analysis/desktop-options.json"
```

For Quiz TV follow the [probe instructions](../experiments/quiztv/README.md).
Set TV to the directory containing probe.json and port/. Enable QUIZTV_AUDIO
only after lifting MultiStream. Enable QUIZTV_AVX2 only on AVX2/FMA hosts.

## Build

Run from the checkout root in an x64 developer prompt with Python, Ninja,
CMake, clang-cl and BuzzPrepare on PATH. Set TOOLS to the installed native
tools directory and PREP to the absolute path of BuzzPrepare.exe.
This example builds the AVX2 Vulkan desktop profiles.

```bat
cmake -S . -B out/games -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  -DBUZZ_QUIZWORLD_102_VERIFIED_DIR="%WORLD%" -DBUZZ_QUIZTV_100_DIR="%TV%" ^
  -DPORT_PREPARATION_EXECUTABLE="%PREP%" -DQUIZTV_AVX2=ON ^
  -DBUZZ_EXPERIMENTAL_VULKAN=ON -DPS3RECOMP_RSX_VULKAN=ON ^
  -DBUZZ_USE_INSTALLED_VULKAN_DEPS=ON -DCMAKE_PREFIX_PATH="%TOOLS%/shader" ^
  -DPS3RECOMP_VULKAN_INCLUDE_DIR="%TOOLS%/vulkan/include" ^
  -DFETCHCONTENT_SOURCE_DIR_IMGUI="%TOOLS%/imgui"
cmake --build out/games --target quizworld-102-verified quiztv-100
```

Select an explicit target. Use `quizworld` or `quiztv` to build all enabled
versions of that game. Append `-configure` to a version target to check its
SDK configuration only. Each version has a private cache, generated SDK
sources and executable under `out/games/builds/<target>/<title_id>/`.
The binary names are BuzzQuizWorldRecomp and BuzzQuizTVRecomp. Online
options apply to Quiz World only and default to off.

See [shared modules](../port/framework/README.md) for the runtime boundary.
