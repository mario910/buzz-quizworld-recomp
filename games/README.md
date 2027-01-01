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
| `BUZZ_BRAINUK_100_DIR` | `brainuk-100` | BCES00347 1.00 |
| `BUZZ_LAMIGLOWKI_100_DIR` | `lamiglowki-100` | BCES00367 1.00 |
| `BUZZ_MUSICQUIZ_100_DIR` | `musicquiz-100` | BCES00828 1.00 |

Use one generated directory per executable. Quiz World matches the title
ID and ELF digest in the generation report against the embedded catalog.
Quiz TV checks the probe digest. These checks assume trusted local tools
and reports. Regenerate after changing the game files. To build several
regions of one family concurrently, use separate root build directories.

## Profile catalog

BuzzSetup and `BuzzPrepare --build-game` use the same embedded catalog.
For another edition using an existing binary, add the title, region,
update languages and reviewed profile IDs under the game's `editions`.
For a new binary, record its digest, version, SPU set and verified
bindings. Set `buildable` only after verifying the adapter. A Quiz TV
profile can select `"adapter": "quiztv-100"` only when the reviewed
code generation and native kernels still apply. A different layout
requires explicit adapter support. Rebuild BuzzPrepare and BuzzSetup
after editing the catalog and test both a fresh and a resumed import.
See the [Windows preparation instructions](../preparation/README.md#quiz-tv-on-windows).

A Game owns editions. An Edition names a disc title ID and its regions.
An ExecutableProfile identifies one reviewed EBOOT by SHA-256. A title
can use several EBOOTs, and several titles can share one EBOOT.

Quiz World has exactly three executable profiles. Five disc editions
use EU 1.00 and BCUS98209 uses US 1.00. All six can use the same 1.02.
BCES00440 carries both UK and Australian content. Update language banks
stay with the edition. The launcher still serializes its original twelve
installation records. The Windows wizard also offers the four single-disc
profiles above. Brain of the UK and Polskie Łamigłówki share eight embedded
SPU images and thirteen job programs, but their PPU call sites and image
offsets differ. Music Quiz has eleven embedded images, thirteen jobs and
two EDGE queue call sites. Its module IDs do not imply Quiz TV semantics.

On AVX2/FMA hosts the Brain profiles share native SPU job transforms.
BuzzPrepare checks the normalized generated source for each image before
applying the register bindings in `preparation/src/quiztv_bindings.inc`.
Images 34 and 39 use the Brain index tables, viewport register map and
paired skinning stages. Unsupported mesh layouts fall back to lifted code.
For a diagnostic run, `QUIZTV_LOCALS=2` compares the native results with
the lift. Use the default value of 1 for timing. To isolate the paired
skinning path set `QUIZTV_SKIN_SIMD=0` for the control run.

The Windows Quiz TV, Brain and Music Quiz profiles enable `QUIZTV_DEFER_FENCES=1`.
The renderer can rotate draw contexts at the split present boundary when
the separate window command buffer is available. The next copy and window
blit wait before reusing their respective buffers. Set this variable to 0
to compare synchronous presentation. Measure round boundaries from the
same gameplay events and report the copy and window waits separately
from the draw fence counter.

The native Windows Vulkan builds share a geometry scheduler. It plans
bounded lists of images 34 and 39 for Quiz TV and both Brain editions,
or image 37 for Music Quiz. Workers claim tasks from a per-stage queue.
Unsupported lists use the SDK pool, including Music animation image 32.
Quiz TV and Brain also skip redundant clearing of the packed DMA inputs
for the 20-entry and 15-entry geometry layouts. Music Quiz packs image 37
inputs when its DMA list fits the descriptor and has no cache entries.
Set `QUIZTV_HOST_SCHEDULE=0`
to compare SDK dispatch. With `QUIZTV_FRAME_PROFILE=1`, check `[tv-host]`
for stage counts and `[tv-publish]` for ordered publication on host lanes.

On Windows the ordered DMA overlay publishes an EDGE packet's payload
before replacing the self-jump where the RSX can be waiting. The FIFO
consumer reads the aligned header with acquire semantics. Brain uses
four workers for mixed lists of images 34 and 39 with adjacent list
merging disabled. With the ordered overlay disabled the Brain defaults
keep two workers and process mixed lists sequentially.

Music Quiz uses three workers for images 37 and 32. Its AVX2/FMA build
specializes images 32, 34, 35, 37, 41, 42 and 44. Job 36 retains SDK
dispatch because the fused version faults while entering the main menu.
Music uses its own stage boundaries and index and cull register layouts.
Regenerate older Music sources with BuzzPrepare to pick up the additional
indirect entries before rebuilding.

BuzzPrepare groups connected register and local-store operations into
native functions for Music images 37/42 and Quiz TV and Brain images 34/39.
These functions use AVX2 arithmetic and paired skinning operations. They
commit live registers before returning to the surrounding SPU control flow.
DMA, calls and synchronization stay in that outer flow. Music does not
use the Quiz TV mesh decoder or viewport ABI. `QUIZTV_EDGE_REGIONS=0`
keeps the previous local loops. With SIMD skinning enabled, 1 uses the
register file directly, and 2 reproduces the first implementation with a
local copy of all registers used by the region. Music Quiz defaults to 1.
Quiz TV and the Brain editions default to 0. Set `QUIZTV_LOCALS=2` for
sampled comparisons against the original blocks and `QUIZTV_FRAME_PROFILE=1`
to log the active SIMD stages. Rebuild BuzzPrepare and rerun CMake after
changing the generator.

For Sofdec playback, the AVX2 builds use the original last iteration
of SPU image 7 and vectorize preceding rows. Brain uses entry 0x8708
and shuffle tables starting at 0xc9d0. Quiz TV uses 0x8748 and 0xcb20.
The adapter checks registers, tables and buffer bounds on every call.
Set `BUZZ_IMAGE7=0` for the lifted loop or 2 for comparison.

### Checking synchronization on Windows Vulkan

The host pool wakes the owner of the finished batch under the queue
lock. Shutdown still waits for all batches to finish. For Quiz TV and
Brain, `QUIZTV_COMPLETION_POLL=1` lets a verified 10 µs sleep end early
when the guest completion word matches. The guest repeats its original
comparison. Set it to 0 to compare fixed sleeps. Music Quiz uses a
separate timed event wait with a single deadline across wakeups.

The FIFO consumer checks the packet head while spinning, announces its
wait and checks the head again before sleeping. Once this handshake is
active, DMA producers signal only when the consumer advertises a wait.
With `QUIZTV_FRAME_PROFILE=1`, compare `[tv-dma]` signals and `[tv-park]`
armed waits per frame. `[tv-ready]` counts early completions per PPU
thread. `[tv-peak]` reports the longest individual wait, drain and
present in a slow interval. The idle total includes time awaiting guest
commands and cannot be attributed entirely to GPU fences.

### Comparing EDGE paths during one round

For a diagnostic Windows Vulkan build with the host scheduler, set
`QUIZTV_EDGE_BENCH=1`, `QUIZTV_FRAME_TIMES=1`, `PS3RECOMP_VK_PROFILE=1`
and `QUIZTV_SKIN_SIMD=1`. Leave `QUIZTV_LOCALS=1` and native geometry on.
Capture stderr and enable periodic frame dumps with `QUIZTV_SAMPLE_FRAMES=1`,
`PS3RECOMP_VK_DUMP_ONCE_AT_MS=3000` and a private `PS3RECOMP_VK_DUMP` path.
The benchmark rotates modes every 12 render batches, using all six orders.
It samples adjacent frames of the same scenes. It does not replay identical
inputs. Only use measured round boundaries from the same run.

Run `./games/quiztv/compare_edge.ps1 -Log runtime.log -StartSeconds 112 -EndSeconds 260`
with the actual renderer times of the two boundary screenshots. The script
retains complete groups of 36 frames and skips the first three intervals
per block to allow queued work to drain. Compare with `-Warmup 0` or
`-Warmup 6` to check sensitivity. Stalls in retained intervals count toward FPS.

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
