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
ID and ELF digest in the generation report against the embedded catalog.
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

BuzzPrepare embeds [the shared JSON catalog](../config/game-profiles.json).
Rebuild BuzzPrepare after editing it. CMake rejects a stale catalog.
The launcher reads the same file. These commands assume BuzzPrepare is on
PATH. Omit the title ID to list every matching edition. The final dot in
the scan command supplies the checkout root for binding verification.

```sh
BuzzPrepare --catalog list
BuzzPrepare --catalog identify path/to/EBOOT.elf BCES00647
BuzzPrepare --catalog compare quizworld-eu100 quizworld-us100
BuzzPrepare --catalog scan path/to/library .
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

Use an x64 Visual Studio developer prompt with CMake, Ninja, clang-cl
and Qt 6. Set QTROOT to the Qt installation and add its bin directory to
PATH. Initialize the pinned submodules. Preparing and compiling these
desktop targets requires no Python. Some optional tests and packaging
scripts still use it.

```bat
cmake -S preparation -B out/prep -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  -DBUZZ_PREPARE_CLI_ONLY=ON -DBUILD_TESTING=OFF -DCMAKE_PREFIX_PATH="%QTROOT%"
cmake --build out/prep --target BuzzPrepare
set "PREP=%CD%/out/prep/BuzzPrepare.exe"
```

Set ELF and TV_ELF to local ELF files for the BCES00647 update and
BCES00305 respectively, FLASH to dev_flash, and WORLD and TV to separate
new absolute output paths. Skip commands for games you do not own.

```bat
"%PREP%" --generate-game "%ELF%" --title-id BCES00647 --firmware "%FLASH%" --port-sources port --out "%WORLD%"
"%PREP%" --optimize-game "%WORLD%" --port-sources port --out "%WORLD%/analysis/desktop-options.json"
"%PREP%" --generate-game "%TV_ELF%" --title-id BCES00305 --firmware "%FLASH%" --port-sources port --out "%TV%"
```

Rerun the Quiz World optimizer after moving a tree because it records
absolute paths. Quiz TV generation includes MultiStream audio and HLE
bindings. Enable QUIZTV_AVX2 only on AVX2/FMA hosts.

## Build

Run from the checkout root in the same shell. Set TOOLS to the installed
native tools directory.
This example builds the AVX2 Vulkan desktop profiles.

```bat
cmake -S . -B out/games -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  -DBUZZ_QUIZWORLD_102_VERIFIED_DIR="%WORLD%" -DBUZZ_QUIZTV_100_DIR="%TV%" ^
  -DPORT_PREPARATION_EXECUTABLE="%PREP%" -DQUIZTV_AVX2=ON -DQUIZTV_AUDIO=ON ^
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

* Add editions, executable profiles and SPU sets to config/game-profiles.json.
  Implement report validation in preparation/src/game_catalog.cpp and
  register games/<game> in CMake. Keep optional test adapters in sync.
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
