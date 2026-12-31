# Android ARM64: build, install and validate

## Install the release APK

Install **BuzzSetup-android-arm64.apk** from the project's releases on an
ARM64 device with Vulkan and Android 10 (API 29) or later. Open Buzz, select
**Prepare from disc**, and choose your Buzz! Quiz World ISO and PS3 firmware
updater (`PS3UPDAT.PUP`). Buzz prepares the game and compiles it on your
device. One APK supports all three executable families listed below.

If the v0.3.31 APK failed to compile `frontend_policy.cpp` with an undeclared
`func_002C51E0`, install an APK containing the [#95 fix](https://github.com/mario910/buzz-quizworld-recomp/issues/95)
over the existing app and select **Build game**. The app can reuse your
prepared disc. The desktop hotfix v0.3.31-1 shipped the original Android APK.

## Current Android limitations

- **Question narration.** The APK does not include Piper, the Question Narrator
  switch or voice model downloads. Questions without a recorded voice remain
  silent. This does not affect recorded game audio. See the
  [desktop narration guide](../docs/dynamic-narrator.md).
- **Devices.** The release targets ARM64, Vulkan and Android 10 or later.
  The bundled Qt preparation libraries use 4 KB pages. Preparation on devices
  with 16 KB pages has not been verified.
- **Language.** Android controls, accessibility labels, driver status and
  import errors are in English. The game uses the languages on your disc.
- **Display and graphics.** The mobile menu omits desktop window controls
  and texture folder selection.
- **Multiplayer.** Play is local. PSN and MyBuzz are unavailable.
  Original USB Buzz! receiver support is experimental.

## Development APKs

For development, Gradle can also build a separate APK per executable family
from an existing BuzzPrepare workspace. One 1.02 APK serves all four regional
discs. Stage each disc with its own matching update banks. All three families
use the [mobile-cpu](profiles/mobile-cpu.properties) selection.

| Game | Supported discs | APK application ID |
|---|---|---|
| Original EU 1.00 | BCES00440, BCES00644, BCES00645, BCES00647 | `org.buzzrecomp.game` |
| Original US 1.00 | BCUS98209 | `org.buzzrecomp.game.us100` |
| Update 1.02 | BCES00440, BCES00644, BCES00647, BCUS98209 | `org.buzzrecomp.game.update102` |

The game-generation marker and completion adapter must match at build time.
The staging helper checks the embedded executable identity before installation.
The apps can coexist and keep separate saves.

For a pre-lifted development APK, prepare on Windows or Linux first, build
the APK on Linux or WSL, then stage the local runtime over ADB. Development
APKs with locally generated game code are for local testing. See
[preparation](../docs/game-import.md) and [source publication](../docs/publication.md).

## Build the public APK

The [release workflow](../.github/workflows/android-release.yml) uses
`tools/android/build-toolchain.sh` and `tools/android/build-prepare.sh` to build
the compiler and preparation engine. Set `ANDROID_HOME` to an SDK with
platform 35 for the host JVM regression test. With these dependencies and SDL ready,
`bash tools/android/build-release.sh VERSION SDL_SOURCE TOOLCHAIN BUZZ_PREPARE OUTPUT`
builds the unsigned release APK from a clean checkout. You can rebuild it from
source, including changes to the runtime and codec, and sign your local APK
with your own key.

For each `v*` tag, CI signs the APK with a PKCS#12 keystore (alias
`buzz-release`) stored as `BUZZ_ANDROID_SIGNING_KEY_B64`, with its password in
`BUZZ_ANDROID_SIGNING_PASSWORD`. Keep a secure backup of that key and password.
Android requires the same signing identity for updates to an installed APK.

## Build configurations and current result

A bare Gradle build leaves optional NEON/renderer experiments disabled. It is
useful as a conservative bring-up configuration, **not** the phone reference.
Use [profiles/reference29.properties](profiles/reference29.properties) for the
explicit configuration used in recent Turnip tests. Every optional property is
listed, including false values, so reused build caches do not silently select
a different experiment. See the [optimization catalog](../docs/optimization-status.md)
for source defaults, platform differences, dependencies and rollback switches.

On the tested Galaxy S25 Ultra / Adreno 830, the November 6 matched menu tests
measured 19.52 FPS for reference29 and 19.42 FPS for reference29 plus deferred
clip checks (build30), with overlapping run-to-run variation. Stable 30 FPS
was not reached. `buzzGeometryDeferredClip` stays false. Reference29 is a tested
comparison configuration, not proof that every enabled option independently
improves FPS. No gameplay/scoring or audio-listening validation is implied by
these menu tests.

For phones use [mobile-cpu.properties](profiles/mobile-cpu.properties), the same file
for EU 1.00, US 1.00 and update 1.02. On the AYN Thor it held the 30 FPS cap in the
main menu for all three (see the [Thor results](../docs/thor-diagnostics.md)).
Besides the reference29 options it selects:

| Property | Work affected |
|---|---|
| `buzzPpuKernels` | PPU producers and studio controls bound by reviewed native signatures (BuzzPrepare's regional adapter, all three families). |
| `buzzNeonSkinBlocks` | Decodes four bone/weight pairs for eight vertices together and reuses an identical block's blended matrix within a job. |
| `buzzGeometryIndexCache` | Reuses decoded mesh indices after checking the compressed bytes and codec. |
| `buzzNeonAudioDsp` | The checked compressor, mixer and ATRAC kernels. |
| renderer bundle | `buzzStatePackets`, `buzzDescriptorWrites`, `buzzDrawState`, `buzzRsxMethodFastpath`, `buzzIndexPrepare`. |
| `buzzGeometryHostCommands`, `buzzGeometryZeroVertexPadding` | Host-side geometry command publication and padding. |
| `buzzNativeImage39Bounds`, `buzzNativeImage39Request` | Image 39 native bounds and request driver. |
| `buzzAnimationJob=1` | The native image 40 animation pipeline. |
| `buzzSpuDirectHops`, `buzzSpuAtomicLockTrim`, `buzzSpuListPutLean` | SPU runtime: direct hops, GETLLAR critical-section trim, lean DMA list PUT. |
| `buzzSpursPublishSettle` | Part of the fix for an intermittent boot hang; the other part, the ordered slot join, comes from BuzzPrepare's completion adapter. |
| `buzzCriMpv=1` | Native MPEG-1 decoder for the studio monitor videos (`2` decodes beside the original and logs `[cri-mpv]` PSNR and timings, `0` keeps the original). |
| `buzzSpuRecords` | NEON radix and record kernels of the job-chain images 2b4b and 6874 (neutral on the Thor). |
| `buzzNativeOptimization=2` | Non-generated native sources at `-O2`. |

These need the BuzzPrepare Android adapters from step 3 below. Select the Turnip driver in
**Settings > Graphics** for each application ID: a newly installed APK starts on the system Adreno
driver, with which the GPU was 98% busy for the first 30 s of the 1.02 menu (about
10 FPS).

The CPU policy keeps the game's threads on the four performance cores with
three list workers (the prime core only added heat once the audio kernels ran
NEON), and waits up to two seconds after focus for the full set before
accepting a subset.

Open **Menu → Graphics** to change studio floor reflections, bloom or extra
audience lighting independently. With fresh preferences the three passes are off.
Existing explicit studio settings take precedence. Use **Save settings** to keep
changes across restarts.

## 1. Host tools and sources

Use Linux x86-64 or WSL2 with Git, patch, Python 3.10+, a C/C++ toolchain and
JDK 17. The tested Android tool versions are:

| Tool | Version / configuration |
|---|---|
| Gradle | 8.11.1 (invoke installed `gradle`; no wrapper is checked in) |
| Android Gradle Plugin | 8.9.2, pinned in `app/build.gradle` |
| SDK platform / target | android-35 / 35 |
| SDK Build Tools | 35.0.0 |
| NDK | 30.0.16248370 |
| CMake / Ninja | 4.4.4 / 1.13.2, pinned by `requirements.txt` |
| SDL source | release-2.32.10, used by both Java and native code |
| libadrenotools | Commit pinned in `cmake/BuzzAndroidGpu.cmake`; CMake fetches its submodules |

From a source checkout:

```sh
git submodule update --init --recursive
python3 tools/setup-linux.py
# Use your SDK command-line tools installation:
sdkmanager 'platform-tools' 'platforms;android-35' 'build-tools;35.0.0' 'ndk;30.0.16248370'
```

Accept the SDK licenses through its normal setup flow. Set `JAVA_HOME` to JDK
17 and put that installation's `java` plus Gradle 8.11.1 on PATH. Keep the full
SDL source tree, including `android-project/app/src/main/java`; a prebuilt SDL
library is insufficient. The tested upstream SDL tag tarball SHA-256 is
`03f9d7c191a837525c9cda6406af2f2e48be02b5e7eb03d949cc9f1e9ca41c8b`.

Create ignored `android/local.properties` in the checkout from which Gradle
will run (use Linux paths under WSL):

```properties
sdk.dir=/absolute/path/to/android-sdk
cmake.dir=/absolute/path/to/checkout/toolenv
```

`cmake.dir` is the directory containing `bin/cmake` and `bin/ninja`, not the
binary itself. Generated data and source can be large; use local filesystem
space for preparation, NDK intermediate objects and the APK. WSL builds work
best with the prepared workspace/build outputs on its Linux filesystem.

## 2. Prepare the workspace for the selected game

Use BuzzPrepare following
[the import guide](../docs/game-import.md). Supply your own disc/ISO, firmware
and local key file where required. For 1.02, also supply the matching regional
update with its Patched language banks. Successful preparation produces a distribution and an isolated
session `workspace`. They serve different purposes:

- `WORKSPACE`: the native game sources (`BuzzPrepare --generate-game`):
  `port/recompiled`, `port/spu`, `analysis/game-generation.json`, host
  adapters and lifted MultiStream modules; step 3 adds the ARM64 adapters.
  Input to the APK compiler.
- `DIST`: prepared `runtime` with disc/firmware/ELF; input to the staging helper.
- `CHECKOUT`: maintained port/CMake/Android sources used by Gradle.

Use a workspace prepared from the same source revision as the checkout.
Do not copy EU 1.02 stubs over generated EU 1.00 host adapters. For deliberately
reused workspaces, `perf/sync-native-sources.py` synchronizes native headers and
CMake with fresh timestamps, but **does not** regenerate guest sources, copy
all generators or change the SDK. Re-prepare when the generators/profile change.

```sh
CHECKOUT=/absolute/path/to/checkout
WORKSPACE=/absolute/path/to/preparation/session/workspace
DIST=/absolute/path/to/prepared/dist
PYTHON="$CHECKOUT/toolenv/bin/python"
SDL_SOURCE=/absolute/path/to/SDL-release-2.32.10
```

## 3. Generate the ARM64 adapters

BuzzPrepare generates every reviewed ARM64 adapter in one step; no Python
generator runs. Point it at the generated game sources (the `--generate-game`
output, with `analysis/game-generation.json`) and at the checkout's `port/`:

```sh
BuzzPrepare --optimize-game "$WORKSPACE" --port-sources "$CHECKOUT/port" --target android-arm64
```

It works on Windows or Linux and takes a few seconds. For each family it writes
the completion and regional PPU adapters, the image 7/36/39/40 adapters with the
animation pipeline, the video IDCT, the NEON record kernels, the local-register
audio kernels (compressor and mixer; ATRAC keeps the plain adapter), the ARM64
geometry adapter and the HLE NID table of the checkout's `ps3recomp`. It records
them in `analysis/android-adapters.json` with paths relative to the workspace,
so a workspace prepared on Windows can be copied to the WSL filesystem as is.
Gradle reads only that manifest and refuses a workspace without it, or one whose
manifest does not match `analysis/game-generation.json`. Rerun the command
after updating the checkout.

The 1.02 geometry adapter is `analysis/stagef-geometry-arm64/spu_recomp.c`. Its retained
fallbacks use the 1.02 lift. Image 41 stages a 58,624-byte binary on 1.02 and
a 59,008-byte binary on 1.00. The full 1.00 geometry adapter is
`analysis/native-geometry/phase3-host-arm64/spu_recomp.c`. Both
`buzzNeonGeometryDriver=true` and `buzzNeonHostGeometry=true` are required.
Its own adapter metadata must agree with CMake's `PORT_GEOMETRY_HOST_NEON`;
CMake rejects a mismatch. BuzzPrepare generates only this host pipeline, so
`buzzNeonGeometry` stays false.

The full host pipeline includes input decode, skinning, projection, culling,
vertex/index output and command publication. Eight-lane AVX2 operations become
pairs of NEON registers, with bounded gathers and native table lookups.
Unsupported jobs use the original whole-job fallback before external writes.
SPU extended floating-point values retain exact repair; this is not unchecked
fast-math. The selected Image7/36 leaves, Image39/40 checked arithmetic and
video IDCT adapter are separate from the full geometry driver.

### Verification on update 1.02

The APK's ARM64 library was loaded with the Android 11 AOSP libraries under
QEMU AArch64. All 421 completed image-41 replays matched the recorded DMA
order, addresses, payload bytes and final controls. This includes 63 held-out
jobs with blend streams. Two additional Polish recordings time out in the
desktop reference and are excluded from that count. A separate input/geometry
test agreed on the complete 256 KiB local store for 360 snapshots on x86-64
and ARM64, including those two Polish inputs.

On the Android 15 x86-64 emulator with ARM64 translation, the library from
the APK also passed all 421 replays, with 372 jobs taking the native geometry
path. BCUS98209 reached the game menu from a cold shader cache with the
normal intro and audio enabled. Tapping the on-screen buzzer opened the
game-type menu. Three further starts with the startup-only video skip reached
the first menu. The Android surface and touch controls stayed in landscape.

On Windows the four regional discs reached the first menu with the update
profile. All 421 outputs matched the prior regional PC build. The Windows
zero-padding policy accounts for 456 unused vertex-alignment bytes across
51 recordings. Android keeps the captured padding with the mobile defaults.
In an interleaved Windows replay benchmark the median time per image-41 job
fell from 9.32 to 8.96 microseconds (11,151 executions per block, four blocks
per build).

Use an ARM64 CPU or an emulator implementing fused ARM floating-point
instructions for arithmetic comparisons. Android 11's x86 app translator
returned zero for a fused multiply-add with exact result 0x337ffffe and
introduced differences in a geometry replay. Hardware frame rate requires
a device measurement.

## 4. Build a performance candidate or reference29

Bash command, run from `CHECKOUT`:

```sh
build_flags=()
# Use reference29.properties here for the comparison build.
profile=android/profiles/mobile-cpu.properties
while IFS='=' read -r key value; do
  [[ -z "$key" || "$key" == \#* ]] && continue
  value=${value%$'\r'} # also accept a Windows checkout's CRLF property file
  build_flags+=("-P${key}=${value}")
done < "$profile"

CMAKE_BUILD_PARALLEL_LEVEL=6 gradle --no-daemon --max-workers=6 -p android \
  -PbuzzWorkspace="$WORKSPACE" \
  -PsdlSource="$SDL_SOURCE" \
  "${build_flags[@]}" :app:assembleDebug
```

Output: `android/app/build/outputs/apk/debug/app-debug.apk` in the checkout
passed to `gradle -p`. The debug build supports `run-as` for staging/profiling;
its name does not mean the entire runtime is unoptimized: generated lifted SPU
and PPU code adds `-O2`. Every other source (runtime, port adapters, native
kernels) uses `-O1` unless `buzzNativeOptimization=2` (the EU 1.00 Thor profile)
raises it; that took the Thor menu from 253% to 243% of one core.

For the conservative baseline, omit `"${build_flags[@]}"`; missing optional
properties select the bare defaults. To reproduce an experiment, copy the
property file outside tracked sources, change exactly one property, and load
that file instead. For example, build30 differs by
`buzzGeometryDeferredClip=true`. Do not enable every switch at once.

`buzzGeometryLazyAttributes=true` tests deferred rigid/unskinned normal and UV
preparation after culling. It is OFF in the reference profile and bare build.
The complete captured-output test passes on ARM64/QEMU; this is correctness
coverage, not a phone FPS result. Weighted skinning keeps its existing pass.

`buzzGeometryZeroVertexPadding=true` tests zero-filled, unindexed alignment
bytes after the last logical vertex in the full NEON host geometry pipeline.
This avoids evaluating a padding-only vertex with an out-of-palette index.
Logical palette/index checks remain active; paired strict audits retain the
original padding policy. The property defaults false and reference29 keeps it
OFF. See [the padding contract](../docs/geometry-vertex-padding.md); ARM64/QEMU
correctness does not establish Android hardware performance.

Shared native job mode 1 also supports experimental
[direct MFC argument setup](../docs/geometry-channel-setup.md). This defaults
OFF and has no Gradle switch. Startup `BUZZ_GEOMETRY_CHANNEL_SETUP=1` enables
shared C++ address/size/tag assignments; DMA, atomics and waits still use the
SDK. Modes 0/2 and channel auditing keep general handling. ARM64/QEMU checks
pass; no phone speedup is established.

Experimental native reciprocal projection may also change thin-triangle
culling. Paired job mode 2 uses reference projection for strict published-byte
audits, including on ARM64; that audit does not validate the approximate
mode-1 policy. Reference29 keeps native reciprocal OFF. See
[projection audit qualification](../docs/geometry-projection-audits.md).

`buzzSpuJobReturn=true` enables experimental [native SPURS job completion](../docs/spu-job-return.md).
It completes the SDK's existing job-manager return on the driver stack,
preserving the non-local halt for other execution paths. Real-runtime ARM64/
QEMU checks pass; Android hardware performance is unqualified. The property
defaults false and reference29 keeps it OFF.

Verify the resulting APK with the same SDK:

```sh
"$ANDROID_SDK_ROOT/build-tools/35.0.0/apksigner" verify --verbose android/app/build/outputs/apk/debug/app-debug.apk
"$ANDROID_SDK_ROOT/build-tools/35.0.0/zipalign" -c -P 16 4 android/app/build/outputs/apk/debug/app-debug.apk
sha256sum android/app/build/outputs/apk/debug/app-debug.apk
```

Set `ANDROID_SDK_ROOT` to the SDK used in `local.properties`. Alignment checks
cover packaging; inspect each native ELF's LOAD alignment for 16 KiB as well.
Retain the actual `.cxx/Debug/<id>/arm64-v8a/CMakeCache.txt`, matching unstripped
`libmain.so`, ELF build ID, source revision and APK hash with local test results.
The Java driver archive code and native hook libraries are part of this APK;
the selected Turnip ZIP is not.

## 5. Install and stage data

Unlock the phone and authorize ADB. For a fresh install/runtime:

```sh
adb devices -l
"$PYTHON" android/stage-runtime.py --check "$DIST" --apk android/app/build/outputs/apk/debug/app-debug.apk
"$PYTHON" android/stage-runtime.py "$DIST"   --apk android/app/build/outputs/apk/debug/app-debug.apk
```

Use `--serial` when several devices are connected. The helper verifies the
EU title/ELF, installs the debug APK, checks free space and streams data into
`files/runtime` under the selected app ID. For 1.02 it includes the verified
`dev_hdd0/game/<TITLE_ID>/USRDIR/Patched` banks. It **refuses to replace an
existing runtime**; it is not an update/merge command. Windows staging uses a
temporary archive and `adb push`, requiring room for an extra runtime copy
on host and phone. Binary data must not be piped through Windows PowerShell's
text redirection; use the helper or Python byte streams.

For a new APK on an already staged phone, preserve data with:

```sh
app=org.buzzrecomp.game.update102  # org.buzzrecomp.game for EU 1.00, .us100 for US 1.00
adb shell am force-stop "$app"
adb install -r android/app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n "$app/org.buzzrecomp.game.BuzzActivity"
adb shell run-as "$app" tail -n 80 files/runtime/game-error.log
```

Use the same signing identity for updates; an incompatible signature cannot
update in place. Do not uninstall or clear app data merely to compare builds.
Startup failures before native logs are opened use the `Buzz` logcat tag.

### Experimental: shell APK with a device-built game module

`-PbuzzGameModule=true` builds `libmain.so` as a shell: the runtime, renderer,
input and UI, identical for EU 1.00, US 1.00 and 1.02. Everything that depends
on the game version moves to the `libbuzzgame` CMake target
(`cmake/BuzzAndroidGameModule.cmake`):

- every source under `buzzWorkspace` except the SDK-derived HLE NID table;
- the port sources compiled differently for 1.02 (geometry job, image 38/39
  adapters, host adapters, job corpus), with the version defines.

That target is `EXCLUDE_FROM_ALL`; it exists so `compile_commands.json`
carries its exact compile commands, and `ninja libbuzzgame` builds a reference
module on the host.

At start the activity reads `files/game/module.json` (`{"family": "..."}`) and
exports `BUZZ_GAME_FAMILY` before `libmain.so` loads, so the startup defaults
match the version. The shell then loads `files/game/libbuzzgame.so`
(`BUZZ_GAME_MODULE` overrides the path), checks the module's
`buzz_game_family` tag and copies its function table (`port/game_module.cpp`).
The functions the shell calls in the module are listed in
`cmake/BuzzAndroidGameModule.symbols`; each becomes an exported ARM64
trampoline that jumps through a slot filled at load. A function the module
lacks aborts with its name instead of jumping to address 0. The shell is
linked with `-z global` and the whole runtime and zlib archives, so the module
resolves its runtime symbols, and header-defined weak globals, against it.

Link the module against the shell's `libmain.so`. `-Bsymbolic-non-weak-functions`
is required: module constructors call module functions while `dlopen` runs,
before the trampoline slots are filled.

```sh
clang++ --target=aarch64-none-linux-android29 -fuse-ld=lld -shared \
  -Wl,-soname,libbuzzgame.so -o libbuzzgame.so <module objects> \
  -L<dir with libmain.so> -lmain -llog -static-libstdc++ \
  -Wl,-Bsymbolic-non-weak-functions -Wl,--gc-sections -Wl,--no-undefined
adb shell run-as "$app" sh -c 'mkdir -p files/game && cp /data/local/tmp/libbuzzgame.so files/game/ &&
  echo "{\"family\":\"quizworld-eu100\"}" > files/game/module.json'
```

Results on the AYN Thor (`mobile-cpu`, menu run). The split builds all used
the same `libmain.so`, built from the EU workspace; the shell objects built
from the three workspaces are identical. CPU is measured from 45 s.

| Version | Split FPS | Split CPU | Monolithic FPS | Monolithic CPU |
|---|---|---|---|---|
| EU 1.00 | 30.03 | 249.2% | 29.97 | 247.4% |
| US 1.00 | 30.03 | 258.2% | 30.03 | 249.9% |
| 1.02 | 30.00 | 257.5% | 29.97 | 252.8% |

The US and 1.02 runs followed the EU run without a cooldown (86-87 C).

#### Building the module on the phone

A split APK also carries the compiler, so the phone builds the module itself:

```sh
# Once per LLVM version (~10 minutes; no game or repository input):
tools/android/build-toolchain.sh "$NDK" /var/tmp/buzz-llvm-android /var/tmp/buzz-toolchain
# After changing the module sources or flags, per version (no game content is stored):
python3 tools/android/module_recipe.py <build>/compile_commands.json "$workspace" "$repo" \
  "$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot" android/module-recipes/<family>.json
gradle -p android -PbuzzGameModule=true -PbuzzToolchain=/var/tmp/buzz-toolchain ... :app:assembleDebug
```

- `libclang.so` and `liblld.so` (clang/lld 21.1.8, AArch64 only) are installed
  as native libraries, the only app files Android lets an app execute.
- `assets/buzz-module-kit.zip` (17 MB) holds the repository headers and the
  version-specific port sources, the API 29 NDK sysroot, the clang resources,
  and `android/module-recipes/*.json`: the exact compile commands per version,
  with paths as placeholders.
- `SetupActivity` is the launcher. It starts the game when
  `files/game/module.json` was built by this installed APK. Otherwise it offers
  to build from the BuzzPrepare workspace in `files/workspace`
  (`ModuleBuilder.java`): the recipe must match the workspace's family and
  EBOOT SHA-256. It compiles with as many jobs as memory allows (about 0.8 GB
  each), links with the NDK's link line, and installs the module.
- Debug builds start a build unattended with
  `am start -n $app/.SetupActivity --ez buzz_setup_build true`.

On the Thor (EU 1.00 workspace copied into `files/workspace`), the app built
the module in 444 s: 98 units at 4 jobs, then a 1-second link. That module ran
the menu at 30.03 FPS and 248.8% CPU, matching the host-built one.

#### Preparing the game on the phone

The split APK also carries BuzzPrepare, so a user needs only the APK, their
disc image and the PS3 firmware, as with BuzzSetup on PC:

```sh
# Qt 6.8 for Android arm64-v8a (qtbase) and the same Qt for Linux x86_64 (qtbase + icu):
tools/android/build-prepare.sh "$NDK" "$QT_ANDROID" "$QT_HOST" /var/tmp/buzz-prepare-build /var/tmp/buzz-prepare
gradle -p android -PbuzzGameModule=true -PbuzzToolchain=/var/tmp/buzz-toolchain \
  -PbuzzPrepare=/var/tmp/buzz-prepare ... :app:assembleDebug
```

- Qt for Android needs the app's Java VM, so BuzzPrepare is built
  `-DBUZZ_PREPARE_CLI_ONLY=ON` as `libbuzzprepare.so`. `PrepareService` runs
  one command line in its own `:prepare` process (`android_entry.cpp`), with
  `Qt6Android.jar` for Qt Core's JNI setup.
- AES is built in (`aes_builtin.cpp`: ARMv8 AES instructions, reference code
  elsewhere; `preparation-aes` known-answer test). The pinned HTTPS downloads
  (shared keys, disc key catalog) go through Java; C++ still checks size and
  SHA-256.
- "Prepare from disc" picks the ISO and `PS3UPDAT.PUP` with the system file
  picker and passes them as `/proc/self/fd/N`, so the disc is not copied.
  `BuzzPrepare --prepare-android ROOT` imports them, generates the sources and
  the ARM64 adapters (`ROOT/workspace`), and moves the disc, firmware and ELF
  into `ROOT/runtime`. The app installs both as `files/workspace` and
  `files/runtime`, then builds the module.
- Debug builds run it unattended:
  `am start -n $app/.SetupActivity --es buzz_prepare_game ISO --es buzz_prepare_firmware PUP`.
- The launcher is the app's home screen: the game's state with the one next
  step (prepare, build or play), readable progress with the log under
  **Show details**, and **Prepare again** for another disc or version. A new
  preparation keeps saves (`dev_hdd0/home`), trophies, `pc-settings.ini`,
  `input-settings.ini`, phone pairings and custom question packs.
- **Question packs** (right-hand side) installs Question Studio packs
  (`any-name.edat`, numbers 101 and up) into
  `dev_hdd0/game/<title>/USRDIR/PACKnnnn/` and removes them. Like Studio's
  installer it checks the stored ZIP, the pack's scripts and the
  pack number and language in every question database, and asks before
  replacing an installed pack. It does not compare category ranges; Studio
  assigns distinct ones. Encrypted Store packs (NPD) still need Studio on PC.
  Packs are turned on or off in the game (Extras > Manage Quiz Packs).

On the Thor, from the EU 1.00 retail ISO (7.9 GB) and firmware, preparation
took 12.5 minutes (4 fingerprinting, 4.5 extracting, 2.5 generating) and the
module build 381 s. All 189 workspace files are byte-identical to the PC's
BuzzPrepare output. The menu ran at 30.00 FPS and 249.2% CPU. That run used
files in the app's external folder and a device with permissive SELinux.

A Galaxy S21 Ultra (Exynos 2100, Mali-G78 r38p0, Android 15, SELinux enforcing)
covers the rest: files chosen in the system picker, preparation in about 12
minutes and a module build of 816 s. Two Mali differences are handled in the
Vulkan backend (`cmake/BuzzVulkanUpload.cmake`):

- No BC textures: BC1-3 are decoded to RGBA8 at upload
  (`port/vulkan_bc_fallback.h`, test `tests/bc-decode-test.c`).
- A render pass with more than about 3700 vertices loses or misplaces triangles
  of its first draw. On Arm GPUs a merged pass stops at 2048 vertices or
  128 KiB (`port/vulkan_pass_budget.h`); other GPUs keep unlimited passes.

The menu does not hold 30 FPS there: the phone lowers its CPU clocks when warm.

The release shell builds from the checked-in PPU ABI template and SDK HLE
sources. The workspace-based split build can generate updated module recipes
when the game adapters change.

## 6. Touch controls, Turnip and lifecycle

The right-hand local buzzer has the physical order **red BUZZ, blue, orange,
green, yellow**. `P1` selects a player from the configured 4 or 8. Multitouch
is supported; focus loss, pause and menu opening release held inputs. The menu
button (top left) or Android Back opens the settings. The app keeps the display
awake while foregrounded and uses landscape orientation.

The on-screen controls hide when unused (**Settings > Controls > On-screen
buzzers**): by default any touch shows them, and six idle seconds or input from
a controller (the handheld's own buttons count) hides them. **Always shown**
keeps them; **Off** removes the buzzers. The arrow beside `P1` hides the
buzzers; the **BUZZ** tab at the right edge brings them back.

The settings menu uses the whole screen on Android, sized from the display
density (touch rows of at least 48 dp), and lists scroll by dragging. Android
has no window size, display mode or texture-folder rows; **Quit game...**
also offers **Restart game**, for changes that apply at the next start.

Phone buzzers work as on PC (**Settings > Phones > Host phone buzzers**): other
phones on the same Wi-Fi open the shown address or QR code in a browser, then
press a button on the game's player screen to join. If there is no shared
Wi-Fi, turn on the device's hotspot and connect the phones to it. Tested on the
reference device: joining, BUZZ and colour buttons, about 60-70 ms round trip.

GPU drivers are in **Settings > Graphics**. **Install GPU driver from ZIP...**
takes an AdrenoTools package (ADPKG) with `meta.json`, its ARM64 `libraryName`
and dependencies at the archive root. The importer validates metadata/API, ELF
architecture, paths, duplicates and expanded size (up to 256 MiB), copies it
into the app (`files/drivers/<id>`; the ZIP can be deleted) and selects it; an
identical driver already installed is reused. **GPU driver** switches between
the system driver and every installed one, and **Remove** deletes the shown
one unless this run uses it. A change applies from the next start (Restart
game). The app does not download or bundle drivers. If a selected driver fails
before its first presented frame, the following launch falls back to the
system driver; failures after the first frame require manual selection of the
system driver.

Custom loading uses pinned libadrenotools without root; SDL and RSX share the
same forwarding loader. Hook libraries are packaged separately from the app's
normal link namespace. Vulkan 1.1 instance negotiation falls back to 1.0 where
needed. Surface recreation follows SDL activity callbacks when returning from
the picker or Home; this is separate from a game-process restart.

The reference device used Turnip Gen8 V38, ZIP SHA-256
`642cb514534dc6b712ce0fb16aa76db566359b6c8542f0577f8ba6dd3aff8674`.
This identifies one tested driver, not compatibility with every Adreno/kernel
or other GPU. Keep driver choice constant when comparing code changes. Home /
resume and rendering worked on the tested phone; qualify other devices and
system dialogs separately. A successful import alone is not a driver/FPS test.

## 7. Correctness and performance validation

The public tests contain synthetic states. Captured game corpora and generated
oracles remain local and are not required to publish the source tree. Build
adapters and generate the corresponding oracles before private corpus tests.
AArch64 GCC/G++, `qemu-aarch64` and its glibc sysroot are required for the ARM
host tests; QEMU validates correctness, never Snapdragon FPS.

```sh
sh tests/scripts/test-image36-arm64.sh "$WORKSPACE"
sh tests/scripts/test-video-idct-arm64.sh "$WORKSPACE"
# In the prepared workspace, after its required oracle generation:
sh tests/scripts/test-geometry-driver-arm64.sh
# Complete private geometry corpus; use an ARM64 Linux libz.a:
sh tests/scripts/test-geometry-host-arm64.sh /path/to/image41-corpus /path/to/arm64/libz.a
# Inventory consistency, no SDK/device required:
python3 tools/document-optimizations.py --check
```

The broader CPU suite uses the CMake-generated renderer adapter rather than a
hand-recreated version; see [performance checks](../docs/performance.md).
The optional `-PbuzzNativeImage39Bounds=true` object-visibility experiment is
OFF by default and remains OFF in reference29. It requires `buzzNeonJobFp`,
updated native sources and the BuzzPrepare adapters from step 3. It selects
the wrapped EU100 image39 source and checked NEON bounds driver. Runtime
`BUZZ_STAGEF=1` with mask bit 8 is also required; add it to the intended kernel
mask rather than replacing other selections. `BUZZ_IMAGE39_BOUNDS=0` rolls
back to the original function. Whole-image `SPURS_NATIVE_IMAGE39_FP` can stay
0. ARM64/QEMU checks arithmetic and output only; Android device performance
and native gameplay progression are not yet qualified. See the
[bounds contract](../docs/native-jobs.md#image-39-object-visibility-and-descriptor-requests)
and [offline checks](../docs/performance.md).

The optional `-PbuzzNativeImage39Request=true` experiment requires
`-PbuzzNeonJobFp=true` and the BuzzPrepare adapters from step 3. It uses
the portable native descriptor-request plan; unsupported requests retain the
original implementation. Bare builds and reference29 leave it false. ARM64
oracle validation does not establish phone FPS; qualify it against the same
Turnip version, scene and thermal conditions before promoting a device default.
The geometry oracle compares 19,508 captured jobs with the original producers;
the deferred-clip test also compares ordinary, special and random-bit inputs.
Driver archive checks can run on JDK 17:

```sh
javac -d /tmp/buzz-java android/app/src/main/java/org/buzzrecomp/game/DriverArchive.java tests/DriverArchiveTest.java
java -cp /tmp/buzz-java org.buzzrecomp.game.DriverArchiveTest
```

For frame-time capture, create the marker and restart:

```sh
adb shell run-as org.buzzrecomp.game touch files/runtime/profile-frames
adb shell am force-stop org.buzzrecomp.game
adb shell am start -n org.buzzrecomp.game/.BuzzActivity
# After the chosen measurement interval (Bash binary-safe redirect):
adb exec-out run-as org.buzzrecomp.game cat files/runtime/frame-times.csv > frame-times.csv
# Disable diagnostics for normal play, then restart:
adb shell run-as org.buzzrecomp.game rm -f files/runtime/profile-frames
```

The marker enables the frame CSV. Vulkan CPU/wait counters, which read the
clock around every draw, need a second marker, `files/runtime/profile-vulkan`.
A profiled launch
replaces the CSV; pull it before restarting. Removing the marker without a
restart does not disable already-cached settings. Run CPU `simpleperf` separately
from FPS qualification and symbolize with the matching unstripped ELF/build ID.

For comparisons: bind APK hashes and driver version, use the same saved-data
seed, scene, resolution and timing window, match starting temperature, record
thermal state and PID continuity, and repeat in counterbalanced order (ABBA).
Do not dismiss a failed/minimized/locked run silently. Compare whole-window
presentations/time plus P95/P99, not a screenshot's one-second counter. Menus
have camera-dependent costs. Movies may repeat decoded frames while presentation
FPS exceeds 60: check unique movie-frame progress and audio synchronization.
Full-round/scoring/input/audio validation is a separate step from menu FPS.

### Bounded debug-device diagnostics

Additional opt-in diagnostics (never shipping defaults):
`--ei buzz_test_job_workers 1..4` changes the existing SPURS list-worker count;
`--ez buzz_test_timeline true` captures the existing dependency timeline for
seconds 32–42, with a 500,000-span cap; `--ei buzz_test_timeline_start N` moves
the ten-second window to start at second N (for example 60 for the menu). The
bounded process deadline must end at least 18 seconds after the start. The trace is app-private
`files/diagnostic-timeline.txt`; inspect it with the SDK's `tools/ftrace_report.py`.
Neither diagnostic is a clean FPS benchmark. CPU affinity is applied to the
foreground SDL/game thread after surface/focus readiness, not to Android's UI
or the Java watchdog; unavailable masks abort the diagnostic rather than
silently using a subset.

The whole image40 animation pipeline runs on Android ARM64 with the shared
NEON vectors, checked exceptional-lane repair and restored FPCR/FPSR. Step 3
wraps the exact pinned image40 fallback with it. `buzzAnimationJob=2` selects
native/original whole-job I/O checks, `1` native execution without duplicate
checking (mobile-cpu) and an empty value the original job. An explicit
`BUZZ_ANIMATION_JOB` environment value still wins. Bare Android builds do not
acquire the qualified desktop native-job defaults.

Step 3 additionally emits two private, hash-bound ATRAC filter blocks. The Gradle property `buzzNeonAudioDsp` selects
these with the compressor and mixer adapters.
The original remains the fallback. This is not an approximate or replacement
audio decoder. The host sanitizer suite also checks these blocks; native ARM
checks include all GPR/LS state, tail continuations and FPCR/FPSR restoration.
Successful correctness checks have **not** established a whole-game FPS gain.

Fresh Android installations now start with a 30 FPS presentation limit. Saved
settings still take precedence, including an explicit uncapped selection.
Desktop defaults are unchanged. This limits presentation, not guest simulation
speed, and does not establish a sustained gameplay performance result.

Android also creates a private `files/runtime/spirv-cache` folder and enables
the SDK's existing `PS3RECOMP_SPIRV_CACHE`. This is separate from the D3D shader
cache. Shader text/stage, translator build and glslang version qualify disk
entries; invalid entries are recompiled. Writes are immediate and atomic, so
a diagnostic process kill does not discard all successful translations.
An explicit environment override (even an empty value to disable it) wins.
The cache is disposable, contains game-derived data, and must not be bundled
with distributions. A warm cache reduces repeated shader translation, not
driver pipeline creation or all first-visit shader stutter.

The [Vulkan renderer](../docs/renderer.md#vulkan-studio-startup) also saves
driver-specific data under `files/runtime/vulkan-cache` and batches startup
texture bursts on asynchronous contexts. Keep this directory private too.
If the first studio frame takes time to build, Android displays a spinner
independently of the render thread. Every five seconds during a prolonged
wait, logcat reports the current frame's pipeline request count under
`Buzz`. A changing count shows progress even if the FPS overlay is frozen.
An unchanged count alone cannot identify the cause of the delay.

### Studio startup report on Android

The regular split APK keeps a small local report for the current launch and
the previous launch. After closing the game, open **Show details** in setup.
**Copy BuzzVK** copies just the two sets of diagnostic samples to the clipboard.
Nothing is sent automatically. The report excludes screenshots, game text,
paths, player names and the general setup and game logs.

The background sampler reads counters independently of the renderer. It
keeps the most recent eight samples per launch, taken about five seconds
apart while resumed, plus the final state within that limit. It stops
after three distinct frames above 50 draws have reached a successful or
suboptimal Vulkan present, or after about five foreground minutes. A
force-stop can lose changes after the last sample. In a debug build the
same files are `files/studio-startup.txt` and `files/studio-startup.txt.prev`.

| Field | How to read consecutive samples |
|---|---|
| `surface`, `overlay` | Check for a missing Android surface or open settings before interpreting a pause. |
| `gpu`, `drv`, `bc`, `customRequested` | Vulkan vendor/device IDs, driver version, BC compression enabled and whether a custom driver was requested. A request alone cannot confirm which library loaded. |
| `flips`, `completed`, `draws` | Guest frame boundaries processed, backend frames through the fence wait and draws in the latest one. Advancing counters with four draws differ from a single frozen four-draw frame. |
| `requests`, `uploads` | Pipeline requests in the current startup frame (−1 after the first detailed submit), and cumulative texture upload attempts. |
| `vs`, `fs`, `pipeline`, `submit`, `fence`, `acquire`, `present` | Completed calls / calls in progress for translation and shader modules, graphics pipeline creation, queue submission, GPU fence waits and swapchain operations. A nonzero second value with a stationary first value across samples helps localize a stall. |
| `errors`, `last` | Unexpected results and the latest stage/code. Shader translation uses the adapter return code. Other stages report VkResult. Out-of-date surfaces can recover. |
| `accepted`, `studio` | Successful or suboptimal presents and distinct detailed frames among them. Redisplaying one image cannot finish sampling. An accepted present does not prove that the image contains visible pixels. |
| `prevDraws`, `gapMs` | Draw count just before the transition and time between backend frames across it. The interval includes all work and any pauses. |

These are independent samples. Check changes across multiple lines and
the final error code before attributing a slowdown to a particular call.

Debug APKs accept an optional process deadline, independent of SDL, the guest,
and the render loop:

```sh
adb shell am start -n org.buzzrecomp.game/.BuzzActivity --ei buzz_test_seconds 35
```

The process terminates at the deadline (5–60 seconds); ordinary launches and
non-debuggable APKs do not arm it. This is not a thermal monitor. Also run a
device-local thermal supervisor for stress tests, recording CPU/GPU sensors
rather than treating battery temperature as SoC temperature. Do not raise a
stop threshold just to finish a failed benchmark.

For a matched menu scene, `--ez buzz_test_skip_intro true` uses the existing
desktop startup-only video skip. It requires a bounded debug run; real media
calls return at the first menu. Do not use it to qualify movie playback.
`--ei buzz_test_idle_ms N` (0..16) selects the existing FIFO idle retry timeout
for that bounded debug process only. It does not change saved preferences or
normal defaults. Zero can busy-poll; do not use it as a battery-friendly preset.
Always wake/unlock the device before a visible-game test: starting an Activity
over ADB does not wake a sleeping handheld. On dual-screen devices explicitly
select the game's physical display when capturing, rather than relying on
`screencap`'s default display.

For a bounded debug run only, `--ei buzz_test_cpu_mask 7` constrains new native
workers to CPUs 0–2, **if those CPUs are available**. CPU numbering and capacity
are device-specific: this is a diagnostic comparison, not a shipping affinity
policy or a claim about unrestricted performance.

Ordinary launches apply a **default CPU placement** on CPUs that have both
efficiency and at least three performance cores (read from `cpu_capacity`):
the game's native threads stay on the performance cores and three SPURS list
workers are used (four from six performance cores up). The log line
`CPU policy: ...` (logcat tag `Buzz`, and `game-error.log`) says what was
applied. The mask is put back after a return from the background. CPUs
without efficiency cores are left alone. `--es buzz_test_env
BUZZ_ANDROID_CPU_POLICY=0` (bounded debug run) restores Android's own
scheduling and four workers for comparison; a diagnostic CPU mask replaces
the policy; an explicit `buzz_test_job_workers` is kept. The rule itself is
`port/android_cpu_policy.h`, tested by `tests/android-cpu-policy-test.cpp`.
It was derived from AYN Thor measurements ([investigation](../docs/thor-diagnostics.md))
and has not yet been run as a default on a device.

`--ez buzz_test_input_file true` (bounded debug run) points the virtual
buzzer's test mailbox at app-private `files/test-input.txt`; write
`<sequence>:<hex mask>` lines with `run-as` to press buttons without touching
the screen (`perf/android-press.sh`; player 1: red 1, yellow 2, green 4,
orange 8, blue 10). `--es buzz_test_env "NAME=value;NAME=value"` sets further
diagnostic environment before the runtime reads its options.
`perf/android-menu.sh` combines these with a device-local supervisor
(`perf/android-supervisor.sh`: temperature limit, deadline, per-thread CPU and
cpufreq samples) into a matched main-menu measurement.

`--ez buzz_test_pc_samples true` records 100 CPU-Hz instruction-pointer samples
in internal `files/diagnostic-pc-samples.bin`, plus a `.maps` snapshot. It
requires the deadline and an unused SIGPROF/ITIMER_PROF, and adds overhead.
Symbolize against the exact matching unstripped `libmain.so`; preserve that ELF
before rebuilding. The binary has an 8-byte `BZWPC001` header, a little-endian
64-bit image base, then 16-byte `{uint64_t pc; uint32_t tid, reserved;}` records.
It also enables the POSIX `AUDIO_RATE` diagnostic (blocks/s and queue depth).
No device security settings or driver replacement are required.

`--ei buzz_test_audio_mode 0|1|2` selects original/local-native/compare mode
in an APK built with the experimental audio DSP adapters. It requires a
bounded debug run. Compare mode keeps original results and checks at most
16 complete contexts per entry; it is not a performance mode. PC sampling
also reports SPIR-V translation/memory-hit/disk-hit counters every five seconds.
Avoid live ADB screenshots during a performance/thermal measurement; capture
separately, preferably with the guest paused.

Android pause state combines surface readiness, resumed/focused Activity and
the native settings menu. Returning from the background cannot unpause an open
menu, and closing that menu cannot resume a hidden Activity. Surface lifetime
exclusion remains in place. This is not a generic suspend of every guest thread.

`BUZZ_ANDROID_LIMIT_EXPORTS` defaults ON for Android. The link version script
exports only `SDL_main` and this Activity's JNI entry points; SDL and GPU-hook
libraries keep their own exports. Audit the matching unstripped `libmain.so`
with `tests/check-android-exports.py --readelf PATH_TO_NDK_LLVM_READELF ELF`.

`BUZZ_ANDROID_SHADER_CONTEXT_CHECKS` defaults OFF. This selects SPIRV-Tools'
own `SPIRV_CHECK_CONTEXT` build option: its costly developer-only IR def-use
reconstruction/comparison was sampled on the render thread during first-visit
shader compilation in Debug APKs. Shader legalization/optimization and the
Vulkan binding contract remain enabled and unchanged. Set the option ON when
investigating the shader compiler itself. Desktop builds are unaffected.

The POSIX audio thread now waits for SDL queue space *before* mixing/notifying
the guest. If no audio device exists, it uses a monotonic 256/48000-second
clock instead of 2 ms polling, dropping missed deadlines rather than bursting.
Windows/WASAPI behavior is unchanged. The pure fallback-clock test is:

```sh
cc -std=c11 -Wall -Wextra -Werror ps3recomp/libs/audio/tests/test_audio_block_clock.c -o /tmp/audio-clock-test
/tmp/audio-clock-test
```

### Experimental scoped audio DSP adapters

These are **OFF by default**, separate from reference29. See
[the Thor investigation](../docs/thor-diagnostics.md) for qualification limits.
The generator accepts only the audited canonical 1.00 source hashes and leaves
all other functions unchanged. Nine selected leaves retain instruction/store
order, exact exceptional-lane repair, original reciprocal/interpolation helpers,
and original fallback for external LS or enabled LS debug hooks. Host FPCR/FPSR
is restored on every exit; no whole-image FP mode or audio disable is used.

Generate the three adapters and select `buzzNeonAudioDsp=true` in the Gradle profile:

```sh
python3 tools/codegen/generate-audio-compressor.py --workspace "$WORKSPACE" --include-mixer --include-atrac
# Complete-state host validation (ASan/UBSan; not ARM64 NEON qualification):
sh tests/scripts/test-audio-dsp-host.sh "$WORKSPACE"
# Update 1.02 workspace: the joined mixer loop against the original split lift
# (regenerates with --update-102; rerun the generator with the build's flags after it).
sh tests/scripts/test-audio-mixer-join.sh "$WORKSPACE" --arm64-local
```

`BUZZ_AUDIO_COMPRESSOR=0` rolls back to original functions without regenerating
inputs. Set `buzzNeonAudioDsp=false` to remove the adapters from a rebuild. APKs built without these adapters
retain the original audio path regardless of diagnostic mode selection.
