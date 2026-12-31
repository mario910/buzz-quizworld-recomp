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

## Profile catalog

A Game owns editions. An Edition names a disc title ID and its regions.
An ExecutableProfile identifies one reviewed EBOOT by SHA-256. A title
can use several EBOOTs, and several titles can share one EBOOT.

Quiz World has exactly three executable profiles. Five disc editions
use EU 1.00 and BCUS98209 uses US 1.00. All six can use the same 1.02.
BCES00440 carries both UK and Australian content. Update language banks
stay with the edition. The launcher still serializes its original twelve
installation records. Quiz TV has one developer profile, BCES00305 1.00.

Run these read-only commands from the checkout root. An ELF alone returns
every matching edition. Pass `--title BCES00647` to constrain the result.

```sh
python -B -m games.catalog
python -B -m games.catalog --elf path/to/EBOOT.elf
python -B -m games.catalog --compare quizworld-eu100 quizworld-us100
python -B -m games.catalog --scan path/to/library --verify
```

For automatic target discovery pass `-DBUZZ_LIBRARY_DIR=path/to/library`
alongside the toolchain flags below. Put each trusted generated tree in a
direct child directory. Reconfigure after adding new trees. An explicit
cache path from the table wins and is required for duplicate generations
of one family. No game files are installed, moved or downloaded.

Before each child configuration the root build checks the PPU return
addresses for EDGE and the video queue, the SHA-256 of each embedded SPU
ELF and the raw workload registration table. The latter fingerprint hashes
the sorted 8-byte big-endian FNV values per image, preserving duplicates.
Image ID and registration name are checked separately. It describes the
generated registrations, not the entire generated C implementation.
Keep the original generator and native kernel checks in place. A matching
fingerprint alone never enables another game's native code.

The profile lists known media layouts, formats and available optimizations.
The actual build also depends on the CPU, selected backend, prepared
modules and per-kernel checks. The catalog does not grant online access
or imply compatibility of saves, mods or question banks.

## Prepare the inputs

For Quiz World, use the same BuzzPrepare build and port sources for both
steps. This example uses Windows cmd and a local BCES00647 update.
Save optimizer stdout as UTF-8 JSON with the generated sources.
The optimizer records absolute paths, so rerun it after moving a tree.

```bat
BuzzPrepare --generate-game "%ELF%" --title-id BCES00647 --firmware "%FLASH%" --port-sources port --out "%WORLD%"
BuzzPrepare --optimize-game "%WORLD%" --port-sources port > "%WORLD%/analysis/desktop-options.json"
```

For Quiz TV follow the [probe instructions](quiztv/README.md).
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

## Adding a game adapter

* Under games/<game>, define GAME, MANIFEST and IMAGES in adapter.py.
  Return an edition and executable from identify_source(family, report).
  Supply binding_directory(root, profile) and build_options(profile).
  Register the adapter in check_profile.py and add its directory to CMake.
* Iterate over buzz_versions and call buzz_register_game with GAME, VERSION, SOURCE,
  EXECUTABLE and optional OPTIONS. SOURCE is relative to the repository.
  Use `@INPUT@` in options for the absolute generation root. The helper
  derives the cache path name and version targets, watches the manifest
  and verifies the input again before configuring the child.
* Supply the guest bindings described in the framework guide. The SDK
  extension and the Quiz World runner retain their own startup policies.

The Quiz World 1.02 Vulkan developer target embeds the common runtime
settings from port/runtime_defaults.inc. This covers SPURS scheduling and
Vulkan presentation. Explicit environment overrides take precedence.
Disc-only job defaults stay separate. This runner expects the ELF argument
and VFS paths. It does not install a standalone game directory.
