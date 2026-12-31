# Optimization status and reproducible profiles

This is the index of retained optimizations, optional experiments and diagnostics.
The generated tables below cover every port-owned CMake `option`, string tuning
switch, optional Android Gradle property and embedded runtime value. The pinned
SDK has additional internal settings; its full configuration is not an Android
preset. Build switches, environment overrides and in-game preferences are
separate layers. Setting an environment variable cannot restore code omitted
at compile time. Most environment options are cached: change them before launch.

## Which configuration is enabled?

| Configuration | Enabled behavior | What it does not imply |
|---|---|---|
| Bare CMake / Gradle | Source defaults in the generated tables; shared unconditional adapters below | Not the tested phone profile; most optional Android paths default to false |
| Supported Windows EU/US 1.00 native build | Hash-bound geometry/animation/completion adapters and region-bound `eu100-vulkan-native-v1` / `us100-vulkan-native-v1` defaults when CMake's qualification checks pass | Does not enable every `BUZZ_RENDERER_*` experiment; 1.02 uses the separate bindings below |
| Quiz World 1.02 desktop Vulkan/AVX2 | BCES00440, BCES00644, BCES00647 and BCUS98209 share the same executable. The build includes regional PPU kernels, native completion, Image 39 bounds, requests and six RSX command writers, host animation, geometry data and command publication, video IDCT and MultiStream compressor/mixer/ATRAC | The desktop update also binds the common job preamble, ring allocator, weighted blend streams and seven geometry fallback kernels. Mobile performance requires separate qualification |
| Linux x86-64 preparation build | Shared runtime/renderer improvements; exact options from `tools/build-linux.py` and its generated cache | Not the Android NEON profile; a reused cache can retain research options |
| Android phone reference 29 | Every choice explicitly listed in [reference29.properties](../android/profiles/reference29.properties); NEON host geometry, selected audio/video leaves, renderer and scheduler options | A comparison baseline, not independently proven wins for every enabled switch; Turnip is a separate runtime driver selection |
| Android deferred-clip experiment (30) | Reference29 plus `buzzGeometryDeferredClip=true` | Not promoted: repeated phone tests did not show a whole-game FPS benefit; default remains false |

The November 6 phone comparison used two runs per version, the same animated
menu and Turnip: reference29 19.52 FPS, deferred-clip 19.42 FPS; P95 78.14 versus
80.11 ms. The difference was smaller than the run-to-run spread. Stable 30 FPS
is not achieved by this profile. A faster isolated kernel does not establish
higher game FPS. Private traces/APKs remain outside Git.

## Regional 1.02 desktop verification

All four regional PKGs produced identical decrypted executables. The initial
Windows 1.02 build (SHA-256 prefix `3f3e132b`) ran on a Ryzen 9 7900 and RTX
4060 Ti at 1280×720 in a connected RDP session. Each edition ran twice, in
reverse order on the second pass. Each launch used fresh runtime data, skipped
intro movies, disabled the frame limit and selected the main Play a game menu.
All 1,230 half-second samples recorded one game process and zero build tools.

The 40–60 second window used presentations and intervals from `BUZZ_RENDER_PERF`.
Screenshots at 60.3 seconds confirmed the menu. The animated background camera
advanced at slightly different times. Combined FPS uses total presentations
divided by total measured time. P95 uses pooled frame intervals from both runs.

| Disc and update | First run FPS | Reverse run FPS | Combined FPS | P95 interval |
|---|---:|---:|---:|---:|
| BCES00440 1.02, GBR | 99.19 | 97.64 | 98.41 | 13.19 ms |
| BCES00644 1.02, INE | 104.43 | 102.84 | 103.63 | 13.04 ms |
| BCUS98209 1.02, USA | 96.97 | 98.52 | 97.74 | 13.19 ms |
| BCES00647 1.02, RUS | 95.03 | 99.47 | 97.25 | 13.17 ms |
| BCES00644 1.00, INE | 119.93 | 121.30 | 120.62 | 12.61 ms |

The fastest of the three new regions averaged 6.0% more presentations per
second than the slowest. Restricting the window to 40–50 seconds gave 97.8,
100.2 and 97.2 FPS for Australia, Western Europe and USA. Western European
1.02 averaged 14.1% below its disc build over the full window. Round frame
times require separate measurements.

Image 39 replay checked 152 submissions. Of those, 55 had identical inputs
throughout and 97 saw concurrent input changes. The mixer, compressor and
ATRAC adapters passed 800 live comparisons across 50 DSP entry points on
the US installation. All six Image 39 command writers are bound to the update.
The 1.02 Image 41 adapter enters the native outer driver after context
initialization on admitted jobs. The two versions assign different registers
to the vertex-output record and allocation flags. The adapter binds these
registers, publication return addresses and read-only command tables to the
update. Both builds size and publish indices and vertices and emit RSX command
buffers on the host. The initial update implementation retained its original
ring allocator and additional blend streams. The 1.02 Windows profile also enables the disc's
unindexed vertex padding policy. In 240 captures from Australia, Western
Europe and the US, transfer addresses, sizes, logical payloads and exit controls
matched the original. In 31 jobs, 292 unindexed alignment bytes were zeroed.

### Eastern Europe 1.00 and 1.02 in the Polish menu

The November 28 A–B–B–A used the same BCES00647 disc and Polish bank in a
disconnected Windows session. The update EXE SHA-256 starts with `03a5141c`.
One game ran at a time on the RTX 4060 Ti using Vulkan mailbox presentation.
The WTS session and protocol, active console ID, game count and build-tool
count stayed constant in all 492 half-second samples. All four screenshots
showed “Zagraj w grę” immediately after the measured 40–60 s window.

| Version | Runs in order | Combined FPS | P95 interval |
|---|---|---:|---:|
| 1.00 | A1 102.62, A2 102.63 | 102.63 | 13.87 ms |
| 1.02 | B1 94.79, B2 95.83 | 95.31 | 14.28 ms |

The update presented 7.1% fewer frames per second in this scene. Of 120 Polish
menu geometry submissions, 98 reproduced every byte on both paths and 20
differed only in unindexed vertex padding. Two submissions reached the offline
replay timeout on both paths and are excluded from that comparison.

### Updated geometry bindings

The desktop 1.02 adapter now prepares the common job frame and context on the
host. The update relocates the input pointer table to `0xE380` and exchanges
the allocation and vertex-record registers. Optional metadata transfers and
STOP descriptors retain the original setup. The ring allocator uses the
update's instruction ordering and registers, including reservation handling
on the reporting paths. A comparison against the original covered 5,820
register, local-store, ordered I/O and exit cases.

Weighted blend streams now use the shared host decoder, weighted scatter
and normalization. The 1.02 list controller also reproduces the running
status set by the original interpreter handoff at `0x0D60`. All 160 morph
jobs captured from a scripted US 1.02 session reproduced the ordered DMA data and
exit controls. In three jobs only unindexed vertex alignment bytes changed.
All 66 additional fixtures made from 1.00 morph inputs matched the 1.02
reference exactly. These fixtures are separate from the 160 live captures.

The update relocates the Image 38 gather job's DMA size mask from
`0x09C4` to `0x09B4`. Its native adapter matched all 1,903 ordered transfers
and exit controls on 52 Polish captures. Image 34 also resumes directly at
`0x1498` and `0x1EC0`. Indirect resumes preserve the previous interpreter
handoff's SPU status. All 80 reference captures matched, including 2,560
transfers and the final status.

Both builds enable the seven desktop geometry kernel families (mask
`0x33B`). Outside the whole-job host path, the 1.02 bindings use the update's
register allocation and scheduled operations with local vectors and direct
SIMD local-store reads and writes. On 400 captured update jobs, 185,346
individual block comparisons matched every register, local-store byte and
continuation across all seven families.

After binding the gather job, the two indirect continuations and the common
geometry preamble, the Polish A–B–B–A runs measured 101.26, 97.55, 98.15
and 102.86 FPS. Combined FPS was 102.06 on disc and 97.85 on update (4.1%
lower). P95 frame intervals were 13.91 and 14.15 ms respectively. The same
Polish menu, GPU and disconnected WTS session were verified for all four
runs. The measured update executable's SHA-256 starts with `1d939f86`.

### Final four-region Windows comparison

Each row pairs a region's disc executable with its own resources and 1.02
package. The three European/Australian discs share a 1.00 ELF. The US disc
has a separate 1.00 ELF (`fb78b9e6`), used to build its own reference. All
four 1.02 installations used Windows executable `3aa501909d36`. Its native
geometry execution counter also reports completed update jobs to replay.

| Edition and language bank | 1.00 FPS | 1.02 FPS | Change | 1.00 P95 | 1.02 P95 |
|---|---:|---:|---:|---:|---:|
| Eastern Europe, POL | 103.39 | 94.21 | −8.9% | 13.76 ms | 14.33 ms |
| Western Europe, INE | 104.87 | 99.27 | −5.3% | 13.76 ms | 14.13 ms |
| Australia, GBR | 101.14 | 96.28 | −4.8% | 13.90 ms | 14.16 ms |
| USA, USA | 103.12 | 94.88 | −8.0% | 13.66 ms | 14.25 ms |

Each region ran in 1.00, 1.02, 1.02, 1.00 order on the same RTX 4060 Ti.
The 1,966 half-second samples recorded one game, zero build processes and
the same disconnected WTS session throughout. Captures following each 40–60 s
measurement confirmed the same main menu and camera setting within each
region. FPS is total presentations divided by total duration. P95 pools the
individual frame intervals. Other processes used 11% of total CPU capacity
during the slower Polish 1.02 pass, compared with 4–6% in the other Polish
passes. Earlier Polish measurements on `1d939f86` are reported above.

A separate CPU replay used 63 matched geometry blend inputs, repeated 150
times in each arm. It measured 25.63, 23.41, 23.18 and 25.54 microseconds per
job in A–B–B–A order. All four runs matched each version's reference data and
exit controls. This measures native blend execution in isolation.

In the Polish single-player challenge, identical buzzer inputs selected the
first challenge and player. The 185–205 s window measured 126.52, 122.25,
122.40 and 125.23 FPS. Combined FPS was 125.88 on 1.00 and 122.33 on 1.02
(2.8% lower), with P95 frame intervals of 11.47 and 11.32 ms. All four
captures at 205.3 s showed the same green challenge stage. The camera varied
between a wide shot and a close-up of Buzz. All 1,597 session samples passed
the same process and disconnected-session checks as the menu series.

In the Polish menu, the extra 0.94 ms per frame comprised 0.58 ms in the RSX
worker's wait, 0.33 ms processing the command queue and 0.03 ms presenting.
Two further serial A–B–B–A series varied the maximum idle wait on both builds.
The update averaged 8.6% fewer FPS at the default 4 ms and 8.1% fewer at 0 ms.
With Vulkan counters enabled, the menu batched 1,255 draws per presented frame
on 1.00 and 1,254 on 1.02. The producer-side cause remains undetermined.

## Android mobile CPU geometry and SPURS

The EU 1.00 mobile CPU profile uses ARM64 projection, index decoding and SPURS DMA copy optimizations qualified on 19,508 saved jobs. The [replay results from 29c8a85](android-geometry-spurs-after-29c8a85.md) include CPU timings, remaining hotspots and the decisions for all 26 trials. The [skinning, rigid transform and full-image replay](android-skin-image-after-42b2db9.md) covers the following 29 trials and the separate CPU timings for each stage.

### What the ARM64 work means for x86

Every SIMD kernel qualified on the Thor already has an x86 original that came first: image 7 bulk conversion (AVX2), the ranked index remap (SSE), the localized audio mixer/compressor (`BUZZ_AUDIO_X86_RTZ`) and the result-only float classification (`PORT_RTZ_RESULT_GUARD`, on in every supported desktop build). The NEON versions are ports of those, so there is nothing to rewrite for AVX.

The portable runtime changes of the Thor profile are on in every native desktop build (`tools/desktop_adapters.py`: the EU 1.00 scene adapter or the US 1.00 / 1.02 studio adapter, Windows and Linux): `BUZZ_SPURS_PUBLISH_SETTLE`, `BUZZ_SPU_ATOMIC_LOCK_TRIM`, `BUZZ_SPU_LIST_PUT_LEAN` (on Windows it also enables the SDK's lean GET/PUT path, which was POSIX only, with the usleep wait-site wake of the full path; EU 1.00 uncapped menu ABBA on a 9800X3D: 152.9/153.5 FPS and 35.3/34.3 ms CPU per frame against 153.4/150.8 and 34.7/34.9 with `SPU_DMA_FULL=1`, i.e. neutral) and `BUZZ_CRI_MPV=1`. The ordered slot join (`port/native_join.h`) is now generated for all three executables; the US 1.00 (0x26A4D0) and 1.02 (0x26C030) joins are the EU function relinked.

Measured on a Ryzen 7 9800X3D (2026-12-05, Vulkan, uncapped animated menu, 58 s window, quiet machine):

| Executable | Check | Result |
|---|---|---|
| EU 1.00 | ABBAAB, A = defaults, B = `BUZZ_CRI_MPV=0 SPURS_PUBLISH_IMAGE=-1` | A 145.6/153.6/153.3 FPS, 35.6/34.2/34.0 ms CPU per frame; B 148.3/150.8/149.9 FPS, 35.3/34.7/35.1 ms. About +1% FPS and -1% CPU per frame (+2.5% / -2.6% without the first, warm-up run) |
| EU 1.00 | native decoder in game | 0.62-0.67 ms per picture, no refusals or slice errors |
| US 1.00 | `BUZZ_CRI_MPV=2` compare, 1,800 pictures (machine under other load) | no slice errors, worst PSNR 72.4 dB, max difference 1 level; native 0.80 ms against 5.23 ms per picture |
| EU 1.00 / US 1.00 | boots to the menu with join and settle | 15/15 and 10/10 |
| 1.02 | boots to the menu | 45/45 with settle, join and the shipped completion mode 2 (15 of them from the new built-in default). The lifted completion (mode 0) hung 3 times in 52 boots (1 in 8 without settle or join, 1 in 9 with settle only, 1 in 35 with both) (main thread waits on frame flag 0x701EB380 with no bits, all chains parked, no SPU busy). Standalone builds always defaulted to mode 2; non-standalone 1.02 builds had no `runtime_defaults.inc` and ran mode 0, so `port/runtime_defaults.cpp` now defaults them to 2 as well |

The 1.02 menu does decode the monitor videos; the earlier desktop run never reached a decode because it hung at boot. In compare mode on the Thor (`BUZZ_CRI_MPV=2`) 1.02 decoded 1,200 pictures with 0 slice errors, worst 72.5 dB and max diff 1, 1.0 ms native against 7.7 ms original per picture, so every executable now uses the native decoder (1.02 through layout 1 in `port/native_cri_mpv.cpp`). At run time `BUZZ_CRI_MPV=0`, `SPURS_PUBLISH_IMAGE=-1` and `BUZZ_JOIN_ORDERED=0` restore the original paths.

## Steam Deck scoped audio arithmetic experiment

`tools/build-linux.py build --media-cpu --audio-x86-rtz` enables checked native
single-precision arithmetic only inside the generated audio kernels. It saves
and restores MXCSR around each kernel, retains exact exceptional-value repair,
and leaves channel operations and the rest of each SPU image unchanged. It is
OFF by default and requires the AVX2/FMA native profile. CMake rejects a mismatch
between the generated kernels and `BUZZ_AUDIO_X86_RTZ`; the definitions must be
set before the forced helper-header include.

The x86 qualification includes 8,800 complete-state synthetic comparisons,
address/undefined-behavior sanitizer checks, caller FP-state restoration and
176 live comparisons across all 11 kernels. Microbenchmarks improve over the
existing localized software-arithmetic kernels. On the Steam Deck, two matched
menu pairs reduced CPU time per frame from 165.80 to 160.78 ms (3.0%), while
mean FPS changed only from 24.83 to 24.92 (0.35%). That FPS difference is too
small to establish a meaningful improvement. One capped comparison improved from 22.87 to 23.22 FPS and reduced CPU time
per frame from 174.89 to 167.58 ms; this is still well below the 30 FPS target. These checks do not establish stable 30 FPS or full gameplay
qualification. Run `tests/scripts/test-audio-dsp-host.sh WORKSPACE --x86-rtz` and
`tests/scripts/test-audio-x86-includes.py WORKSPACE` against a private prepared
workspace. The local Steam Deck optimized rebuild profile enables this option
after a clean 310-second run reached a scored answer and the normal rebuild
reproduced the tested executable exactly. Omit `--audio-x86-rtz` on the next
build to restore the default path.

## Steam Deck runtime/native profile-guided optimization

`tools/build-linux.py build --native-jobs --pgo-profile FILE` consumes a private
merged Clang instrumentation profile for the runtime and selected native job
translation units. The normal build explicitly sets PGO to OFF when this argument
is omitted, clearing any previous training/use configuration. The build manifest
records the profile SHA-256. Large generated PPU/SPU translation units keep their
existing compilation policy, and strict FP, native result repairs and job
synchronization remain enabled.

The optional `BUZZ_PGO_MODE=GENERATE` CMake configuration uses IR instrumentation
with atomic counters. Training profiles remain private. The Linux close path
explicitly writes the profile before `_Exit`; USE/OFF builds omit that hook and
the instrumentation runtime. Training slows execution and is not FPS evidence.
The local profile covers the animated menu, player setup, studio introduction
and an active timed question. A compiler/source change requires requalification;
a profile hash alone does not establish performance or compatibility.

Two matched candidate/control pairs at 1280x720 and 100% render scale improved
uncapped mean FPS from 25.28 to 27.50 (+8.8%), CPU time per frame from 158.76 to
143.19 ms (-9.8%), and p99 frame time from 67.94 to 63.17 ms. One valid capped
pair improved mean FPS from 22.20 to 23.67 (+6.6%) and p99 from 71.14 to 66.60 ms.
An earlier capped control stalled before the measurement window and is excluded;
its logs are retained. These results remain below stable 30 FPS and do not prove
steady gameplay performance. All 512 captured current-policy jobs replayed
exactly; a live paired run checked 89,932 geometry and 17,462 animation jobs
with zero failures and no reported video/audio mismatch.
The normal Linux rebuild reproduced the benchmarked executable byte-for-byte.
A separate capped 370-second diagnostic run reached timed questions and result
screens, exited cleanly, and recorded zero native failures; its score remained
zero, so this is not evidence of a successful scored answer or clean gameplay
FPS. The local Deck rebuild profile selects the tested PGO profile with the
previous executable backed up.

## Shared retained changes (no separate opt-in switch)

These run when their enclosing backend/native path is available. Unsupported
inputs still take the exact reference fallback; diagnostic instrumentation can
also disable a fast path.

| Area | Retained implementation | Admission / fallback and validation |
|---|---|---|
| Renderer metadata | Bounded vertex-program input cache with full-byte verification; redundant fragment-constant clear removed | Mutated program bytes invalidate hits; synthetic renderer/program tests |
| Vertex planning and remapping | Active-attribute planning and SSE2/NEON remap primitives | `BUZZ_VERTEX_PLAN_ACTIVE_ONLY=0` and `BUZZ_VERTEX_REMAP_SIMD=0` disable the individual runtime routes; bounded input and original ordering tests |
| Geometry storage | Owned host SoA input/skin/clip/index/output pipeline; direct publication | Full host job must be admitted before external writes; whole-job lifted fallback; captured producer/output comparisons |
| Geometry transforms | Bounded ordinary-domain object-position path; matrix/input magnitude admission, exact RTZ/FZ and zero handling | Exceptional/unbounded operands use checked arithmetic; no approximate reciprocal substitution |
| Geometry culling | Reject an eight-triangle group before coordinate/area work when existing masks reject every active lane; skip disabled back-face work | Stable index order, tails and final-group count; mutation/rejection tests |
| Geometry codec tables | Compile-time expected index/cull tables | All guest table bytes still checked; no pointer-only cache |
| SPU dispatch | Bounded audited pure-loop fusion and a combined private history TLS object | Interrupts/observers/tracing disable fusion; `BUZZ_SPU_PURE_LOOPS_OFF=1` restores ordinary dispatch; history/step wrap tests |
| ARM integer helpers | Native NEON byte shuffle and immediate shifts/rotates | Exact instruction-level checks on ARM and x86; external-store/debug fallback retained |
| ARM floating point | Scoped FPCR/FPSR, checked ordinary arithmetic, cold exact exceptional repair; job-level FP scope | Does not enable unchecked fast-math; state/rounding tests and job corpus comparisons |
| Video leaves | Audited register-local converter/transform implementation | Only selected generated adapter; external LS/debug paths remain reference; `BUZZ_VIDEO_IDCT=0/2` disables/compares |
| Runtime compilation | Optimized PPU bridge/hot TU and SDK runtime; lifted SPU optimization separately controlled | `PORT_OPTIMIZE_PPU_HOT_PATHS` and `PORT_SPU_OPT`; large generated PPU units intentionally retain lower optimization to bound compile cost |
| Frame clock | Rational 60 Hz deadlines and bounded interruptible idle wait; actual presentation counter | 60 presentations can repeat movie frames; test unique decoded-frame progression separately |
| SDK job staging | Context reuse and declared-region clearing, sequence/wake/merge and cached options | Existing pinned SDK behavior; absent environment variables do not mean these are off |

Implementation references: [renderer](renderer.md), [native jobs](native-jobs.md),
[geometry layouts](native-geometry-data.md), [runtime defaults](runtime-defaults.md)
and [performance mechanisms and measurement rules](performance.md).

## Optional paths: status, dependencies and rollback

All optional renderer/scheduler experiments below are OFF in bare CMake unless
the generated default table says otherwise. The Android reference column below
is authoritative for which ones were actually packaged on the phone.

| Switch/family | Status and dependencies | Runtime rollback in an enabled build |
|---|---|---|
| `SPURS_NATIVE_IMAGE39_FP` (environment) | PC baseline `0`; experimental `1` selects checked native RTZ arithmetic in a build containing the Image39 adapter. `2` compares bounded arithmetic samples against an integer oracle. Android reference29 enables `1` through its Image39 NEON preset. A locked PC menu comparison found a provisional FPS/CPU-per-frame benefit; repeated gameplay performance and stable 45 FPS remain unqualified. See [Image39 modes and evidence](native-jobs.md#image-39-object-visibility-and-descriptor-requests) | Set `0` before startup; rebuild if the adapter was omitted |
| `BUZZ_GEOMETRY_CHANNEL_SETUP` (environment) | OFF: experimental [direct pure MFC argument-register writes](geometry-channel-setup.md); set `1` before startup in native job mode 1. Modes 0/2, recording, shadow replay and startup `SPU_CHHIST` retain SDK handling. DMA, atomics and waits are unchanged; complete SDK-context comparisons pass on Windows/Linux x86/ARM64 QEMU | `BUZZ_GEOMETRY_CHANNEL_SETUP=0` |
| `BUZZ_WINDOWS_HIGH_QOS` (environment, Windows only) | OFF: OS-managed policy. Set `1` to request HighQoS for this process at startup, with logged nonfatal fallback if unavailable. Repeated same-EXE tests in a locked disconnected Windows 11 session recover throughput; timer-policy-only control does not. Leaves priority, affinity and system power plan unchanged. Other Windows versions and battery/thermal behavior remain unqualified; [measurement rules](performance.md) require identical policy for reference and candidate | Unset or `0` before launch |
| `BUZZ_SPU_JOB_RETURN` | OFF: experimental [native SPURS job completion](spu-job-return.md). Handles an already completed direct driver return without non-local stack unwinding; retains existing halt for other callbacks, live callers, IRQs and diagnostics. Real-runtime OFF/ON tests pass on Windows, Linux x86 and ARM64/QEMU. Windows `-SpuJobReturn`; Android `buzzSpuJobReturn=false`, OFF in reference29. Full gameplay and Android performance remain unqualified | `BUZZ_SPU_JOB_RETURN=0` |
| `BUZZ_RENDERER_CPU_REFINEMENTS` | Reference29 ON: fragment hash/metadata refinements; content-validated caches | `BUZZ_FP_HASH_CACHE=0` disables structural-hash caching |
| `BUZZ_RENDERER_VERTEX_FETCH` | Reference29 ON: specialized conversion; independent of four-vertex streaming | `BUZZ_VERTEX_FETCH=0` |
| `BUZZ_RENDERER_TEXTURE_SNAPSHOT` | Reference29 ON: one snapshot of texture registers per decision | `BUZZ_TEXTURE_SNAPSHOT=0` |
| `BUZZ_RENDERER_DIRECT_DRAW`, `BUZZ_RENDERER_CONSTANT_RANGES` | Reference29 ON: remove redundant remap/index copies and clear only active constants | Rebuild OFF |
| `BUZZ_RENDERER_VERTEX_STREAM` | Reference29 ON: four-vertex SSE/NEON conversion, exact half/normal semantics | `BUZZ_VERTEX_STREAM=0` |
| `BUZZ_RENDERER_INDEX_FUSION` | Reference29 ON: fuse qualified u16 reference expansion/remap | `BUZZ_INDEX_FUSION=0` |
| `BUZZ_RENDERER_PACKED_FUSION` | Reference29 ON: private stamped table; requires index-fusion route; CPU saving is not a demonstrated FPS win | Rebuild OFF, or disable index fusion entirely |
| `BUZZ_VK_DESCRIPTOR_BATCH` | Reference29 ON: reuse retired immutable descriptor sets | `BUZZ_VK_DESCRIPTOR_BATCH=0` |
| `BUZZ_VK_UNIFORM_REUSE` | Reference29 ON: identical immutable constants within a batch | `BUZZ_VK_UNIFORM_REUSE=0`; `BUZZ_VK_UNIFORM_SETS=0` disables its set-level reuse subpath |
| `BUZZ_RSX_READY_CHECK` | Reference29 ON: avoid idle timeout when new FIFO work is already ready | `BUZZ_RSX_READY_CHECK=0` |
| `BUZZ_PPU_WORD_WAIT` | Reference29 ON: bounded wait/notification at reviewed busy-word polling sites, with normal retry fallback | Rebuild OFF; this does not permit skipping completion/fence semantics |
| `BUZZ_SPURS_POOL_AUTO_SPIN_US=50` | Reference29 tuning: changes automatic pool polling only on hosts with 12+ logical CPUs; tested 8-CPU phone still parks at 0 | `-1` retains SDK policy; explicit `SPURS_POOL_SPIN_US` overrides it |
| `BUZZ_SPURS_IDLE_SPIN_US` | Reference29 -1: no unconditional polling override; 0 parks, 1..1000 polls in microseconds | `SPURS_POOL_SPIN_US` and `SPURS_JTS_SPIN_US` override independently |
| `BUZZ_VK_BATCH_UPLOAD` | Startup bursts only by default on async Vulkan. Full-time batching remains experimental | `BUZZ_VK_BATCH_UPLOAD=0` disables both modes |
| `BUZZ_VK_PARALLEL_PIPELINES` | Batched Vulkan draws compile independent graphics pipelines on up to eight workers by default | `BUZZ_VK_PARALLEL_PIPELINES=0` |
| `BUZZ_VK_ASYNC_SHADER_CACHE` | Vulkan shader cache writes use one bounded worker by default, with synchronous fallback | `BUZZ_VK_ASYNC_SHADER_CACHE=0` |
| `BUZZ_VK_PIPELINE_CACHE` | Vulkan driver cache enabled by default, stored separately from shader translations | `BUZZ_VK_PIPELINE_CACHE=0` |
| `BUZZ_VK_DESCRIPTOR_WRITES` | OFF: skip unchanged bindings only on retired descriptor sets | `BUZZ_VK_DESCRIPTOR_WRITES=0` |
| `BUZZ_VK_DRAW_STATE` | OFF: exact draw-state reuse within a pass; no established package-level FPS win | `BUZZ_VK_DRAW_STATE=0` |
| `BUZZ_RENDERER_STATE_PACKETS`, `BUZZ_RSX_METHOD_FASTPATH` | OFF: batched pure register packets / compact method dispatch; retain normal FIFO stops and side effects | `BUZZ_STATE_PACKETS=0`, `BUZZ_RSX_METHOD_FASTPATH=0` |
| `BUZZ_RENDERER_PIPELINE_LOOKUP` | OFF: full-key-validated pipeline lookup with linear fallback; no demonstrated FPS win | `BUZZ_PIPELINE_LOOKUP=0` |
| `BUZZ_RENDERER_NORMAL_MULTIPLY` | OFF: needs vertex stream and round-to-nearest finite domain; otherwise division | `BUZZ_NORMAL_MULTIPLY=0` |
| `BUZZ_RENDERER_INDEX_PREPARE` | OFF: bulk reference expansion and dense packed remap; independent experiment | `BUZZ_INDEX_APPEND=0`, `BUZZ_PACKED_REMAP=0` |
| `BUZZ_GEOMETRY_INDEX_SEQUENTIAL`, `BUZZ_GEOMETRY_INDEX_BATCHED` | OFF: producer-side flag validation / packed delta decoding; do not assume cumulative wins | Rebuild OFF |
| `BUZZ_GEOMETRY_INDEX_CACHE` | OFF: experimental [content-verified decoded index cache](geometry-index-cache.md), bounded to 1024 entries in 256 four-way sets per worker. Rechecks complete source bytes and current guest codec tables; skips repeated decoding on hits. Paired locked-session PC tests show a small menu throughput gain; CPU time per frame is effectively flat. Windows `-GeometryIndexCache`, Android `buzzGeometryIndexCache=false`; OFF in reference29. Android hardware and stable 45 FPS remain unproven | `BUZZ_INDEX_CACHE=0`; `BUZZ_INDEX_CACHE_STATS=1` is diagnostic only |
| `BUZZ_GEOMETRY_HOST_COMMANDS` | OFF: experimental [host geometry packet construction/publication](geometry-host-commands.md). Preserves live ABI, local-store bytes and real ordered channel/DMA operations; replaces volatile SPU temporaries with host integer control. Windows `-GeometryHostCommands`, Android `buzzGeometryHostCommands=false`; OFF in reference29. Strict stage diagnostics retain the SPU-ABI path | `BUZZ_HOST_COMMANDS=0` |
| `BUZZ_GEOMETRY_ZERO_VERTEX_PADDING` | OFF: experimental [zero vertex alignment bytes](geometry-vertex-padding.md). Keeps logical vertices/indices and zeroes only trailing unindexed alignment bytes, avoiding padding-only fallback. Native job mode 1 only; paired strict mode retains the old policy. Original-output comparisons pass on Windows/Linux x86/ARM64 QEMU. Paired locked-session PC testing improves heavy menu FPS and CPU work per frame; stable 45 FPS, full gameplay and Android hardware remain unproven. Windows `-GeometryZeroVertexPadding`, Android `buzzGeometryZeroVertexPadding=false`; OFF in reference29 | Rebuild OFF |
| `BUZZ_GEOMETRY_CULL_COMPACT` | Windows default ON, other platforms OFF; Android reference OFF | Rebuild with the explicit platform choice |
| `BUZZ_GEOMETRY_DEFERRED_CLIP` | OFF; build30 rejected as an FPS upgrade after phone ABBA; exceptional blocks recomputed exactly | Rebuild OFF |
| `BUZZ_GEOMETRY_NATIVE_RECIPROCAL` | OFF: experimental native SIMD division for ordinary finite W. Low projection bits, quantized coordinates and thin-triangle culling can differ; an expanded live case retains six triangles versus the original seven. Extreme/zero/extended W retains the reference path. [Paired mode 2 uses reference projection](geometry-projection-audits.md) and has separate strict-output validation; this does not validate approximate mode 1. Stable 45 FPS, full gameplay and Android hardware remain unproven. Reference29 keeps it OFF | Rebuild OFF; takes precedence over deferred clip in ordinary mode 1 |
| `BUZZ_GEOMETRY_BOUNDED_SKIN` | OFF: experimental bounded palette blending and weighted transforms. Palette coefficients are checked once; ordinary inputs use native SIMD without per-operation SPU range checks, with exact fallback for other ranges. Captured output comparisons pass on x86 and ARM64/QEMU; combined PC CPU savings do not establish stable 45 FPS. Android reference29 does not enable it | Rebuild OFF |
| `BUZZ_GEOMETRY_COARSE_CLIP` | OFF: experimental interval bounds reject whole offscreen jobs and admit bounded AVX2/NEON projection for surviving jobs. Input/matrix/viewport bounds, same-sign normal W (including padded lanes) and codec admission are required. Unproven jobs retain the ordinary path. Full producer/clip comparisons pass on Windows, Linux x86 and ARM64/QEMU with original/native reciprocals. Paired locked-session PC testing found a small incremental FPS/SPURS CPU-per-frame improvement; stable 45 FPS and Android hardware gains remain unproven. Android reference29 does not enable it | Rebuild OFF |
| `BUZZ_GEOMETRY_LAZY_ATTRIBUTES` | OFF: rigid/unskinned jobs prepare positions before culling and decode/transform other attributes only when triangles survive. Weighted skinning stays in one pass. Full captured output/admission comparisons pass on Windows, Linux x86 and ARM64/QEMU; paired PC tests do not establish a meaningful heavy-scene FPS gain. Android property `buzzGeometryLazyAttributes` defaults false and is OFF in reference29 | Rebuild OFF |
| `BUZZ_IMAGE39_NATIVE_REQUEST` | OFF: experimental [EU100 descriptor-cache request driver](image39-descriptor-requests.md); needs regenerated pinned image39 source. Preserves cache/output publication and actual MFC commands, with whole-request fallback before mutation. Whole-job and captured-request checks pass on Windows, Linux x86 and ARM64/QEMU; matched PC testing does not establish a repeatable heavy-scene FPS gain. Android `buzzNativeImage39Request` defaults false and is OFF in reference29; requires `buzzNeonJobFp`. No stable 45 FPS or Android speed claim | `BUZZ_IMAGE39_REQUEST=0`; stats are diagnostic only |
| `BUZZ_IMAGE39_NATIVE_BOUNDS` | OFF: experimental [EU100 host object-visibility driver](native-jobs.md#image-39-object-visibility-and-descriptor-requests). Groups five planes into checked SSE/FMA or NEON operations, omitting dead SPU scratch and prefetches. Requires regenerated Stage F wrapper, known caller and disjoint bounded LS inputs. Captured/synthetic output checks pass on Windows/Linux x86/ARM64 QEMU; live paired and two-player question/scoring checks pass. Matched menu tests do not establish a consistent incremental FPS/CPU benefit; stable 45 FPS and Android hardware remain unqualified. Android `buzzNativeImage39Bounds=false`, OFF in reference29 | `BUZZ_IMAGE39_BOUNDS=0`; Stage F mode 2 checks live ABI/LS; mask bit 8 selects this kernel |
| `BUZZ_SPURS_POOL_LAYOUT` | OFF: separates polling/cache-line writes; no task-order change and no established FPS win | Rebuild OFF |
| `BUZZ_RSX_PARK_WAKE` | OFF: notify exact watched self-JUMP replacement; needs ordinary SPURS DMA wake path | `BUZZ_RSX_PARK_WAKE=0` |
| `BUZZ_WINDOWS_TIMER_REUSE` | OFF, Windows-only timer reuse experiment | Rebuild OFF |

Runtime switches apply only where their enclosing path is compiled. Exact
behavior and further admission checks live in the linked CMake/header sources;
[performance.md](performance.md) explains these mechanisms in detail.

## Native modes and diagnostics

The private [Steam Deck BOLT experiment](steam-deck-bolt-layout.md) is not a
build option or retained optimization. Its tested cycle-sampled layout passed
captured-job comparisons but regressed clean menu FPS by 4.33%.
The [full DMA barrier alternative](steam-deck-full-fence.md) also remains a
private experiment: ordering/output checks pass and CPU cost falls slightly,
but clean menu FPS does not improve. Production retains its full fence.
The existing `SPURS_CHAIN_WORKERS` runtime option also stays off after the
[Deck worker-reuse comparison](steam-deck-chain-workers.md): menu FPS falls
from 28.92 to 28.65 and CPU time rises slightly in same-executable tests.
The [x86 integer-helper experiment](steam-deck-spu-integer-simd.md) remains
private: complete-state checks pass, but only a small isolated-loop gain is
established. A [frozen private build](steam-deck-private-build.md) reproduces
the retained Deck reference exactly for further experiments.
The [SIMD prefix-rank experiment](steam-deck-index-prefix.md) also remains
private after fresh profiling and six clean runs show no useful FPS gain.
The [exact index-remap cache](steam-deck-index-cache.md) is also unpromoted:
complete mapping checks pass, but cache-on loses 1.12% FPS against cache-off
in six reversed runs despite a captured-stream replay speedup.
A [compact-table and SIMD-copy follow-up](steam-deck-index-cache-compact.md)
also passes correctness but yields no useful live FPS gain.

- `BUZZ_GEOMETRY_JOB` selects the complete native job; `0` restores lifted
  execution. Per-stage `BUZZ_GEOMETRY_JOB_*` controls are legacy diagnostic
  routes, not a checklist to enable the host pipeline. See [native jobs](native-jobs.md).
- Image7/36, retained geometry and Stage F modes generally use `0` for the
  reference, `1` native and `2` compare/reference-result mode. Availability is
  decided by generated source/ISA options, not the mode variable alone.
- Newly generated Image7 wrappers enable [exact SIMD video conversion](steam-deck-video-simd.md)
  for the pinned `0x86B8` (1.00) and `0x8638` (1.02, U/V registers exchanged) layouts on
  AVX2/FMA and ARM64 builds with LS debug hooks disabled.
  `BUZZ_IMAGE7_SIMD=0` retains the original native leaf; older wrappers, other
  layouts and unsupported builds keep that leaf automatically. The measured
  CPU saving does not establish stable 30+ FPS on Deck.
- Image39's checked FP option changes arithmetic helpers, not the retained
  producer's instruction flow. The default-OFF native bounds option replaces
  admitted EU100 `0x05C0` calls; its hook otherwise retains the original.
  The optional native descriptor request replaces a separate `0x3A10` path.
  Neither is a whole-image driver.
  Native whole-job animation is Image40; see [native jobs](native-jobs.md).
- Android reference29 explicitly enables Image7, Image36, Image39/40 checked FP,
  full Image41 host geometry and video IDCT generation. The native PC animation
  profile must not be assumed enabled on Android merely because both have
  `BUZZ_GEOMETRY_JOB=1`.
- Android standalone adds `SPURS_NATIVE_IMAGE39_FP=1` only with its image39 NEON
  adapter; the ARM geometry adapter adds Stage F kernels 6. The native outer
  driver adds `BUZZ_GEOMETRY_JOB=1` and layout/publish/vertex routes. Native
  completion mode 2 is added for the disc standalone profile. These are
  conditional additions from `port/runtime_defaults.cpp`, not bare Gradle defaults.
- `PORT_IMAGE7_COMPARE`, `PORT_SPU_LS_DEBUG_HOOKS`, `BUZZ_RENDERER_FETCH_PROFILE`,
  `BUZZ_RENDERER_WAIT_TRACE`, `BUZZ_PRODUCER_DEPENDENCY_TRACE`,
  `BUZZ_PPU_WORD_WAIT_TRACE`, `BUZZ_SPURS_EXECUTION_TRACE` and generated
  `PORT_VIDEO_SOURCE` / `PORT_PRODUCER_PROBE_DIR` are diagnostics. Keep them out
  of timing builds. Standalone SPU LS probes default OFF (ON in non-standalone
  developer builds); Android explicitly sets OFF.
- Job corpus capture/replay, geometry traces/snapshots, dump/compare modes,
  `BUZZ_RENDER_PERF`, `BUZZ_TRACE_TRIGGER`, `SPURS_JOB_TRACE_ALL`, `SPU_PCHIST`
  and descriptor/pipeline profiling are opt-in diagnostics, not optimizations.
  Android's `files/runtime/profile-frames` marker enables the frame CSV and
  `profile-vulkan` the Vulkan per-draw counters, each only after restart;
  remove the marker and restart to disable.
- `BUZZ_NO_FMV`, disabled audio/effects, lowered resolution and an in-game FPS
  cap change the workload or presentation policy. They are not equivalent
  performance comparisons. Driver choice is separate from code optimization.

## Reproducing and validating a profile

Use [the Android build guide](../android/README.md) for a fresh checkout and the
explicit reference property file. `CMakeCache.txt`, generated-source identities,
APK/EXE hashes and selected driver determine what was tested. `--runtime-defaults`
prints installed environment defaults on desktop; it does not enumerate every
compile-time optimization. A new source tree or faster PC kernel does not
reproduce an old executable automatically.

Run `python tools/document-optimizations.py --check` after changing build flags,
Gradle properties or embedded defaults. Refresh with the same command without
`--check`; update the hand-written status/dependency sections when behavior changes.

<!-- generated-options:start -->

## Build switches (source defaults)

Defaults below are declarations, not an existing CMake cache. Values in `${...}`
are conditional; the source link contains the admission/build condition.
A cached `ON` survives reconfiguration unless explicitly reset.

| Switch | Source default | Meaning / defining source |
|---|---|---|
| `BUZZ_STANDALONE` | `OFF` | Build for the prepared distribution layout ([source](../port/CMakeLists.txt)) |
| `BUZZ_ANDROID_SHELL_ONLY` | `OFF` | Build the Android launcher and runtime without a game workspace ([source](../port/CMakeLists.txt)) |
| `PORT_REGIONAL_STUDIO` | `OFF` | Regional PPU translations include the studio dispatcher ([source](../port/CMakeLists.txt)) |
| `BUZZ_ANDROID_SHADER_CONTEXT_CHECKS` | `OFF` | Run expensive SPIRV-Tools debug IR consistency checks ([source](../port/CMakeLists.txt)) |
| `BUZZ_EXPERIMENTAL_VULKAN` | `OFF` | Developer-only Vulkan game build; keep outside build-windows ([source](../port/CMakeLists.txt)) |
| `BUZZ_USE_INSTALLED_VULKAN_DEPS` | `OFF` | Use installed Vulkan headers and shader libraries ([source](../port/CMakeLists.txt)) |
| `PORT_ENABLE_SPU` | `ON` | Compile and register the title's lifted SPU images ([source](../port/CMakeLists.txt)) |
| `PORT_IMAGE7_COMPARE` | `OFF` | Compare Image 7 against its exact oracle on Android ([source](../port/CMakeLists.txt)) |
| `PORT_AUDIO_COMPRESSOR_NEON` | `OFF` | Scoped checked NEON arithmetic in the reviewed audio DSP leaves ([source](../port/CMakeLists.txt)) |
| `BUZZ_SPU_WRCH_FASTPATH` | `OFF` | Inline the MFC parameter channel writes in lifted SPU code (exact; no gain, invalidates lifted PGO counts) ([source](../port/CMakeLists.txt)) |
| `BUZZ_ANDROID_LIMIT_EXPORTS` | `ON` | Expose only the Android JNI/SDL entry points, not lifted code or static dependency internals ([source](../port/CMakeLists.txt)) |
| `BUZZ_ANDROID_GAME_MODULE` | `OFF` | Build libmain as the APK shell; the lifted game becomes libbuzzgame.so, built on the device ([source](../port/CMakeLists.txt)) |
| `BUZZ_ROUND_VOICES` | `ON` | Enable playback of synthetic round announcements from Classic Rounds ([source](../port/CMakeLists.txt)) |
| `PORT_SPU_LS_DEBUG_HOOKS` | `${spu_probe_default}` | Keep SPU_LS_WATCH/SPU_SMC_WATCH probes in lifted SPU images ([source](../port/CMakeLists.txt)) |
| `PORT_NATIVE_SPU_FLOAT` | `OFF` | Native RZ/FMA for the audited single-precision geometry image only ([source](../port/CMakeLists.txt)) |
| `PORT_RTZ_RESULT_GUARD` | `OFF` | Experimental result classification instead of operand exponent checks; same exact lane repair ([source](../port/CMakeLists.txt)) |
| `BUZZ_SPURS_DIRECT_INPUTS` | `${native_x86_geometry_default}` | Specialize staging for the image-41 geometry job ([source](../port/CMakeLists.txt)) |
| `BUZZ_IMAGE39_NATIVE_REQUEST` | `OFF` | Use the hash-bound native descriptor-cache request driver ([source](../port/CMakeLists.txt)) |
| `BUZZ_DISC_COMPLETION` | `${disc_completion_default}` | Enable the validated original disc completion mode ([source](../port/CMakeLists.txt)) |
| `PORT_GEOMETRY_HOST_NEON` | `OFF` | Use the native host SoA geometry pipeline on ARM64 ([source](../port/CMakeLists.txt)) |
| `PORT_ANDROID_GEOMETRY_COMPARE` | `OFF` | Check ARM64 whole geometry jobs against their retained I/O shadow (slow diagnostic) ([source](../port/CMakeLists.txt)) |
| `BUZZ_NEON_SKIN_BLOCKS` | `OFF` | Unpack eight skin records with NEON and reuse repeated matrix blends ([source](../port/CMakeLists.txt)) |
| `PORT_OPTIMIZE_PPU_HOT_PATHS` | `ON` | Optimize PPU bridge and profiled job-poll TU ([source](../port/CMakeLists.txt)) |
| `PORT_NATIVE_JOB_DEFAULTS` | `${native_job_default_candidate}` | Embed the approved native/Vulkan runtime profile in the qualified EXE ([source](../port/CMakeLists.txt)) |
| `BUZZ_DEVELOPER_COMMON_DEFAULTS` | `OFF` | Use the shared standalone defaults in the developer runner ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_INDEX_SEQUENTIAL` | `OFF` | Bulk-validated sequential geometry index decoding ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_DEFERRED_CLIP` | `OFF` | Defer exceptional geometry projection repair to one block check ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_NATIVE_RECIPROCAL` | `OFF` | Use native SIMD reciprocal division for ordinary geometry projection (relaxed intermediate values) ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_BOUNDED_SKIN` | `${native_x86_geometry_default}` | Use native bounded palette blending and weighted transforms ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_COARSE_CLIP` | `OFF` | Reject offscreen geometry jobs and admit bounded native projection ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_LAZY_ATTRIBUTES` | `OFF` | Defer rigid geometry attributes until triangles survive culling ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_INDEX_BATCHED` | `OFF` | Eight-lane packed geometry delta decoding ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_SCALAR_GATHER` | `OFF` | Use ordinary indexed loads for geometry culling ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_INDEX_CACHE` | `OFF` | Content-verified cache of decoded geometry indices ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_HOST_COMMANDS` | `OFF` | Build and publish geometry command packets with host integer control ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_ZERO_VERTEX_PADDING` | `OFF` | Zero unindexed vertex alignment bytes instead of evaluating a padding vertex ([source](../port/CMakeLists.txt)) |
| `BUZZ_NEON_INDEX_OUTPUT` | `OFF` | Store eight big-endian triangles per interleaved ARM64 write ([source](../port/CMakeLists.txt)) |
| `BUZZ_NEON_CLIP_KERNELS` | `OFF` | Use exact ARM64 clip quantization and per-job clip flags ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_MOBILE_KERNELS` | `OFF` | Use measured mobile geometry input, clip and index kernels ([source](../port/CMakeLists.txt)) |
| `BUZZ_NEON_CULL_AREA` | `OFF` | Use a proven finite range for triangle area on ARM64 ([source](../port/CMakeLists.txt)) |
| `BUZZ_GEOMETRY_CULL_COMPACT` | `${WIN32}` | Eight-lane geometry output compaction ([source](../port/CMakeLists.txt)) |
| `PORT_REGIONAL_PPU_SOURCES` | `empty` | Reviewed regional PPU translation units ([source](../port/CMakeLists.txt)) |
| `PORT_SPU_ISA` | `sse2` | Lifted x86 SPU helpers: sse2, sse41, avx2 or experimental avx512 ([source](../port/CMakeLists.txt)) |
| `PORT_SPU_INPUTS` | `empty` | Input files to scan for all embedded SPU ELF programs (semicolon-separated decrypted ELF/PRX/data paths) ([source](../port/CMakeLists.txt)) |
| `PORT_SPU_OPT` | `-O2` | Optimization level of the lifted SPU TUs ([source](../port/CMakeLists.txt)) |
| `PORT_NATIVE_JOB_PROFILE` | `eu100-vulkan-native-v1` | Identity of the reviewed disc native runtime profile ([source](../port/CMakeLists.txt)) |
| `PORT_ANIMATION_JOB_DEFAULT` | `empty` | Animation job mode override: empty inherits profile, 0 retained, 1 native, 2 compare ([source](../port/CMakeLists.txt)) |
| `BUZZ_CRI_MPV` | `0` | Default CRI MPEG picture decode: 0 original, 1 native, 2 compare ([source](../port/CMakeLists.txt)) |
| `BUZZ_AUDIO_X86_RTZ` | `OFF` | Use generated scoped checked x86 audio kernels ([source](../cmake/BuzzAudioX86Rtz.cmake)) |
| `BUZZ_DMA_DIAGNOSTICS_OPTIN` | `OFF` | Make the DMA poison logging scan opt-in ([source](../cmake/BuzzDmaDiagnostics.cmake)) |
| `BUZZ_RSX_METHOD_FASTPATH` | `OFF` | Experimental compact FIFO method dispatch loop ([source](../cmake/BuzzFifoMethods.cmake)) |
| `BUZZ_RSX_PARK_WAKE` | `OFF` | Wake RSX when DMA replaces its observed parked jump ([source](../cmake/BuzzFifoParkWake.cmake)) |
| `BUZZ_RSX_READY_CHECK` | `OFF` | Avoid sleeping when a completed FIFO drain has new work ([source](../cmake/BuzzFifoReady.cmake)) |
| `BUZZ_IMAGE39_NATIVE_BOUNDS` | `OFF` | Use the hash-bound host object-bounds driver ([source](../cmake/BuzzImage39Bounds.cmake)) |
| `BUZZ_METAL_RETIRE_TEXTURE_SOURCES` | `OFF` | Release staged RSX texture inputs without fencing Metal ([source](../cmake/BuzzMetalSourceRetirement.cmake)) |
| `BUZZ_IMAGE38_NATIVE` | `ON` | Native image 38 gather job ([source](../cmake/BuzzNativeImage38.cmake)) |
| `BUZZ_ONLINE_DEVELOPER` | `OFF` | Enable desktop online feature defaults ([source](../cmake/BuzzOnline.cmake)) |
| `BUZZ_RPCN` | `${BUZZ_ONLINE_DEVELOPER}` | RPCN accounts and friends in BuzzSetup ([source](../cmake/BuzzOnline.cmake)) |
| `BUZZ_REVIVAL` | `${BUZZ_ONLINE_DEVELOPER} "BUZZ_RPCN" OFF` | Enable the configured Buzz service in game ([source](../cmake/BuzzOnline.cmake)) |
| `BUZZ_ONLINE_CUSTOM_PACKS` | `${BUZZ_ONLINE_DEVELOPER} "BUZZ_REVIVAL" OFF` | Negotiate compatible Studio packs ([source](../cmake/BuzzOnline.cmake)) |
| `BUZZ_ONLINE_EXPERIMENTAL` | `${BUZZ_ONLINE_DEVELOPER} "BUZZ_REVIVAL" OFF` | Enable seeded sofa game plans ([source](../cmake/BuzzOnline.cmake)) |
| `BUZZ_PGO_SPU` | `ON` | Apply scoped PGO to lifted SPU sources ([source](../cmake/BuzzPgo.cmake)) |
| `BUZZ_PGO_MODE` | `OFF` | Scoped runtime/native PGO: OFF, GENERATE, USE ([source](../cmake/BuzzPgo.cmake)) |
| `BUZZ_PPU_HOT` | `OFF` | Inline PPU stores and -O2 for the profiled hot lifted PPU TUs ([source](../cmake/BuzzPpuHot.cmake)) |
| `BUZZ_PPU_HOT_OPT` | `-O2` | Optimization level of the hot lifted PPU TUs ([source](../cmake/BuzzPpuHot.cmake)) |
| `BUZZ_PPU_WORD_WAIT` | `OFF` | Experimental portable DMA notification for registered PPU busy-word waits ([source](../cmake/BuzzPpuWordWait.cmake)) |
| `BUZZ_PPU_WORD_WAIT_TRACE` | `OFF` | Diagnostic PPU wait and exact-word DMA timeline ([source](../cmake/BuzzPpuWordWait.cmake)) |
| `BUZZ_RENDERER_CONSTANT_RANGES` | `OFF` | Clear only previously active shader constants ([source](../cmake/BuzzRendererConstantRanges.cmake)) |
| `BUZZ_RENDERER_CPU_REFINEMENTS` | `OFF` | Experimental shader metadata and vertex preparation refinements ([source](../cmake/BuzzRendererCpu.cmake)) |
| `BUZZ_RENDERER_FETCH_PROFILE` | `OFF` | Diagnostic vertex-format counters ([source](../cmake/BuzzRendererCpu.cmake)) |
| `BUZZ_RENDERER_VERTEX_FETCH` | `OFF` | Specialized vertex conversion ([source](../cmake/BuzzRendererCpu.cmake)) |
| `BUZZ_RENDERER_DIRECT_DRAW` | `OFF` | Eliminate redundant array remap and triangle index copy ([source](../cmake/BuzzRendererDirectDraw.cmake)) |
| `BUZZ_RENDERER_INDEX_FUSION` | `OFF` | Fuse contiguous u16 index expansion and remapping ([source](../cmake/BuzzRendererIndex.cmake)) |
| `BUZZ_RENDERER_PACKED_FUSION` | `OFF` | Use compact private stamps for fused u16 remapping ([source](../cmake/BuzzRendererIndex.cmake)) |
| `BUZZ_RENDERER_INDEX_PREPARE` | `OFF` | Bulk index references and packed dense remapping ([source](../cmake/BuzzRendererIndexPrepare.cmake)) |
| `BUZZ_RENDERER_PIPELINE_LOOKUP` | `OFF` | Index the existing RSX pipeline key table ([source](../cmake/BuzzRendererPipelineLookup.cmake)) |
| `BUZZ_RENDERER_STATE_PACKETS` | `OFF` | Batch pure RSX register state packets ([source](../cmake/BuzzRendererStatePackets.cmake)) |
| `BUZZ_RENDERER_TEXTURE_SNAPSHOT` | `OFF` | Decode texture registers once per pipeline decision ([source](../cmake/BuzzRendererTextures.cmake)) |
| `BUZZ_RENDERER_VERTEX_STREAM` | `OFF` | Convert common vertex layouts four vertices at a time ([source](../cmake/BuzzRendererVertexStream.cmake)) |
| `BUZZ_RENDERER_NORMAL_MULTIPLY` | `OFF` | Exact finite-domain CMP normalization with multiplication ([source](../cmake/BuzzRendererVertexStream.cmake)) |
| `BUZZ_RENDERER_WAIT_TRACE` | `OFF` | Detailed RSX/FIFO/Vulkan wait timeline ([source](../cmake/BuzzRendererWait.cmake)) |
| `BUZZ_PRODUCER_DEPENDENCY_TRACE` | `OFF` | Trace DMA publications and FIFO park addresses (diagnostics only) ([source](../cmake/BuzzRendererWait.cmake)) |
| `BUZZ_SPU_ATOMIC_LOCK_TRIM` | `OFF` | Move thread-local work out of the GETLLAR lock-line critical section ([source](../cmake/BuzzSpuAtomicLock.cmake)) |
| `BUZZ_SPU_DIRECT_HOPS` | `${BUZZ_ZEN2_TUNE}` | Direct tail calls between lifted SPU job fragments ([source](../cmake/BuzzSpuDirectHops.cmake)) |
| `BUZZ_SPU_WRCH_INLINE` | `OFF` | Inline MFC parameter channel writes in lifted SPU sources ([source](../cmake/BuzzSpuDirectHops.cmake)) |
| `BUZZ_SPU_JOB_RETURN` | `OFF` | Complete admitted SPURS job-manager returns on the native driver stack ([source](../cmake/BuzzSpuJobReturn.cmake)) |
| `BUZZ_SPU_LIST_PUT_LEAN` | `OFF` | Copy DMA list PUT elements through the lean PUT path ([source](../cmake/BuzzSpuListPutLean.cmake)) |
| `BUZZ_SPU_WRCH_WRAP` | `OFF` | Link-time fast front for MFC parameter channel writes ([source](../cmake/BuzzSpuWrchWrap.cmake)) |
| `BUZZ_SPURS_EXECUTION_TRACE` | `OFF` | Diagnostic SPURS execution CPU counters and native-thread channel waits ([source](../cmake/BuzzSpursExecutionTrace.cmake)) |
| `BUZZ_SPURS_INPUT_CLEAR` | `OFF` | Skip clearing SPURS input bytes immediately overwritten by staging ([source](../cmake/BuzzSpursInputClear.cmake)) |
| `BUZZ_SPURS_POOL_LAYOUT` | `OFF` | Separate SPURS polling and bookkeeping cache lines ([source](../cmake/BuzzSpursPoolLayout.cmake)) |
| `BUZZ_SPURS_POOL_AUTO_SPIN_US` | `-1` | Automatic SPURS worker poll on 12+ logical CPUs (-1: SDK policy, 0..1000 us) ([source](../cmake/BuzzSpursPoolSpin.cmake)) |
| `BUZZ_SPURS_PUBLISH_SETTLE` | `OFF` | Let signal jobs finish publishing before PPU event-flag waits read them ([source](../cmake/BuzzSpursPublishSettle.cmake)) |
| `BUZZ_SPURS_IDLE_SPIN_US` | `-1` | Experimental SPURS idle polling in microseconds (-1: SDK policy, 0..1000: override) ([source](../cmake/BuzzSpursWaits.cmake)) |
| `BUZZ_VK_BATCH_UPLOAD` | `OFF` | Queue immutable texture uploads with draw batches ([source](../cmake/BuzzVulkanUpload.cmake)) |
| `BUZZ_VK_DESCRIPTOR_BATCH` | `OFF` | Reuse retired immutable draw descriptor sets ([source](../cmake/BuzzVulkanUpload.cmake)) |
| `BUZZ_VK_DESCRIPTOR_WRITES` | `OFF` | Skip unchanged bindings of retired draw descriptor sets ([source](../cmake/BuzzVulkanUpload.cmake)) |
| `BUZZ_VK_UNIFORM_REUSE` | `OFF` | Reuse identical immutable constants within a draw batch ([source](../cmake/BuzzVulkanUpload.cmake)) |
| `BUZZ_VK_DRAW_STATE` | `OFF` | Reuse exact draw state within one render pass ([source](../cmake/BuzzVulkanUpload.cmake)) |
| `BUZZ_WINDOWS_TIMER_REUSE` | `OFF` | Experimental reusable high-resolution syscall timer ([source](../cmake/BuzzWindowsTimer.cmake)) |
| `BUZZ_ZEN2_ARCH` | `${BUZZ_ZEN2_TUNE}` | Compile for the Steam Deck CPU (-march=znver2) ([source](../cmake/BuzzZen2Arch.cmake)) |
| `BUZZ_ZEN2_TUNE` | `OFF` | Tune Linux x86-64 runtime and native host paths for Zen 2 with -O3 ([source](../cmake/BuzzZen2Tune.cmake)) |

## Android properties

The reference column is the explicit phone comparison profile, not a claim
that every enabled experiment independently increases FPS. A bare Gradle build
uses the default column. Paths (`buzzWorkspace`, `sdlSource`) are required separately; `buzzPython` is optional.

| Gradle `-P` property | Bare default | Reference 29 | Mobile CPU candidate |
|---|---|---|---|
| `buzzGameModule` | `false` | `false` | `false` |
| `buzzNeonImage36` | `false` | `true` | `true` |
| `buzzNeonImage7` | `false` | `true` | `true` |
| `buzzCompareImage7` | `false` | `false` | `false` |
| `buzzNeonJobFp` | `false` | `true` | `true` |
| `buzzNativeImage39Request` | `false` | `false` | `true` |
| `buzzNativeImage39Bounds` | `false` | `false` | `true` |
| `buzzNeonGeometry` | `false` | `false` | `false` |
| `buzzNeonGeometryDriver` | `false` | `true` | `true` |
| `buzzNeonHostGeometry` | `false` | `true` | `true` |
| `buzzNeonVideoIdct` | `false` | `true` | `true` |
| `buzzRendererCpuRefinements` | `false` | `true` | `true` |
| `buzzBatchedTextureUploads` | `false` | `false` | `false` |
| `buzzSpecializedVertexFetch` | `false` | `true` | `true` |
| `buzzTextureSnapshot` | `false` | `true` | `true` |
| `buzzDescriptorBatch` | `false` | `true` | `true` |
| `buzzDescriptorWrites` | `false` | `false` | `true` |
| `buzzDrawState` | `false` | `false` | `true` |
| `buzzStatePackets` | `false` | `false` | `true` |
| `buzzDirectDraw` | `false` | `true` | `true` |
| `buzzConstantRanges` | `false` | `true` | `true` |
| `buzzVertexStream` | `false` | `true` | `true` |
| `buzzRsxReadyCheck` | `false` | `true` | `true` |
| `buzzRsxParkWake` | `false` | `false` | `false` |
| `buzzRsxMethodFastpath` | `false` | `false` | `true` |
| `buzzPpuWordWait` | `false` | `true` | `true` |
| `buzzPpuKernels` | `false` | `false` | `true` |
| `buzzNeonAudioDsp` | `false` | `false` | `true` |
| `buzzNeonSkinBlocks` | `false` | `false` | `true` |
| `buzzUniformReuse` | `false` | `true` | `true` |
| `buzzIndexFusion` | `false` | `true` | `true` |
| `buzzPackedIndexFusion` | `false` | `true` | `true` |
| `buzzGeometryDeferredClip` | `false` | `false` | `true` |
| `buzzGeometryLazyAttributes` | `false` | `false` | `true` |
| `buzzGeometryCoarseClip` | `false` | `false` | `true` |
| `buzzGeometryBoundedSkin` | `false` | `false` | `true` |
| `buzzGeometryIndexCache` | `false` | `false` | `true` |
| `buzzGeometryHostCommands` | `false` | `false` | `true` |
| `buzzGeometryZeroVertexPadding` | `false` | `false` | `true` |
| `buzzSpuJobReturn` | `false` | `false` | `false` |
| `buzzIndexPrepare` | `false` | `false` | `true` |
| `buzzGeometryIndexSequential` | `false` | `false` | `true` |
| `buzzGeometryIndexBatched` | `false` | `false` | `true` |
| `buzzSpursPoolLayout` | `false` | `false` | `false` |
| `buzzSpursDirectInputs` | `false` | `false` | `true` |
| `buzzNeonIndexOutput` | `false` | `false` | `true` |
| `buzzNeonClipKernels` | `false` | `false` | `true` |
| `buzzGeometryMobileKernels` | `false` | `false` | `true` |
| `buzzNeonCullArea` | `false` | `false` | `true` |
| `buzzGeometryCullCompact` | `false` | `false` | `true` |
| `buzzSpuDirectHops` | `false` | `false` | `true` |
| `buzzAnimationJob` | `` | `` | `1` |
| `buzzSpuAtomicLockTrim` | `false` | `false` | `true` |
| `buzzSpuListPutLean` | `false` | `false` | `true` |
| `buzzSpursPublishSettle` | `false` | `false` | `true` |
| `buzzNativeOptimization` | `1` | `1` | `2` |
| `buzzSpuRecords` | `false` | `false` | `true` |
| `buzzCriMpv` | `0` | `0` | `1` |
| `buzzSpursIdleSpinUs` | `-1` | `-1` | `-1` |
| `buzzSpursPoolAutoSpinUs` | `-1` | `50` | `50` |

## Embedded runtime values

From `port/runtime_defaults.inc`. Common values install in standalone builds;
the native-only section requires the qualified native profile. Explicit environment
values win, including `0`. Android adds its conditional values described above.

| Variable | Embedded value | Scope |
|---|---|---|
| `PS3_VERBOSE` | `0` | Common standalone / qualified native |
| `CULL_FLIP` | `1` | Common standalone / qualified native |
| `GCM_SECOND_V` | `1` | Common standalone / qualified native |
| `SPURS_JOB_ABI_MIN_IMAGE` | `32` | Common standalone / qualified native |
| `SPURS_JOB_ABI_STAGE_IMAGE` | `42` | Common standalone / qualified native |
| `SPURS_JOB_KERNEL_MIRROR` | `1` | Common standalone / qualified native |
| `GCM_STRICT_PARK` | `1` | Common standalone / qualified native |
| `GCM_FIFO_STOP_AT_FLIP` | `1` | Common standalone / qualified native |
| `RSX_FLIP_BOUNDARY` | `1` | Common standalone / qualified native |
| `RSX_VERTEX_CAPACITY` | `1048576` | Common standalone / qualified native |
| `RSX_DRAW_CAPACITY` | `8192` | Common standalone / qualified native |
| `RSX_TEXTURE_CAPACITY` | `256` | Common standalone / qualified native |
| `SPURS_JOB_LIST_WORKERS` | `4` | Common standalone / qualified native |
| `SPURS_JOB_LIST_IMAGE` | `41` | Common standalone / qualified native |
| `SPURS_JOB_LIST_EXTRA_IMAGES` | `40` | Common standalone / qualified native |
| `SPURS_JOB_LS_EXCHANGE` | `1` | Common standalone / qualified native |
| `SPURS_JOB_LS_PUBLISH` | `mbox` | Common standalone / qualified native |
| `RSX_PIPELINE_CAPACITY` | `1024` | Common standalone / qualified native |
| `BUZZ_COMPLETION_QUEUE` | `1` | Common standalone / qualified native |
| `RSX_TRACK_ZETA` | `1` | Common standalone / qualified native |
| `BUZZ_STAGEF` | `1` | Common standalone / qualified native |
| `SPURS_POOL_SEQUENCE` | `1` | Common standalone / qualified native |
| `SPU_INTERP_UNLIFTED` | `1` | Common standalone / qualified native |
| `PS3_USLEEP_TIMER_TAIL_US` | `150` | Common standalone / qualified native |
| `SPURS_JOB_CACHE_ENV` | `1` | Common standalone / qualified native |
| `RSX_CACHE_ENV` | `1` | Common standalone / qualified native |
| `SPURS_GUARD_POLL_ONLY` | `0` | Common standalone / qualified native |
| `SPURS_JTS_WAKE` | `1` | Common standalone / qualified native |
| `SPURS_JTS_DMA_WAKE` | `1` | Common standalone / qualified native |
| `SPURS_MERGE_READY_LISTS` | `1` | Common standalone / qualified native |
| `SPURS_NATIVE_EXTRA_FP` | `1` | Common standalone / qualified native |
| `RSX_GUEST_SAMPLERS` | `1` | Common standalone / qualified native |
| `RSX_PIXEL_WINDOW` | `1` | Common standalone / qualified native |
| `PS3RECOMP_VK_DRAW_BATCH` | `512` | Common standalone / qualified native |
| `PS3RECOMP_VK_DRAW_RING` | `1` | Common standalone / qualified native |
| `PS3RECOMP_VK_DRAW_PASSES` | `1` | Common standalone / qualified native |
| `PS3RECOMP_VK_DRAW_CLEARS` | `1` | Common standalone / qualified native |
| `PS3RECOMP_VK_DRAW_ASYNC` | `1` | Common standalone / qualified native |
| `PS3RECOMP_VK_PRESENT_MODE` | `mailbox` | Common standalone / qualified native |
| `PS3RECOMP_VK_PRESENT_READBACK` | `0` | Common standalone / qualified native |
| `PS3RECOMP_VK_TEXTURE_REUSE` | `1` | Common standalone / qualified native |
| `PS3RECOMP_ENG_TEXTURE_ROWS` | `1` | Common standalone / qualified native |
| `PS3RECOMP_ENG_VERTEX_BULK` | `1` | Common standalone / qualified native |
| `PS3RECOMP_ENG_PROGRAM_PAIR_ONCE` | `1` | Common standalone / qualified native |
| `BUZZ_NATIVE_COMPLETION` | `2` | Qualified native only |
| `BUZZ_IMAGE7` | `1` | Qualified native only |
| `BUZZ_IMAGE36` | `1` | Qualified native only |
| `BUZZ_GEOMETRY` | `1` | Qualified native only |
| `BUZZ_GEOMETRY_JOB` | `1` | Qualified native only |
| `BUZZ_ANIMATION_JOB` | `1` | Qualified native only |

<!-- generated-options:end -->
