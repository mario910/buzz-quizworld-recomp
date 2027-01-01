# Native game preparation

`BuzzPrepare` is the C++17/Qt Core implementation of preparation primitives.
It executes no Python or external decryption/extraction program. Windows AES
uses system BCrypt; Linux AES uses OpenSSL Crypto. SHA/HMAC are implemented
through Qt Core, and section decompression uses the pinned zlib submodule.

Open `BuzzSetup.exe` on Windows or `BuzzPrepare` without arguments on Linux
for the graphical wizard on Windows and Linux x86-64. **Prepare game** in
the release package runs the native worker and publishes a standalone Vulkan
distribution of Quiz World in `game/` beside the app. A source checkout with native tools
publishes Quiz World to `dist/`. The legacy Python pipeline is available for development
in a source checkout.

## Quiz TV on Windows

Select **Buzz! Quiz TV** in BuzzSetup or choose a readable ISO or extracted
game folder. The wizard selects the game automatically when it can read
the disc title. Supply your PS3 firmware. For the shared desktop adapter the worker
automatically checks for a matching plain `<ISO basename>.elf` or
`EBOOT.elf` beside the image. An explicit ELF takes priority. The worker
logs automatic selection and records the path and digest in the session.
Choose **Prepare game**. The worker checks the title and ELF
SHA-256 against the [embedded catalog](../config/game-profiles.json).

| Windows game | Title and APP_VER | Install folder |
| --- | --- | --- |
| Quiz TV | BCES00305 1.00 | `game-quiztv` |
| Brain of the UK | BCES00347 1.00 | `game-brainuk` |
| Polskie Łamigłówki | BCES00367 1.00 | `game-lamiglowki` |
| The Ultimate Music Quiz | BCES00828 1.00 | `game-musicquiz` |

The last three profiles are experimental. Use a separate input directory
for each ISO and its matching ELF. These builds use the shared desktop
and Vulkan backends with profile-specific media calls and lifted SPU
jobs. Both Brain editions also use native single-precision arithmetic,
parallel job lists and additional SPU entry points. The full Quiz TV
geometry and animation replacements depend on the exact Quiz TV layout.

The equivalent native command from a Windows package is

```powershell
.\BuzzPrepare.exe --build-game "D:\Media\Quiz TV.iso" --firmware "D:\Media\dev_flash" --project .\build-files --native-tools .\build-files\native-tools
```

Use `--game-elf <path>` if the plain executable is stored elsewhere.
In a checkout use `--project .` and the path to your native tools. The
worker stages `game-quiztv/BuzzQuizTVRecomp.exe` separately from Quiz World.
Run it without arguments or select Quiz TV and press **Play Buzz!**.
The Quiz World 1.02 updater, in-place rebuild, mods, RPCN and upscaler
are unavailable for Quiz TV. Preserve the existing folder before preparing
a second copy. The standalone Quiz TV runner requires Windows x64, AVX2
and Vulkan.

The Windows standalone build applies defaults before SDK constructors
cache SPURS logging and native dispatch flags. Explicit environment
settings take precedence. Check for `driver=1 skin_simd=1` on startup.
The host scheduler and fast mesh descriptors are enabled by default
in this variant. The developer runner still uses the smoke script flags.
For timing checks leave `PS3_VERBOSE` unset and redirect stderr. A
continuous stream of per-job dispatch messages indicates a startup
ordering regression.

The optional Real-ESRGAN checkbox runs a separate native installation after
the game is ready. `BuzzPrepare --install-upscaler <game-runtime>` runs the same
installer from the command line. Add `--upscaler-archive <zip>` for a local copy
of the pinned Windows or Linux archive.

Native ISO import accepts
`--disc-key-file <file>` for encrypted images with a readable ISO9660/Joliet
bridge. Supply a local 16-byte binary or 32-digit hexadecimal disc key. Supply
the same file when resuming an encrypted ISO import. **Prepare game** and
`--build-game` automatically look up the key for an exact match in the
supported disc catalog. The download fetches the same public catalog for
every disc and checks the key against the pinned digest for that title. To
supply a local key, use **ISO disc key** in Advanced options or pass
`--disc-key-file`.
When no system key file is selected, the native build worker downloads and
verifies the shared PS3 system keys when it encounters a signed game
executable or firmware PUP. A direct 1.02 executable import also needs its
regional `Patched` folder next to the executable, as in the update PKG.
UDF-only discs still need a native reader; the native CLI supports
ISO9660/Joliet bridges, including hybrid UDF images with a readable bridge.

**Prefer the original-disc EU or US 1.00 for normal preparation.** These are
the primary optimization targets. Leave **Install game update 1.02** unchecked
or omit `--update` on the command line. For 1.02, enable the checkbox below
the disc, then browse for the matching PKG or select **Check disc and download 1.02**.
The EU and US updates share a separate
compatibility profile and does not receive the full 1.00 native-job profile.
The full EU/US geometry and animation path is qualified on Windows/Vulkan/AVX2;
Linux and Android have separate profiles. See the [main build and play guide](../README.md)
for complete 1.00 preparation and startup commands.

## Native operations

```
BuzzPrepare --inspect-iso <game.iso>
BuzzPrepare --extract-iso <game.iso> --out <new-game-directory>
BuzzPrepare --decrypt-elf <EBOOT.BIN> --keys <local-key-file> --out <EBOOT.elf> --title-id BCES00647
BuzzPrepare --extract-firmware <PS3UPDAT.PUP> --keys <local-key-file> --out <import-directory>
BuzzPrepare --extract-update <update.pkg> --out <update-directory> --title-id BCES00647
BuzzPrepare --validate-firmware <dev_flash>
BuzzPrepare --import-game <game.iso-or-dump> --firmware <PUP-or-dev_flash> --keys <local-key-file> --out <new-session>
BuzzPrepare --analyze-elf <EBOOT.elf> --out <analysis-directory>
BuzzPrepare --extract-spu <EBOOT.elf> --out <spu-image-directory>
BuzzPrepare --decode-spu <SPU.elf>
BuzzPrepare --lift-spu <SPU.elf> --out <source-directory>
BuzzPrepare --lift-spu-workloads <image-directory> --out <source-directory>
BuzzPrepare --lift-spu-raw-jobs <game-elf> --title-id <disc-id> --out <source-directory>
BuzzPrepare --lift-multistream <game-elf> --title-id <disc-id> --firmware <dev_flash> --out <source-directory>
BuzzPrepare --generate-hle-nids <ps3recomp-sdk> --out <ppu_hle_nids.cpp>
BuzzPrepare --decode-ppu <raw-executable-segment> --ppu-base <address> --out <instructions.tsv>
BuzzPrepare --find-ppu-functions <game-elf> --out <functions-full.json>
BuzzPrepare --lift-ppu <game-elf> --out <new-source-directory>
BuzzPrepare --generate-game <game-elf> --title-id <disc-id> --firmware <dev_flash> --port-sources <checkout/port> --out <new-generation-directory>
BuzzPrepare --build-game <game.iso-or-dump> --firmware <PUP-or-dev_flash> --project <checkout-or-build-files> --native-tools <directory>
BuzzPrepare --rebuild-game --project <checkout-or-build-files> --native-tools <directory>
```

For native sessions, add `--update <PKG-or-SELF-or-ELF>` to select an update, and
`--resume` with the same `--out` and inputs to resume explicitly. Imported output
and the JSON ledger are kept in that directory. Source inputs are read-only.
Input identities, completed output fingerprints and a per-session lock protect
resume. Failed stages do not mark the import complete. Firmware can recover a
publication interrupted before its ledger was saved. ISO extraction publishes
the whole directory atomically and verifies an already-published directory on
recovery. The generated ELF must match a supported title/hash before publication.
Key files are read locally; their values are never put into logs or ledgers.

CLI results are JSON on stdout and progress goes to stderr. The standalone
build publishes the game, its runtime files and `game-build.json` together
after a successful link. Import-only sessions remain available for analysis.

The native update command rebuilds using the installed ELF, disc and
firmware and the tools and source bundle shipped with BuzzSetup. It keeps
runtime data, saves and settings in place and retains a recovery record
until the executable, manifest and runtime libraries have all been replaced.
Windows RecompLauncher **Easy Setup** uses the same worker when the native
tools are bundled. Easy Setup reuses a current build after verifying the
installed manifest and file hashes. When the launcher supplies disc and
firmware inputs again, the worker verifies them against the saved input
record before reusing or updating the installed copy.

## Developer build

Initialize `ps3recomp` and `third_party/zlib`. Windows requires MSVC, CMake/Ninja
and Qt 6.2+ Core/Network/Widgets/Test; `scripts/build-preparation.ps1 -QtPrefix <Qt MSVC prefix>`
configures, builds and runs native tests. The developer helper can use a preexisting
tool environment for CMake/Ninja, but the resulting binary does not need it.
The helper deploys `dist-preparation/bin/BuzzSetup.exe` as a Windows GUI
application and `dist-preparation/bin/BuzzPrepare.exe` for native CLI commands.

For a Vulkan compile from existing translations, CMake can use installed
Vulkan headers and glslang 15.1.0 built with SPIRV-Tools optimizer support.
Set `-DBUZZ_USE_INSTALLED_VULKAN_DEPS=ON` and supply the native package prefix
through `CMAKE_PREFIX_PATH`. Point `PORT_PREPARATION_EXECUTABLE` at the native
BuzzPrepare CLI if the translations need an HLE table. This mode is for the
compile step after generation.

## ISO preparation storage

Two fresh Windows x64 builds of the EU 1.00 disc (BCES00647) used the same
8.19 GB ISO, existing `dev_flash` folder, four build jobs and standard Vulkan
configuration. The setup folder peaked at **17.20 GB** with full ISO extraction
before compilation and **9.29 GB** with the legacy Python workflow, saving **7.91 GB
(46%)**. Setup staged 9.15 MB of disc files for compilation and extracted the
7.92 GB disc payload directly into the portable game during publication.

The measurement sums file sizes in the setup folder every five seconds and
after publication. It includes the build workspace and finished game. Budget
separately for the original ISO, source firmware, build tools and system
temporary files. Other disc editions and optional downloads can change the peak.

A subsequent Windows build with the same inputs measured **9.29 GB** in the
setup folder just before automatic cleanup and **8.26 GB** afterward. Cleanup
freed **1.03 GB**. The portable game accounted for **8.23 GB**, and the
completed session kept only its 2.8 KB `state.json`. These figures exclude
shared tools. Use `--dist --keep-build-files` with `tools/prepare-game.py`
to retain the workspace for debugging.

## Windows build tool storage

On a clean Windows x64 system, the Visual Studio 2022 Build Tools 17.14.45
installer planned a **1.20 GB download and 3.61 GB installed** for the MSVC
x64/x86 tools and Windows SDK 10.0.26100. With the full recommended C++
workload, the same installer planned 1.89 GB downloaded and 5.51 GB installed.
These figures cover the Microsoft components. Allow additional space for
the bundled native tools, the game files and build output. BuzzSetup reuses a
compatible SDK when present and discards installer downloads on a fresh
automatic Build Tools installation.

## Windows release package

The **Native preparation** workflow tests the wizard and packages it with the
committed build sources and pinned submodules. Pushing a new `v*` tag publishes
the tested Windows ZIP, SHA-256 checksums and matching Qt source archive as
GitHub Release assets. Non-tag runs expose the Windows package as a workflow
artifact. The package uses shared Qt 6.8.3 libraries, and its `licenses/Qt/`
directory contains the upstream license texts. The Qt DLLs can be replaced
with compatible versions built from the corresponding source.

Open `BuzzSetup.exe` at the top of the extracted package. Its bundled sources
and private build output are under `build-files/`.

To reproduce the package locally, build with the official Qt 6.8.3 MSVC
2022 x64 distribution from the commit you want to package. Download
the pinned Qt Base and Qt Multimedia source archives, then build the native
tool bundle and package the release from the developer environment.

```powershell
python tools/build-preparation-tools.py --out dist-preparation/native-tools
python tools/package-preparation.py --qt-source <qtbase-archive> <qtmultimedia-archive> --native-tools dist-preparation/native-tools --output dist-preparation/release
```

The release contains only BuzzPrepare, its support libraries and build sources.
The game and firmware translations are built privately on the player's PC.

## Linux release package

The **Native preparation** workflow also builds `BuzzSetup-x86_64.AppImage`
and `BuzzPrepare-linux-x86_64.tar.gz` on Ubuntu 24.04 and attaches them to
`v*` releases with `SHA256SUMS-linux.txt`. Both hold the same files.

The AppImage is read-only, so its `AppRun` copies the bundled sources to
`$BUZZ_HOME/build-files` (default `~/BuzzQuizWorld`), refreshing them only
when a newer AppImage brings another source revision; the prepared game,
saves, keys and private preparation sessions there are kept. BuzzSetup works in
that folder. `--play` starts the prepared game (the Steam launch option) and
`--studio` opens Question Studio. It is built with the pinned
appimagetool 1.9.1 and type2 runtime 20251108 (SHA-256 checked in CI).

Extract the tar package into your home folder and run `BuzzSetup`. It contains:

- `BuzzSetup`, `Play-Buzz.sh` and `Question-Studio.sh` start scripts;
- `bin/BuzzPrepare` (the wizard) with its Qt and support libraries in `lib/`
  and `plugins/`, located through relative RPATHs, so nothing leaks into the
  build tools or the game it starts;
- `build-files/` with the pinned port and submodule sources and
  `release-sources.json`, as in the Windows ZIP;
- `licenses/` with the copyright file of every bundled Ubuntu package.

BuzzSetup needs glibc 2.39+ (SteamOS 3.6+, Ubuntu 24.04+, Fedora 40+, Arch)
and the host's desktop graphics libraries. On a minimal Ubuntu installation,
the bundled Qt interface also needs host libraries such as `libopengl0` and
`libharfbuzz0b`. The game needs a Vulkan driver.
When the system has no compiler toolchain and `distrobox` is available
(SteamOS, Bazzite, Fedora Atomic), the wizard offers **Set up the build
container**: `scripts/linux-build-container.sh` creates an Ubuntu 24.04
distrobox named `buzz-prepare` and installs the build packages inside it. Setup
and preparation then run in the container; the system itself is not changed,
and the prepared game in `game/` runs directly on the host with its
Vulkan driver. On systems with a package manager the existing **Install Linux
system tools** path remains.

To reproduce the package on Ubuntu 24.04 (or in that container) with
`qt6-base-dev`, `patchelf`, CMake 3.31+ and the X11/Wayland headers:

```sh
bash scripts/build-preparation-linux.sh
python3 tools/build-preparation-tools.py --out dist-preparation/native-tools
python3 tools/package-preparation-linux.py --output dist-preparation/release-linux \
  --native-tools dist-preparation/native-tools \
  --appimage-tool <appimagetool-1.9.1> --appimage-runtime <type2-runtime-20251108>
```

Omit the two `--appimage-*` options to build only the tar package.

The package holds the committed `HEAD`; packaging refuses uncommitted changes.

## Linux developer build

On Ubuntu 22.04/24.04 install `build-essential cmake ninja-build qt6-base-dev
libssl-dev`, then run `bash scripts/build-preparation-linux.sh`. The installed
wizard is `dist-preparation/linux/bin/BuzzPrepare`. The Linux GUI needs Qt 6
Widgets, Qt 6 Network and OpenSSL 3 at runtime. Its package buttons cover APT, DNF and pacman,
with a terminal command available when graphical elevation is unavailable.
Install the appropriate Vulkan driver for your GPU through your distribution.

For headless preparation on Debian or Ubuntu, install `build-essential clang
patch git python3-venv pkg-config libsdl2-dev libvulkan1` and a Vulkan driver.
The setup script installs the pinned CMake and Ninja versions in `toolenv`.
Initialize the submodules, then run:

```sh
python3 tools/setup-linux.py
./toolenv/bin/python tools/prepare-game.py --dist --game /path/to/game.iso \
  --firmware /path/to/PS3UPDAT.PUP --keys /path/to/ps3.keys
./dist/BuzzQuizWorldRecomp
```

Linux uses SDL2 for the window, keyboard, game controllers and original Buzz
receivers exposed as compatible joysticks. Phones and the Vulkan settings menu
use the same game code as Windows. `--upscaler` installs the pinned optional
Linux Real-ESRGAN executable and models.

Tests use frozen, authored binary fixtures. They cover signed SELF with all three
supported digests, free-license NPDRM, unsigned SELF, compressed sections, PUP
header/content authentication, retail/debug PKG, unaligned multi-chunk payloads,
ISO9660/Joliet/hybrid bridges, path collisions/traversal/symlinks, cancellation,
resume, input/output changes, publication recovery and redacted key-file errors.
Synthetic keys are arbitrary byte sequences. Python is used only to regenerate
reference fixtures, never by the native tests or application.

The native ELF analyzer writes the four SDK loader metadata documents (load
segments, OPD/function seeds, entry/TOC and firmware imports). Embedded SPU
extraction includes the entire runtime fingerprint extent; the decoder preserves
the SDK's opcode precedence and operand spelling. The fixtures check loader
output and 16,384 instruction cases over every 11-bit opcode prefix.

Real local verification: all 51 files (7,922,200,722 bytes) extracted from the
Polish EU 1.00 ISO matched the previous import by SHA-256. SELF decryption on
Windows and Linux produced the expected pinned EBOOT. The packaged Windows
import and resume succeeded with PATH restricted to Windows system directories.
The four PPU metadata documents matched the SDK reference, including 8,868
function seeds and 326 imports. All 8 embedded SPU ELF extents, runtime
fingerprints and 82,540 decoded instructions matched the reference.

Native SPU generation discovers function bounds, emits C and headers and
registers workloads by full-image and executable-segment fingerprints.
For the 8 EU 1.00 images, the function bounds, generated code and workload
registration entries match the SDK reference across 3,854 functions.
The generated translation units pass the C compiler's syntax check against
the runtime headers.

Raw SPURS jobs are generated only for the pinned EU/US 1.00 and 1.02
executables. The disc profiles check the job layout, entry overrides and
registration budget. The update profile checks captured payload fingerprints.
For EU 1.00, all 16 generated C/header pairs and the ordered registration
entries match the Python reference. Windows and Linux emitted identical
outputs, and the C compiler accepted all 17 translation units. The US 1.00
and EU 1.02 paths still need comparisons with their original inputs.

MultiStream generation verifies the game profile and each module's .text
SHA-256, lifts the modules at their reviewed local-store addresses and
preserves the mutable ATRAC window in the runtime fingerprint. For EU 1.00,
ATRAC, compressor and vumeter code and registrations match the Python
reference on Windows and Linux.

The HLE generator scans SDK modules and computes NIDs from the exported names.
All 1,204 SDK registrations match the Python reference. The game's CMake
configuration accepts `-DPORT_PREPARATION_EXECUTABLE=<absolute BuzzPrepare path>`
to use the native generator if the lift has no HLE table.

The native PPU decoder preserves the SDK's opcode precedence, mnemonic
aliases, operands and comments. The 2,147,864 words in the EU 1.00 executable
segment and 250,000 random words at high addresses matched the SDK decoder.
The EU 1.00 diagnostics were identical on Windows and Linux.

PPU function discovery combines OPD and loader seeds with prologue scans,
call targets and control-flow extent growth. It preserves the SDK's leaf scan
order because earlier discoveries can change where a later scan stops.
All 21,458 EU 1.00 start/end ranges matched the SDK's functions-full.json
and the native Windows and Linux output files were identical.

The PPU scalar lowering code emits C++ statements for integer and
floating-point operations, memory accesses, atomics, special registers and
system calls. The EU 1.00 executable segment yielded 1,654,055 matching
statements, and 180,625 additional statements matched in a random-word
corpus. The CTest suite covers TOC restoration and condition-record forms.

PPU vector lowering emits calls to the pinned runtime VMX helpers and statements
for vector loads, stores, and lane operations. Add `--show-lowering` to
`--decode-ppu` to inspect native scalar and vector statements in a fourth TSV
column. Unhandled instructions have an empty fourth column.

Comparison with the pinned SDK covered 10,741 vector instructions in a local
game executable. For distinct encodings whose generated statements differ,
179,008 executions matched vector registers, status registers, and memory.

The native PPU lift emits the runtime ABI header, C++ function chunks, an
address-to-function table, and a coverage report. It follows reachable
instructions, lowers direct and conditional branches, dispatches register
calls, and emits firmware import stubs. It recognizes constant-base computed
jumps and memory-backed absolute and relative jump tables, including the form
that reloads the table base before adding a signed offset. The command publishes a new directory only
after a successful lift. Developers can add `--allow-incomplete-ppu` to
inspect a diagnostic lift with traps at unsupported instructions and
unresolved static targets. Use `--ppu-code-end <address>` to limit initial
function discovery. Direct branches can still reach file-backed executable
code past that boundary. A call to a recorded function descriptor uses its code
and TOC and restores the caller's TOC on return.

The local game passed strict native PPU generation on Windows and Linux with
zero unsupported instructions and zero unresolved static targets. Its 178
reference dispatchers had matching case targets in the native output.
`--generate-game` checks the executable against the selected game profile and
generates the PPU, embedded SPU, raw job, MultiStream, and original-disc host
sources in one transaction. CMake loads the result through
`BUZZ_NATIVE_GENERATION_DIR`. For Vulkan, supply the installed shader
dependencies and a native `PORT_PREPARATION_EXECUTABLE` for HLE generation.
After generation, the native worker runs the reviewed performance adapters in
process. To run them separately, use
`BuzzPrepare --optimize-game <generation-directory> --port-sources <checkout/port>`.
The command prints the CMake options and the manifest fields as JSON. It writes
the SPU records, the CRI MPV video IDCT, MultiStream ATRAC/compressor/mixer,
geometry phases 2-4, host animation and image 36/39/40 adapters under
`analysis/` in that directory. On EU/US 1.00 and 1.02 it also writes the PPU
native completion, slot selector and ordered slot join. Each adapter checks
SHA-256 pins on its input and stops on a mismatch. For EU and US 1.00, the SPU
and geometry outputs are byte-identical to the Python generators. The PPU
completion bodies are pinned on the native lift and were reviewed
instruction by instruction against the Python lift. The regional PPU scene,
job, transform and studio kernels are bound by normalized native body
signatures. The binder writes them to `analysis/native-regional-ppu` with a
`mapping.json` report. Coverage is the same as the Python generator: 22
kernels on EU 1.00 and 1.02, and 19 on US 1.00. Each native edit matches the
Python edit of the same function. The native lift places the studio commands
and the end of the animation-slot scan in separate functions. The binder
identifies the commands by their reviewed case bodies and reaches the scan's
exit through a trampoline. With `--target android-arm64` the command writes
the ARM64 adapters for the Android APK instead: the same PPU, image, video,
record and animation adapters, the local-register audio kernels, the NEON
geometry adapter (the phase-3 host pipeline on 1.00, Stage F with the update
host binding on 1.02) and the HLE NID table. It records them in
`analysis/android-adapters.json`, which Gradle reads; see
[the Android guide](../android/README.md). The ARM64 geometry adapters are
byte-identical to the Python generators' output apart from the lifter banner.
Put the native prerequisites under
`native-tools/` in the source directory, or set `BUZZ_NATIVE_TOOLS` for the
wizard. The directory needs `shader/` (installed glslang 15.1.0 and
SPIRV-Tools optimizer), `vulkan/include/vulkan/` and `imgui/`. On Windows it
also needs `cmake/bin/cmake.exe`, `ninja/ninja.exe` and an LLVM installation
with `llvm/bin/clang-cl.exe`. The worker uses the installed Visual Studio C++
tools and Windows SDK. On Linux, CMake, Ninja, Clang and the SDL2 development
files come from the host or the configured build container. Release CI runs
`tools/build-preparation-tools.py` on its build machines, then passes the
result to both packagers with `--native-tools`. Use CMake 3.27 or newer to
build the shader bundle. Windows bundle creation uses the pinned tools in
the developer environment and an x64 Visual Studio developer shell. Python
is used on the release build machine to generate the shader libraries'
tables. The player receives the installed libraries and native tools.
