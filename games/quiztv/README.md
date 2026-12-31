# Quiz TV adapter

This is a developer harness for the Polish Special Edition (BCES00305 1.00).
It uses the pinned PS3Recomp template with a port extension. It does not add
Quiz TV to the launcher, installer, Studio, mod API or Quiz World release profiles.

For a side-by-side build use the [versioned desktop targets](../README.md).
The root target produces BuzzQuizTVRecomp. The direct SDK example below
retains the original MyGameRecomp name.

## Reproduce locally on Windows x64

Use an x64 Visual Studio developer shell with Ninja, CMake, Qt 6 and
clang-cl on PATH. Initialize the pinned submodules. Keep all output, disc data
and firmware outside the checkout. Use a disposable extracted disc root
containing PS3_GAME, since the VFS also creates game/ under this directory.
Use a new absolute scratch directory per build. The examples assume PowerShell 7
with $scratch, $elf, $disc and $flash set to those local absolute paths.
$flash is the dev_flash directory. Run from the repository root.

```powershell
$prep = "$scratch/preparation"
$gen = "$scratch/generated"
$game = "$scratch/game"
cmake -S preparation -B $prep -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUZZ_PREPARE_CLI_ONLY=ON
cmake --build $prep --target BuzzPrepare
& "$prep/BuzzPrepare.exe" --generate-game $elf --title-id BCES00305 --firmware $flash --port-sources port --out $gen
$ext = (Resolve-Path games/quiztv/port.cmake).Path.Replace('\','/')
$avx = if ([System.Runtime.Intrinsics.X86.Avx2]::IsSupported -and [System.Runtime.Intrinsics.X86.Fma]::IsSupported) { 'ON' } else { 'OFF' }
cmake -S ps3recomp/templates/project -B $game -G Ninja -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl `
    "-DRECOMP_DIR=$gen/port/recompiled" "-DSPU_DIR=$gen/port/spu" `
    "-DPORT_PREPARATION_EXECUTABLE=$prep/BuzzPrepare.exe" "-DPORT_EXTENSIONS=$ext" "-DQUIZTV_AVX2=$avx" "-DQUIZTV_NATIVE=$avx" -DQUIZTV_AUDIO=ON
cmake --build $game
& ./games/quiztv/smoke.ps1 -Runner "$game/MyGameRecomp.exe" -Elf $elf `
    -TestDisc $disc -DevFlash $flash -RunDirectory "$scratch/run1" -Seconds 90 -Capture `
    -BuzzerScript '15:1,20:1,25:1,30:1,35:1,40:1,45:1,50:1,55:1,60:1,65:1,70:1,75:1,80:1'
```

The test shows a muted window in the background. It stops its own process at
the time limit. The default input profile has two four-handset receivers with 250 ms pulses.
The script uses seconds and a five-bit mask per player. Red is 1 for P1 and
32 for P2. Inspect runtime.log, guest.log and captured frames. The timed test checks survival, decompression and indexed draw commands.
Inspect the image separately for missing models or incorrect lighting. Capture changes
timings. Use a fresh run directory each time.

## Desktop controls

Use the same invocation with -Interactive instead of -Seconds, -Capture
and -BuzzerScript. Reuse the same private RunDirectory for each session.
The interactive harness keeps the window in the background on startup,
uses the window thread for presentation and stays muted. Focus the window
to play. Run the executable with a configured VFS outside the smoke
harness for normal audio.

Press Escape to open or close the PC menu. Use the display tab to choose
window size, fullscreen, render scale and filtering. The controls tab
offers keyboard bindings, controller options and four or eight slots.
Local pads and physical Buzz receivers share slots with phone players.
Enable phone buzzers in the Phones tab, connect the phone to the same
trusted LAN and scan the QR code. Hosting is off by default. Anyone who
can reach the local address can attempt to join. Lock the lobby after
joining or disable hosting when finished.

Saving stores pc-settings.ini and input-settings.ini in the quiztv
subdirectory of RunDirectory. Keep phone-pairing.txt private. Quiz World
retains its own settings layout. Use a fresh directory for timed tests.
With -Vulkan -MenuTest -Seconds 20 the runner checks tab navigation,
controller bindings, phone seats, saving the HUD setting and resuming
without sending system keys. This test writes only to the new run directory.

Default keyboard bindings for the first four players follow.

| Player | BUZZ | Blue | Orange | Green | Yellow |
| --- | --- | --- | --- | --- | --- |
| 1 | Space | 1 | 2 | 3 | 4 |
| 2 | Q | W | E | R | T |
| 3 | A | S | D | F | G |
| 4 | Z | X | C | V | B |

Keyboard and scripted pulses can run together. Losing focus clears only the
keyboard source. For automated tests, -TestMailbox enables input.txt in the
run directory. Write one line with a strictly increasing decimal sequence,
a colon, a hexadecimal buzzer mask and a newline. For example, 1:21 presses
both red buttons. The mailbox is disabled by default.

## Native SPU optimizations

The AVX2/FMA build uses Quiz World single-precision SIMD helpers for EDGE
geometry (34 and 39) and animation (32, 33 and 40). Each job runs under
the SDK rounding scope with flush-to-zero and round-towards-zero. Keep
-frounding-math enabled. The native helpers repair exceptional lanes with
the integer implementation. The same five jobs use direct fragment hops
and inline DMA parameter writes.

The complete Quiz World drivers assume different DMA layouts. Captured
Quiz TV geometry descriptors had 20 and 15 inputs, versus 21 in Quiz World.
Animation jobs 32 and 40 had 3 and 5 inputs, versus 4. Quiz TV still owns
the overall job sequence, data formats, clipping and output publication.

The experiment exposes the SPURS owner to the scheduler independently of
the full chain ABI. The original parallel mode covers geometry images 34 and 39.
See the dependency trace below for additional homogeneous lists. Joins and barriers stay under SDK control. The SDK submodule and
the Quiz World build retain their existing settings.

- Use -Geometry 2 -Animation 2 to check up to 65,536 vectors per operation
  and image against integer arithmetic. A mismatch aborts the process.
- Use -Geometry 0 or -Animation 0 for reference arithmetic in that family.
  The direct hops and DMA shortcuts remain compiled in. Configure a separate
  build with -DQUIZTV_NATIVE=OFF to omit all three optimizations.
- Use -ParallelJobs:$false for serial execution without local-store exchange.
- For timing, omit -Capture and use the same scene, input script, resolution
  and build type in each run. Keep diagnostic checks out of the timing run.

### Measured apartment menu

Windows x64 Release, Ryzen 9 7900, GeForce RTX 4060 Ti, D3D12 at 1280x720,
windowed, AVX2, muted, no screenshots. The instrumented builds logged
present intervals via the existing D3D12 performance counter. Input was
`10:1,15:1,20:1,25:1,30:1`. For the first sustained menu segment with
700â€“900 draws per frame, skip 30 frames and measure the next 280. FPS is
1000 divided by mean frame time in milliseconds.

| Build | Mean draws | FPS | Mean ms | Median ms | P95 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 82b5c76e | 752.5 | 12.64 | 79.13 | 77.44 | 85.70 |
| Native arithmetic, direct hops, DMA shortcuts and four workers | 755.3 | 23.42 | 42.71 | 40.91 | 49.13 |

These are single runs of an animated menu. Scene timing varies and the
figures do not predict the frame rate of individual questions or transitions.

## Compatibility findings

- The exact ELF has 269 imports, 26,155 lifted functions, eight embedded SPU
  images and thirteen additional jobs. Only this digest permits the one
  diagnostic abort at 0x10254 after the startup call. No unresolved PPU
  branches were reported. The normal preparation pipeline remains strict.
- Inspect analysis/native-regional-ppu/mapping.json. The native matcher found
  0/22 Quiz World PPU roles here and 22/22 on a Quiz World 1.02 control.
  Matching numeric SPU IDs do not identify matching algorithms.
- The common inflater works at LR 0x4BAE2C. Video uses the two earlier queue
  callers. Reusing the Quiz World order would exchange their roles.
- SPURS_JOB_KERNEL_MIRROR stalled the initial job chain. Leave it unset.
  The probe uses the SPU stack ABI from image 32 and persistent chain workers.
  Geometry lists use up to four workers by default. Check for [job-pool]
  in runtime.log before attributing any improvement to parallelism.
- The SDK writes trophy counts in host byte order. The extension fixes guest
  serialization. The SDK still supplies placeholder trophy data.
- MultiStream uses fingerprint-checked SPU translations with interpreter
  fallback. QUIZTV_AUDIO=OFF omits these translations. QUIZTV_AVX2 requires
  CPU and OS support on the machine that runs the binary.
- EDGE jobs 34 and 39 read the lane number from kernel LS 0x1C8. At LS zero
  their relocated code occupies this address. The build adapter supplies the
  scheduler lane at the two verified reads without changing instruction bytes
  or enabling the full kernel mirror. Test both the apartment menu and the
  two-player stage. The previous failure produced only quads, no indexed draws.
- Remaining gaps include low frame rates, occasional compositing artifacts,
  repeated null taskset diagnostics and unresolved cellAudio and cellJpgEnc
  imports. Audio fidelity, physical buzzers and other platforms remain untested.

## Windows x64 gameplay check

With D3D12 and AVX2, the Polish game completed six sports questions with two
virtual handsets. The test mixed scripted pulses and key messages sent to the
game window. It covered a photo question, correct and incorrect answers, a
500-500 tie and the next category selection. The timed harness reported an
early exit because the window was closed deliberately at that point (code 0).

With native arithmetic checks and four workers enabled, a separate 202-second
run reached two-player questions and scoring. The last 40 seconds averaged
13.68 FPS (548 frames, 82.61 ms P95) with occasional frame captures. The
checks completed 23 batches of 65,536 vectors without a mismatch. This run
did not cover an entire round. The earlier full round used the serial build.

## Windows Vulkan and native compute regions

Configure a separate build directory with the flags above and add
`-DPS3RECOMP_RSX_VULKAN=ON -DPS3RECOMP_VULKAN_INCLUDE_DIR=<headers> -DCMAKE_PREFIX_PATH=<shader-prefix>`.
The headers directory contains vulkan/vulkan.h. The prefix contains glslang's
CMake configuration and SPIRV libraries. Verify that CMake reports guest
programs available. Pass `-Vulkan` to smoke.ps1 for this executable, including
with `-Interactive`. This selects the shared draw engine, guest shaders and
Quiz World batching settings. A timed Vulkan capture writes one frame.ppm
four seconds before timeout. D3D12 retains the original capture sequence.

The D3D12 adapter now applies the guest stencil comparison, reference, masks
and operations to the VP/FP draws. It uses the front-face state for both faces.
The Vulkan engine reads the RSX registers directly. Check the right edge of
the apartment, including the wall and TV stand, for an extra reflected face.

BuzzPrepare generates the AVX2 sources. The generator promotes registers in closed
regions of each lifted job and pairs independent arithmetic operations using
the Quiz World eight-lane helpers. A branch, a label or a register dependency
prevents moving the second operation across it. Channel operations, calls and
other context accesses terminate regions. LS debug probes are disabled for
these five jobs. Use a non-native build for probe debugging.

- `-Locals 1` enables these regions for families in arithmetic mode 1.
- `-Locals 0` keeps the original lifted blocks with the same arithmetic helpers.
- `-Locals 2` compares the first execution of each visited region with the
  original, checking all GPRs and all 256 KiB of local store. Keep both
  arithmetic modes at 1 for this check. It tests the transformation, not
  independent correctness of the shared four-lane FP implementation.
- Run `python -B games/quiztv/test_lower.py` for generator tests.

The Polish BCES00305 Vulkan menu check exercised 290 of the 663 generated
regions, covering 185 of the 873 static operation pairs. All 290 sampled
outputs matched. The remaining regions need gameplay coverage. The earlier build retained the original job control flow.

For Vulkan timing, use the difference between successive cumulative batch
`present` counters divided by elapsed profile time. Cross-check the `report`
counter and draws per batch present. The host window FPS counter also counts
calls without a new draw batch. In the apartment, each new batch present
corresponded to approximately 745 draws.

## Quiz TV job adapters

`QUIZTV_JOBS` is enabled by default in the native build. The generator groups
direct branches of all five programs into native C functions. Calls, indirect
transfers, interrupts and debug hooks still follow the SDK ABI. A fingerprint
of each adapted loop protects its register mapping. The generator stops if
the mapping needs review.

The adapter builds the input pointer table using each entry's low EA nibble
and 15-bit allocation size. Image 32 composes the 64-byte reference and
world matrices in guest FMA order and packs 48-byte output rows. Geometry
images 34 and 39 have an interleaved delta reconstruction kernel. The last
iteration of these loops publishes live SPU temporaries. The normal path
also uses the Quiz World host index decoder and cache for compressed
triangles, with TV's relocated codec tables and eight-triangle allocation
granularity. Plain 16-bit streams are consumed in place. Unsupported layouts
keep the lifted decoder. See the compute stages below for the remaining
dependencies on generated Quiz TV code.

- Use `-Jobs 0` to skip host kernels. A separate `-DQUIZTV_JOBS=OFF` build
  also disables branch fusion.
- `-Locals 2` checks the kernel loops against their original instructions.
  It skips the whole index replacement so that scratch LS and GPRs are still
  observable. For the index decoder use
  `python -B games/quiztv/test_indices.py <build> <samples>` with
  clang-cl in a developer shell. Use only trusted local 256 KiB entry LS
  captures named sample-34-N.bin and sample-39-N.bin. The replay compares
  valid triangle bytes and the output descriptor, excluding scratch bytes.
- For a timed Vulkan run, add `-FrameTimes -SampleFrames` to smoke.ps1.
  The latter requests a GPU readback every three seconds. Omit it for a run
  without frame captures. Use `python -B games/quiztv/timing.py <runtime.log> 140-260`
  with the actual time range of interest in seconds. The helper computes
  mean FPS from all complete batch intervals and nearest-rank P95 frame time.
  Segment boundaries based on screenshots are approximate.

### Full round check

BCES00305 1.00, Polish, Windows x64 Release, Ryzen 9 7900 and RTX 4060 Ti,
Vulkan 1280x720 in a background window, four geometry workers, two scripted
virtual handsets. The first run with region verification reached the next
category at 250â€“0. All 312 visited regions matched on first execution.
The earlier baseline stopped making frames after the first question.

With the host index path active, a second six-question round including a
photo question reached the next category at 0â€“0. The sample window from
134 to 283 seconds contained 1,808 complete nonempty batch intervals.
Mean throughput was 12.14 FPS, mean interval 82.38 ms, P95 100.38 ms,
maximum 131.43 ms. The host presentation counter averaged 20.82 FPS.
Screenshots were sampled every three seconds with continuous readback off.
These runs covered different categories and verification settings. They do
not establish a speedup over the previous build. All 102 local index replay
cases matched (51 per image). No full round on another profile or platform
was tested.

### Native compute stages and Vulkan waits

The BCES00305 generator compiles 13 groups of call-free branches with one
register load and writeback phase per invocation. These include the skinning
paths in images 34 and 39 and animation paths in 32, 33 and 40. Ignored branch
hints no longer split the long clip unpacking loops. The clipping loops at
34/5954 and 39/5DD4 pair plane comparisons with AVX2 and gather the halfword
flags in guest order with a byte shuffle and movemask. Image 39/D5B8 also
has a dedicated eight-position transform with delayed stores.

The compiler still uses the game's register layout, LS streams and branches.
This is partial native coverage. Data transfer, unsupported variants and
output publication continue through the guest program. No Quiz World clip
layout is assumed. The generated stage checks in `-Locals 2` compare up to
64 invocations per group, including PC, step count and trampoline. An early
validation run reached six groups and matched all 384 checks. The final
clip flag changes were checked separately with the loop replay.

Run `python -B games/quiztv/test_loops.py <build> <samples>` from a
clang-cl shell. Supply trusted loop-entry snapshots named
`loop-<job>-<8-digit uppercase PC>-<sample>.bin` containing 128 registers
in host layout followed by the raw 256 KiB local store. The replay compares
complete GPRs and LS after each closed loop, with the same RTZ arithmetic
on both sides. All 161 local samples matched. These tests do not cover
concurrent scheduling or prove frame-level visual equivalence.

On Windows the Vulkan smoke script enables `QUIZTV_PRESENT_THREAD=1`.
The SDK submits the draw batch asynchronously and the worker finishes the
copy and window presentation. The next present and shutdown wait for the
worker before reusing its resources. Use `-SplitPresent:$false` for the
synchronous path. Pass `--waits` to timing.py to see milliseconds per
second for complete Vulkan profile intervals. Copy and draw waits can
overlap. The fence counter is already included in submit time.

In a separate synchronous trace of the studio and player selection
(66–116 s), about 342 ms/s went to GPU fence waits. Presentation accounted
for 138 ms/s, other batch flushes for 109 ms/s and RSX reports for 72 ms/s.
Depth uploads accounted for another 17 ms/s. This trace used temporary
per-call instrumentation. Keep report and resource barriers intact.

### Split present round check

On the same Windows x64 Release setup with Vulkan, the first attempt stalled
at the round introduction. The main guest thread polled a 64-bit completion
flag at 0x34460. The producer of the missing signal remains unidentified.
A retry completed all six questions including a photo, scored 250–250 and
reached the next category. Captures were taken every three seconds.

| Interval | Batch intervals | Mean FPS | Mean ms | P95 ms | Max ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Round intro through next category, 129–284 s | 2032 | 13.11 | 76.25 | 92.67 | 117.63 |
| Questions and scoring, 147–275 s | 1666 | 13.03 | 76.76 | 93.54 | 117.63 |

The cumulative Vulkan counters gave 13.09 batch presents/s and 22.79 host
presents/s. Compared with the earlier 12.14 FPS run, mean draws per batch
fell from 707 to 638. In profiler intervals with 750–849 draws per batch,
the earlier run measured 11.11 FPS and the retry measured 11.41 FPS.
Questions and characters varied. The overall difference cannot be attributed
to the code changes alone.

The main fence wait counter fell from 260.66 to 183.02 ms/s while the copy
wait rose from 14.57 to 127.46 ms/s on the split path. Window waits were
5.04 ms/s and acquiring a swapchain image took 0.05 ms/s. The change moves
part of the waiting to the worker. These figures do not measure GPU utilization.

### Guarded chains and batched transfers

The stack-ABI command producer replaces an END in an alternating pair of
guarded lists. A walker may have already seen and consumed the appended
commands before the corresponding Run arrives. If it is idle at an unchanged
END, starting from the entry guard again can wait for a credit that was
already consumed. Coalesce that redundant Run under the chain state lock.
An overwritten END, shutdown, restart, non-guarded list or running walker
uses the SDK path. Jump-to-self waits on the stack ABI use the existing
command notification mechanism and retain its bounded timeout. Persistent
workers keep their private SPU context between submissions and release it
on thread exit. Job initialization and LS exchange still belong to the SDK.

The Vulkan path queues region snapshots and coherent texture uploads in
draw order. Each active command context owns up to 4 MiB of upload space.
A context can start a new recording only after its previous use has retired.
Oversized transfers and exhausted arenas use synchronous uploads. Pooled
textures and snapshots retain their images and views until reuse or eviction.
Barriers order new writes against previous reads. Actual destruction, guest
reports and CPU readbacks retain their completion waits.
Use `-BatchTransfers:$false` on smoke.ps1 to compare the synchronous path.

From a Windows developer shell with clang-cl and the Vulkan headers, run
`python -B games/quiztv/test_sync.py <build>` on a configured build
and compile `games/quiztv/test_uploads.c` with `/std:c17`. Run the
resulting test executable outside the source tree. The first test exercises
the generated idle-Run check with two simulated chains. The second uses
mock recording commands to test row packing, alignment, context separation
and fallback conditions without a GPU.

### Isolated Vulkan comparison

Windows x64 Release, Ryzen 9 7900 and RTX 4060 Ti, Polish BCES00305 1.00,
1280×720, four geometry workers, two scripted virtual handsets, background
window and three-second captures. Each run used a separate directory.
Four-second process samples during the rounds showed one MyGameRecomp
process. Compilation ran between measurements. Use the round introduction
through scoring for all three comparisons. The baseline timed test ended
after scoring before the next category. Both changed builds reached it.

| Build | Seconds | Intervals | FPS | Mean ms | P95 ms | Max ms | Draws/frame |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| fbda00c0 | 134–302 | 2240 | 13.34 | 74.96 | 89.90 | 108.67 | 716 |
| Guard and transfer changes | 131–277 | 1919 | 13.16 | 76.02 | 88.87 | 122.14 | 747 |
| Also retain pooled images and worker allocation | 125–271 | 2080 | 14.25 | 70.18 | 82.96 | 112.60 | 657 |

The last run scored 500–0 and averaged 14.21 FPS through the next category
(125–289 s). The host window counter during the round averaged 24.33 FPS.
Vulkan submissions per second fell from 88.39 to 53.56. Main fence waits
fell from 157.00 to 92.65 ms/s. Copy waits rose from 135.09 to 149.07 ms/s.
Upload synchronization dropped from 74.10 to 0 ms/s. These counters overlap.

Characters and questions varied. In intervals averaging 650–749 draws per
batch present the baseline and final run measured 13.26 and 14.32 FPS.
At 750–849 draws they measured 12.89 and 12.79 FPS. In the apartment
(38–46 s, about 745 draws) throughput changed from 25.98 to 26.21 FPS.
These observations do not establish an overall speedup for identical inputs.

No stall occurred in these rounds. The simulated duplicate Run was caught
in the regression test. The final run also coalesced one late Run around 333 s,
after the next category appeared. Another 15 frame markers followed before
the timed shutdown. The earlier intermittent hang was not reproduced under
controlled conditions, so its root cause remains unconfirmed.

### PPU and SPU scheduling

The Windows Vulkan runner requests that Windows honor its existing 1 ms
timer request when the background window is occluded. This uses the
process timer resolution mask only, where supported. The normal timer
request still runs if that call fails. The zero-duration PPU status poll,
10 microsecond sleeps and job 36 use their original implementations.
An experimental pause and alternate short timer settings were removed
after a slower trial. Its results cannot isolate the cost of each switch.

BCES00305 sometimes places images 34 and 39 in the same JOBLIST. The
ordinary SDK path expects one binary per list. The mixed path validates
the second binary through the same job image matcher. Every descriptor
must match one of the two exact binary and size pairs, with identical
low flag bits. Other pairs, disabled image 39 and inconsistent sizes keep
serial execution. The existing worker pool still joins the whole group
before the next dependent command. The change only applies to one list
at a time. It does not merge an extra pair of adjacent lists.

In a baseline SDK timeline (145-175 s, 374 requested flips), serial list
spans occupied 9.44 s. PPU thread 1 spent 10.64 s polling at LR 0x3C770
and 3.40 s at LR 0x3C24C. Those spans can overlap. A separate comparison
at 65-87 s showed serial list time falling from 16.34 to 13.27 ms per
requested flip. The trace recorded 2.19 s of image 34 jobs on the chain
owner before and none after. The traces covered different player selections
and also differed in diagnostic options. The SDK omits spans shorter than
its configured threshold. Full-round measurements below used tracing off.

The Quiz TV launcher enables mixed lists with parallel jobs by default.
Pass `-MixedGeometry:$false` in PowerShell to compare the serial fallback
for mixed lists. Homogeneous lists still use the worker pool.

### Mixed list round comparison

Windows x64 Release, BCES00305 1.00 Polish, Vulkan 1280x720, Ryzen 9 7900,
RTX 4060 Ti, four workers. Both background runs used the timer request,
two scripted handsets and three-second captures. Four-second process
samples showed one game instance per run. The enabled run preceded the
addition of the switch. The control used the switch to disable mixed lists.
Measure nonempty batch presents from round intro to next category.

| Mixed lists | Seconds | Intervals | FPS | Mean ms | P95 ms | Max ms | Draws/frame |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Off | 134-284 | 1569 | 10.47 | 95.52 | 117.04 | 133.23 | 678 |
| On | 125-259 | 1528 | 11.41 | 87.65 | 108.77 | 118.94 | 705 |

The apartment (38-46 s, 745 draws) measured 21.30 and 24.41 FPS.
Epochs with 650-749 draws averaged 10.52 and 11.38 FPS. At 750-849
draws the rates were 9.61 and 11.13 FPS. Characters and questions varied.
This single pair did not reproduce the earlier 14 FPS result. The enabled
run's window counter averaged 19.23 FPS including repeated frames.

Fence waits rose from 65.95 to 74.50 ms/s and copy waits from 108.52 to
118.39 ms/s. Copy wait per new frame stayed near 10.4 ms. Upload sync
remained zero. Both runs advanced to category selection without a stall.
Two idle Run requests were coalesced in the enabled run.

### Indirect SPU dispatch and Sofdec conversion

Regenerate raw jobs with the updated preparation binaries. Reconfiguring
CMake alone does not update a previous lift. A fresh BuzzPrepare generation
as above regenerates all sources. To update just the raw SPU sources in
an existing BCES00305 probe tree, run this before reconfiguring the game.

```powershell
& "$prep/BuzzPrepare.exe" --lift-spu-raw-jobs $elf --title-id BCES00305 --out "$gen/port/spu"
```

The SDK interpreter entry log exposed indirect targets missing from the
ordinary branch scan. The TV preparation path now checks the ELF digest,
the instruction at each target and the resulting function boundaries.
The extra entries cover 14 sites in image 34, 11 in image 39 and seven
each in images 32, 33 and 40. Geometry image 34 has a branch back into
the decoder beyond the last ordinary return. Its code now ends at 0xDB68.
The executable bytes at the boundary are checked during preparation.

Use `-CheckEntries` with a scripted timed run. This checks the SDK entry
diagnostic against actual gameplay, including calls to the fallback in
image 36 at 0xBF8. A separate attempt to compile that tail stalled during
startup waiting for the SPURS flag. The change was withdrawn. The cause
of that stall is unconfirmed. Keep the interpreter available.

The native AVX2 build reuses Quiz World's YUV conversion for the Sofdec
consumer at 0x8748. TV moves the shuffle tables by 0x170 and exchanges the
Y scale and offset registers. The adapter checks the coefficients, table
bytes and disjoint buffer spans before conversion. The original TV loop
performs the final iteration and handles unsupported inputs. Use
`-Video 0` for the original lift or `-Video 2` to compare against it.
The shared comparison driver's 0x8638 startup label refers to Quiz World.
In a 69-second comparison, at least 240,000 calls matched for registers,
all local store bytes, PC and trampoline. The comparison keeps the original
result. Its frame times are excluded from the performance results.

### Dispatch and video results

Windows Release x64, BCES00305 PL, Ryzen 9 7900 and RTX 4060 Ti, Vulkan
1280x720, four workers, two scripted handsets, background window and
three-second captures. Four-second process samples showed one game.
The SDK interpreter entry diagnostic was active. In the apartment at
38-46 s (745-746 draws), the old build, the new dispatch table and the
table plus video conversion reached 25.83, 38.33 and 38.87 FPS respectively.

| Round intro through next category | Seconds | Intervals | FPS | Mean ms | P95 ms | Max ms | Draws/frame |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 46 extra entries | 134-270 | 2833 | 20.84 | 47.99 | 53.92 | 69.05 | 631 |
| Entries and video | 137-295 | 3420 | 21.65 | 46.19 | 50.80 | 63.62 | 620 |

Both rounds reached scoring and the next category. Neither recorded any
geometry or animation interpreter entries. The old diagnostic run covered
the apartment and player selection only. The previous 11.41 FPS round
averaged more draws (705). In the 750-849 draw band the three runs reached
11.13, 20.16 and 20.86 FPS. These were different questions and characters.
The data does not isolate a gameplay speedup from video conversion alone.

The final round's window counter averaged 37.10 FPS including repeats.
Fence and copy waits measured 202.39 and 220.78 ms/s. The copy wait is on
the presentation path and may overlap other work. Do not sum these times.
The reported Quiz World rate was not measured with this frame counter.

Verification included 161 saved loop samples. Regenerated Quiz World SPU
job sources matched the previous EU 1.00, US 1.00 and 1.02 outputs byte
for byte (33, 33 and 27 files). No Quiz World gameplay was run for this check.

### Geometry calls, DMA and Vulkan scheduling

The native build keeps the TV job layout and links the compiled C targets of
each geometry image into its own dispatch table. Directly callable targets
are limited to that image. Overlay, interrupt, observer, missing target and
other exceptional cases use the SDK resolver. Empty call drains check the
return PC and stack depth. The driver uses the Quiz World job return frame
only for the outermost eligible transfer to the SPURS manager, preserving
the halt path, nested frames and FP restoration for other cases.

For the 20-entry and 15-entry geometry lists, staging copies the inputs
once, clears alignment tails and clears the remaining local storage before
execution. Quiz World's 21-input geometry pipeline is not layout-compatible.
TV still uses local storage and generated code for its guest control flow,
some kernels and output publication. Compiled calls and native completion
do not establish that the entire pipeline runs on host arrays.

The shared atomic lock and DMA adapters retain reservation notification,
Windows wakeups and the full transfer fallback. Use `-LeanDma:$false` for
the full DMA path. The lock trim is a build option. Configure with
`-DQUIZTV_DMA=OFF` to omit both adaptations. `-GeometryDriver:$false`
disables specialized staging, calls and native job return in the harness.
`-Locals 2` also compares admitted indirect targets with SDK lookups.

The Windows split presenter can submit the recorded batch before joining
the previous window work. Use `-EarlySubmit:$false` to restore the previous
order. The optional deferred path allocates a separate command buffer for
the window blit. A queued copy remains visible to resource destruction
until its fence is retired. The window fence protects the acquire semaphore
and command buffer on reuse. Frame capture and readback still wait for
their copy. Run `python -B games/quiztv/test_staging.py <build>`
in a developer shell to exercise the generated C with synthetic inputs.

Windows x64 Release, BCES00305 PL, Ryzen 9 7900 and RTX 4060 Ti, Vulkan
1280x720, four geometry workers, two scripted handsets, background window,
captures every three seconds. Four-second process samples showed one game.
The first run used deferred fences. The second kept ordinary fence timing
and tightened alignment clearing for malformed lists crossing the declared
region. Both submitted batches early and reached the next category.

| Fences | Intro to next category | Intervals | FPS | Mean ms | P95 ms | Max ms | Draws/frame |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Deferred | 125-259 | 3262 | 24.35 | 41.07 | 46.99 | 71.65 | 613 |
| Default | 128-270 | 3356 | 23.64 | 42.30 | 48.02 | 68.26 | 682 |

For 650-749 draws, these runs measured 23.62 and 23.83 FPS. For 750-849,
24.04 and 22.64 FPS. Questions, characters and workloads varied. The earlier
21.65 FPS result used 620 draws/frame. No individual change has an isolated
speedup estimate. The window counters included repeats (43.25 and 41.76).

Deferred fences reduced copy waits from 213.74 to 67.31 ms/s, but the
apartment (38-46 s) measured 31.55 FPS against 45.43 with ordinary waits.
The longest interval at 65-83 s was 854.32 ms against 250.73 ms. These
transitions occur before the measured rounds. Use `-DeferFences` to opt in.
The timed runs logged packed inputs, compiled calls and native completion
for both images. The separate verification run checked 310 local regions.

### Host projection and triangle compaction

The AVX2 build fuses the consecutive index and visibility calls for the
audited image 34 and 39 drivers. The original C image fingerprints pin
the call sites, register map and lookahead. The generated viewport setup
reads the TV matrices without creating a guest stack frame. The first
position precedes the end pointer by the rounded stream size plus 128
bytes of lookahead. Positions are read from the existing float4 stream.

One workspace per worker holds the decoded triangle columns and projected
X, Y, plane flags and packed XY/W. TV scales and translates after the
perspective divide. The projection preserves SPU reciprocal refinement,
rounding and quantization. Quiz World's AVX2 compactor consumes the host
columns directly. Its existing Quiz World entry still checks the original
job ABI and tables. Only surviving indices, their count and the aligned
scratch cursor are published for TV. Scratch bytes beyond the live indices
are not reconstructed.

The original calls remain available for unsupported modes, layouts and
spans. Use `-GeometryDriver:$false` to disable the driver or `-Locals 2`
to compare each admitted projection component and surviving triangle
against the generated path. The latter runs the generated path for output.
The live comparison intentionally excludes dead scratch data and volatile
registers. Run `python -B games/quiztv/test_cull.py <build> <samples>`
in a developer shell with locally captured loop snapshots for projection
entry PCs 5954 and 5DD4.

This removes the intermediate index expansion and projected vertex stores
in LS for admitted jobs. Unpacking, skinning, final packing and RSX
publication still use the TV job's local storage. There is no complete
host-only vertex path yet.

Windows x64 Release on the same BCES00305 PL setup as above, four workers,
ordinary fences, early submission, two scripted handsets. The 47-second
comparison run reached both images with no reported differences. Offline
replay matched all 102 decoder and 161 loop captures. Six projection
snapshots also matched the live index bytes, count and cursor for all
three face modes (18 cases). Six invalid lookaheads were rejected.

| Driver | Round seconds | Frames timed | FPS | Mean ms | P95 ms | Max ms | Draws/frame |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Previous | 128-270 | 3356 | 23.64 | 42.30 | 48.02 | 68.26 | 682 |
| Host projection and compaction | 125-291 | 3879 | 23.37 | 42.78 | 47.34 | 57.03 | 595 |

The second run reached the next category at 500 to 250. All 78 process
samples recorded one game PID. The 325-second log contained 112 counter
milestones of 65536 completed host calls across the workers, including
the menus. Counters are per thread and index format, shared across images.
The menu measured 44.51 FPS. The round's window counter included repeats
and read 41.53 FPS. Vulkan fence and copy waits measured 218.72 and
229.87 ms/s and can overlap. At 650-749 draws the new run gave 22.58 FPS
against 23.83 previously, at 750-849 it gave 23.35 against 22.64.
Randomized scenes and question durations differ. No consistent FPS gain
was observed.

### Frame profile and flip scheduling

On Windows Vulkan the experiment uses Quiz World's rational 60 Hz
vblank clock and high-resolution FIFO wait. A flip reached in the outer
drain consumes its pending flag immediately, just as a flip consumed
before a drain does. After submitting a guest presentation, TickFlip
can complete an executed flip without waiting for another vblank.
It cannot complete an unexecuted flip. Set `QUIZTV_EARLY_FLIP=0` for
a delayed completion trial. `QUIZTV_IDLE_US` sets the maximum idle wait
in microseconds, from 0 to 4000, default 500. Both PPU and SPU PUT
notifications can end this wait early. An idle wait measures time on
the render thread while other threads may be working.

The Vulkan harness selects bulk vertex fetch, row texture decoding and
one program-pair lookup per draw. The pool polls for 50 microseconds
before parking. PPU sleeps up to 10 microseconds use the SDK's bounded
pause loop. Longer polls use Quiz World's 150 microsecond timer tail.
The task at 006B3D00 has one profiled straight-line block at PC 204F8.
The AVX2 build promotes its registers and pairs independent arithmetic,
saves and restores MXCSR around that block and leaves the original
branch intact. Use `-Locals 2` to check the first 32 calls per thread
against the original register bank and LS. Use `-Jobs 0` for the
original block alongside the other job fallbacks.

For a timed Vulkan run, `-FrameProfile` adds render-thread epochs,
sampled draw-engine costs and the SDK's five-second PPU sleep-site
histogram to the ordinary frame timestamps. Use `-SampleFrames` to
identify scene transitions. Pass the resulting runtime.log to
`timing.py` with renderer-second ranges and `--waits`. The table
reports CPU idle, FIFO processing and presentation time per guest flip.
The Vulkan counters measure overlapping activity on multiple threads.
Do not add these to the frame time. PPU requested sleep durations are
not measured CPU time. Profiling and frame capture are off in normal play.

Windows x64 Release, Ryzen 9 7900 and RTX 4060 Ti, Vulkan 1280x720,
BCES00305 PL, two scripted handsets, background window and captures
every three seconds. A separate sampling pass used thread CPU deltas
and 5000 instruction-pointer samples per selected thread. The four
workers spent 5355 of 7752 mapped samples in job_worker, including its
idle poll. Samples outside the executable are excluded from that ratio.
The PPU histogram exposed repeated zero-duration polls at LR 000A384C
and 10 microsecond sleeps on the main and rendering paths. The zero
poll is still present. The task leaf at 204F8 accounted for 502 of
1795 mapped samples on its thread. Its first 32 comparisons matched
in the 55-second verification pass.

| Round | Seconds | Intervals | FPS | Mean ms | P95 ms | Max ms | Draws/frame |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Previous driver | 125-291 | 3879 | 23.37 | 42.78 | 47.34 | 57.03 | 595 |
| Flip, clock, RSX fetch and shorter pool poll | 121-260 | 5028 | 36.18 | 27.64 | 31.27 | 41.35 | 750 |
| Plus PUT wakeups, PPU timers and task SIMD | 127-273 | 5824 | 39.90 | 25.06 | 28.41 | 36.44 | 687 |

Both new runs reached the next category. The second showed 500 to 250.
At 650-749 draws the three runs gave 22.58, 35.32 and 40.87 FPS.
At 750-849 they gave 23.35, 37.62 and 39.50 FPS. Scenes varied, so the
runs cannot isolate the contribution of any one change. The apartment
at 38-46 seconds gave 44.51, 66.90 and 74.82 FPS respectively.

Render-thread idle / FIFO / present averaged 14.55 / 12.94 / 0.12 ms
in the first new round and 12.48 / 12.43 / 0.11 ms in the second.
Wakeups cost more frequent drain attempts, from 20.45 to 70.92 per flip.
Sampled draw-engine estimates within the final FIFO time included 2.59 ms
geometry, 2.11 ms textures, 1.65 ms pipeline and 1.48 ms backend.
The separate Vulkan profiler reported 147.97 ms/s fence subset and
203.33 ms/s copy waits. The final window rate matched the nonempty batch
rate at 39.90 FPS.

For context, a separate local Quiz World EU update build in an isolated
runtime measured 115.02 FPS on the name screen at 64-78 seconds.
An earlier two-player Quiz World render trace measured 104.45 FPS at
100-160 seconds with 3.86 ms idle, 2.81 ms FIFO and 2.89 ms present.
These are different titles, builds and scenes. The presentation work is
also split differently across threads. Neither is a matched round.

## Windows Vulkan FIFO and PPU waits

The BCES00305 extension uses the Quiz World FIFO readiness check, DMA
wake for a parked jump, compact method dispatch, state packets and CPU
draw paths. Readiness requires a previous drain to have caught up.
A blocked semaphore or jump can leave GET different from PUT. Reconfigure
with `-DQUIZTV_FIFO=OFF` to remove this group of changes.

At LR `0x000A384C` a zero-duration sleep follows a failed completion test.
After eight retries the timer reads the guest pointer at r30 + 0x1c0,
claims an unused SDK wake slot and checks the address and word again.
The wait requests a 1 ms timeout when the big-endian word differs from 4.
Scheduling can extend that interval. Stores without a wake notification
rely on timeout. The original guest reservation loop and completion work
still execute. Set `QUIZTV_PPU_WAIT=0` to leave the loop spinning.
With `-FrameProfile`, each polling thread reports cumulative waits and
timeouts on its first and every 4096th wait.

To exercise high guest addresses, slot contention, bounds and completion
without game data, use the x64 developer shell from the repository root.

```powershell
clang-cl /O2 /UNDEBUG /std:c17 games/quiztv/test_poll.c /Fo"$scratch/poll.obj" /Fe"$scratch/poll.exe"
& "$scratch/poll.exe"
```

Same Windows Vulkan setup as above. Each run reached the next category.
The timed windows use the first captured round transition and first
captured next category, with three-second screenshot resolution.

| Variant | Seconds | Intervals | FPS | P95 ms | Max ms | Idle ms | FIFO ms | Draws/flip |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Previous | 127-273 | 5824 | 39.90 | 28.41 | 36.44 | 12.48 | 12.43 | 687 |
| FIFO group, poll guard inactive | 124-257 | 5173 | 38.90 | 29.38 | 34.38 | 15.90 | 9.65 | 688 |
| FIFO and bounded poll | 121-248 | 5058 | 39.83 | 28.45 | 40.62 | 15.62 | 9.33 | 695 |
| Plus modulo vertex fallback | 124-263 | 5579 | 40.14 | 28.15 | 43.77 | 15.44 | 9.32 | 636 |

The final run scored 250 to 0. Sampled timer calls at 0x000A384C fell
from 34,556,583 across 28 five-second reports to 47,344 across 27.
The two 4096-wait reports recorded 4002 and 4013 timeouts. A separate
52-second startup probe found no matching PPU conditional stores to
state 4. No special conditional-store hook is installed.
Total sampled CPU time across threads fell from 92.86 to 87.79 ms/flip.
This overlaps across cores. Renderer idle time grew as FIFO time fell.
At 750-849 draws/flip both versions measured 39.50 FPS. Questions,
camera angles and draw counts varied, so there is no clear throughput gain.

## Windows Vulkan dependency trace

For a timed, scripted two-player smoke run add
`-Vulkan -FrameProfile -FrameTimes -SampleFrames -TraceStart 142 -TraceSeconds 8`.
The SDK emits a large synchronous text dump at the end of the trace.
Allow several seconds before shutdown. Omit both trace switches when
measuring frame pacing. Analyze the private trace with

```powershell
python -B games/quiztv/dependencies.py "$run/dependencies.trace"
python -B games/quiztv/test_dependencies.py
```

The adapter records PPU and SPU PUT kicks (101/102), the consumer's GET
and sampled PUT with its stop reason (103), DMA notifications that won a
park token (104), and all FIFO passes. The report uses complete FIFO flip
intervals. A gap is the interval between consecutive drains, including any
presentation and ticker work. It splits a caught-up gap at the first
observed PUT kick and treats a self-jump as parked until the next pass.
These are observed states. The overlaps cannot establish causation on
their own. Job spans below the SDK threshold can be absent, and a trace
with drops should be recaptured.

The original 142-150 s capture contained 321 flip intervals and no drops.
Of 24.80 ms/flip, 7.71 ms elapsed with an empty FIFO before a PUT kick,
0.10 ms after a kick and 7.76 ms parked. Main-thread cellSpursEventFlagWait
overlapped 5.01 ms of the empty gaps. Image 32 alone overlapped 2.90 ms.
The geometry pool overlapped 5.01 ms of the parked gaps.

The harness now lets homogeneous lists of images 32, 36 and 37 use
the existing four workers. It keeps adjacent-list merging and mixed
lists restricted to geometry 34/39. The pool joins each additional list
before advancing the chain. Use `-ParallelLists:$false` for the previous
geometry-only selection. The matching 142-150 s capture with this change
contained 448 intervals, 17.82 ms/flip, no drops. It showed five thread
IDs for each of images 32 and 36 (pool plus serial paths), only one
for 37. Main-thread event wait fell from 7.62 to 4.66 ms, image 32
from 2.92 to 1.32 ms, empty gaps to 4.84 ms and parks to 5.37 ms.

The SDK normally registers its DMA callback inside native-ABI JTS handling.
The Quiz TV ABI can instead register it before guest startup. The
consumer rechecks the self-jump after publishing its watch. A producer
may only signal the kick event after overwriting the watched word.
`timing.py` counts those signals per flip separately from the consumer's
own rechecks. A signal can coalesce with another kick. The previous
bounded retry remains in place.

Windows x64 Release on the same PC, BCES00305 PL, Vulkan 1280x720,
two scripted handsets, muted background window, one observed runner PID
per run. Both completed rounds scored 500 to 250 and reached the next
category. Boundaries use three-second samples as above.

| Run | Seconds | Intervals | FPS | P95 ms | Max ms | Idle ms | FIFO ms | Draws/flip |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Previous geometry pool | 124-263 | 5579 | 40.14 | 28.15 | 43.77 | 15.44 | 9.32 | 636 |
| Extra lists with dependency trace | 124-260 | 7652 | 56.27 | 20.83 | 548.45 | 10.07 | 7.55 | 670 |
| Extra lists, final defaults, music category | 121-287 | 6907 | 41.61 | 28.17 | 34.92 | 13.43 | 10.39 | 715 |

The 548 ms outlier coincided with the trace dump. At 750-849 draws/flip
the runs measured 39.50, 54.73 and 42.56 FPS. The latter two runs used
81.87 and 114.05 summed CPU ms/flip respectively. The scenes, characters
and questions varied. The gap between runs remains unexplained.

`-DmaWake` is diagnostic only. The trial averaged 109 DMA park signals
per flip at 121-200 seconds. Its music question stopped advancing despite
continued flips, with just two distinct captures from 203-308 seconds.
Exclude it from completed rounds. A different music quiz completed with
the option off. This does not isolate the cause of the stall.

## Jobs 35, 36 and 37

The AVX2 experiment promotes registers in 14, 8 and 70 regions of
these images respectively. Direct guest edges within a group share one
host function. Image 37 has whole-stage adapters at 0x0E90 and 0x4248.
Image 36 does not require floating-point instructions. The executable
digest and loop body fingerprints still gate the adapters.

The native paths build input tables, clear blocks, gather pairs of
quadwords (35) and emit records with descriptors (36). Each leaves the
final iteration to the generated code. Nonstandard addresses, alignment
or masks fall through to the original loop. For images 32 through 40
the SDK job-manager return may complete on the outer dispatcher stack
under the existing PC, link register, interrupt and context checks.

Use `-Aux 0` for the generated arithmetic and loops on 35-37, `-Aux 1`
for native execution (default), or `-Aux 2` for sampled arithmetic checks.
Branch fusion remains compiled in. `-Locals 2` with default arithmetic
checks reached regions against the original registers and local store.
Pass `-Vulkan -JobProfile -FrameTimes -SampleFrames` to a timed smoke
run to request the SDK's worker phase summaries. Use timing.py as above.
These are per-thread wall times, including preemption. Phase costs round
to milliseconds per worker report. The total uses the more precise SDK
average weighted by job count. Reports align approximately to the most
recent renderer epoch. Use long windows and avoid adding worker times
to estimate frame latency.

From the x64 developer shell, with $build pointing at the Vulkan build:

```powershell
python -B games/quiztv/test_aux.py $build
python -B tests/scripts/test-spu-job-return.py --channels-source "$build/buzz_spu_list_put.c" --image 36
```

Local Windows x64 Release validation, BCES00305 1.00 PL, Ryzen 9 7900,
RTX 4060 Ti, Vulkan 1280x720, four pool workers and two scripted handsets.
The five new copy/clear/emit loops matched 35 synthetic cases against the
generated code. An arithmetic pass checked 65,536 vectors per operation
(FM, FMA, FA, FS, FNMS) on both 35 and 37. The job-return fixture ran
34 modes with completion disabled and enabled on image 36.

| Phase comparison, seconds 66-90 | Image 35 | Image 36 | Image 37 | FPS |
| --- | ---: | ---: | ---: | ---: |
| Aux 0, prior completion, us/job | 33.97 | 11.05 | 217.33 | 50.25 |
| Aux 1, expanded completion, us/job | 21.55 | 9.55 | 150.45 | 52.09 |

These runs include job profiling. This compares two changes together and
the studio characters differed. Image 34 had about 427k jobs in the first
window and 311k in the second. The apartment at 38-46 seconds measured
76.37 and 77.38 FPS respectively, both around 745 draws per frame.

The profiled round ran from 121 to 257 seconds with 5905 intervals,
43.42 FPS, mean 23.03 ms, p95 25.97 ms, maximum 33.10 ms and 584 draws
per flip. It reached the next category at 500 to 500. The studio was
overexposed in this run. Image 34 was the largest pool workload by
summed elapsed time, approximately 2.74M jobs at 45.05 us/job, followed
by image 39 with 3.47M at 17.90 us/job.
The diagnostic round (127-269 seconds) reached the next category at
1000 to 250, with 5237 intervals, 36.89 FPS, p95 31.51 ms and maximum
39.03 ms. Locals 2 compares registers and local store and adds overhead.
Checks covered 14, 7 and 25 regions of images 35, 36 and 37 respectively
and 64 executions of stage 0x4248 without a mismatch. Stage 0x0E90 had
no confirmed live comparison. Lighting appeared normal in this run.

With job profiling and shadow comparisons off, frame profiling still on,
the round from 124 to 257 seconds measured 44.92 FPS across 5974 intervals
(mean 22.26 ms, p95 25.37 ms, maximum 31.56 ms). Vulkan present counters
gave 44.90 FPS and 648 draws per flip. The next category appeared at
500 to 0 with no obvious overexposure in sampled frames. Per flip the RSX
thread spent 11.76 ms idle, 10.33 ms processing FIFO and 0.13 ms in display,
with 81.3 waits. Idle time does not identify a specific producer or imply
that all of that time can be saved. All nine completion paths logged hits.
The apartment reached 83.01 FPS. The separate 66-90 second studio window
averaged 61.30 FPS but included a 190.60 ms interval.

The earlier 56.27 FPS round averaged 671 draws and 2.25 us per draw
in texture processing versus 3.34 us here (RSX engine counters).
Scene differences and varying per-draw costs preclude attributing the
full-round FPS difference to the new kernels.

## Native SPU byte selection and texture experiment

In AVX2 compute regions and whole stages, tv_shuffle uses PSHUFB to
zero high-bit selectors and handle word endianness. Bit 4 selects the
source byte and a second lookup provides the three special results.
The reference paths retain the SDK helper. test_loops.py checks every
adjacent pair of control bytes before replaying local loop snapshots.
The 161 saved loops matched, including image 34.

For timed Vulkan tests on an AVX2 build, -WideTextureKey opts into
a 16-lane full-span texture change detector for buffers >= 1024 bytes.
The sparse check and full check schedule are unchanged. The keys are
local to a run. From an x64 developer prompt build test_texture_key.c
with clang-cl /O2 and run it. The scalar comparison covered sizes 1 to
4096 and 4095 single-byte mutations. Reading 512 MiB in repeated blocks
of 16 KiB, 256 KiB and 4 MiB took 9-10 ms vs 12-13 ms on the SDK path.
This remained opt-in after two short gameplay tests with the original
SPU helper. Apartment texture time fell from 0.561 to 0.475 ms per frame
but overall throughput fell from 82.62 to 78.33 FPS. At 66-90 seconds
the two studio runs averaged 51.90 and 49.86 FPS with different scenes.

The branchless prototype gave 46.54 FPS in a sports round from 121 to
248 seconds (5909 intervals, 766 draws, p95 24.63 ms, max 86.85 ms,
250 to 250). It regressed on matched data. A local harness timed both
versions on 71 saved loops with at least eight static shuffle sites.
It alternated order on 101 repetitions, reset LS and registers outside
the timed calls, verified outputs and summed median timestamp-counter
deltas per snapshot. This is a microbenchmark, not a frame-time estimate.

| Image | Snapshots | Branchless vs SDK | Fast exit run 1 | Fast exit run 2 |
| --- | ---: | ---: | ---: | ---: |
| 32 | 23 | +2.45% | -1.80% | -1.48% |
| 33 | 9 | 0.00% | +1.99% | +1.44% |
| 34 | 9 | +11.83% | -0.36% | -1.93% |
| 39 | 12 | +4.76% | +1.24% | 0.00% |
| 40 | 18 | +3.30% | +3.45% | +0.67% |

Only images 32 and 34 use the new helper with an early exit for ordinary
selectors. Other images and task code keep the SDK version. These are
small local differences. Different avatars and question sets in complete
rounds prevent isolating the helper's effect on game FPS.

The final PL BCES00305 1.00 Windows x64 Release test on Ryzen 9 7900 and
RTX 4060 Ti used Vulkan 1280x720, four workers, two scripted players and
frame profiling. One game process was observed in all 150 samples.
The apartment reached 82.52 FPS and the 66-90 second studio window
53.76 FPS with a 236.42 ms outlier. The 121-263 second round scored
750 to 250, reaching the next category. Across 6366 frame intervals
it averaged 44.84 FPS (22.30 ms mean, 25.29 ms p95, 32.73 ms maximum).
Vulkan counters gave 44.82 FPS and 580 draws per flip. Renderer idle,
FIFO and display averaged 11.73, 10.41 and 0.13 ms per flip. This does
not establish a throughput gain over the earlier 44.92 FPS round.

## PPU render packets and parked RSX retries

The Windows Vulkan adapter specializes 87 straight-line regions with
458 stores in two reviewed BCES00305 PPU units. The generated C++
functions keep guest registers local and commit written registers at
the end of each region. They cover geometry job DMA descriptors from
0x36800, texture and vertex state, draw packets including 0x67C38 and
0x70690, and adjacent setup work. Compiler input hashes pin the reviewed
layout. No region crosses a label, call into the game, barrier or branch.
The rest of the PPU functions still run as lifted.

Ordered aligned stores use the SDK raw store primitive on ordinary
memory. The GCM control page, reserved lines, diagnostics, raw SPU
windows, misalignment and invalid addresses use the out-of-line path.
32-bit wake slots and 64-bit JTS notifications remain active. No PUT
is moved earlier. Use -NativePackets:$false for the original regions,
or configure with -DQUIZTV_PACKETS=OFF to exclude the adapter.

When a drain stops at a self-jump, the renderer can poll the watched
word for at most 32 microseconds of its idle budget before requesting
a wait of at most 80 microseconds. Both checks and the sleep are bounded
by the remaining timer budget, subject to OS scheduling. Each poll
tries the FIFO lock without blocking. Only the normal FIFO walker
consumes commands. The separate DMA callback remains off. Use
-ParkRetry:$false for the previous wait policy. The frame profiler logs
the first packet hit per thread and timing.py reports parked retries
and observed replacements per guest flip. A retry is not a unique jump.

Run python -B games/quiztv/test_packets.py <ppu-directory> from
the x64 Clang developer shell. The local fixture runs 32 cases per region
against the original lift, comparing registers and bytes on a synthetic
wrapping bus. It also checks control addresses, reservation bits, write
watches and wake notifications. It does not simulate concurrent DMA.

Tests used Windows x64 Release, Ryzen 9 7900 and RTX 4060 Ti, Vulkan
1280x720, four workers, PL BCES00305 1.00, two scripted players and
three-second samples. The fixture matched 2784 packet cases. The
combined run observed 66 distinct regions including 0x36800, 0x67C38
and 0x70690. The remaining regions have synthetic coverage only in that
run. The short control used the same executable with both options off
and reported no packet hits and no park retries. The apartment at
38-46 seconds measured 78.83 FPS with both off, 88.13 with both on.
At 66-90 seconds the studio measured 53.73 and 56.95 FPS respectively.

| Round | Seconds | Intervals | FPS | Median FPS (1s) | P95 ms | Max ms | Idle ms | FIFO ms | Draws/flip |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Earlier build | 121-263 | 6366 | 44.84 | 44 | 25.29 | 32.73 | 11.73 | 10.41 | 580 |
| Packets and retries | 124-269 | 6755 | 46.59 | 42 | 26.41 | 97.25 | 10.96 | 10.22 | 661 |
| Packets only | 121-261 | 6124 | 43.75 | 42 | 26.27 | 34.54 | 12.28 | 10.40 | 590 |

Both new runs reached the next category, scoring 500 to 250 and 500 to
0 respectively. Vulkan present deltas gave 46.59 and 43.73 FPS. In the
combined run the renderer saw a changed word before sleep 66.92 times
per flip across 93.20 parked checks. Drains rose from 80.72 per flip in
the packets-only run to 136.88. Four intervals exceeded 33.33 ms with
retries, one without. The combined run reached 125 FPS in one second
and had a 97.25 ms gap at 169.63 seconds. During seconds 145-235 the
two builds measured 45.82 and 43.66 FPS. Both options are enabled in
the experimental harness. They have no effect on Quiz World. The
questions, characters and workloads varied, and the measurements do
not demonstrate better sustained frame pacing.

## Geometry publication and selective DMA wake

The Windows Vulkan adapter uses the existing GCM SPU PUT hook. After
a bounded 12 us poll on a self-jump, the frame thread advertises the
address and old word, rechecks that the head is still parked, and
disarms on return from the normal event wait. Only a DMA covering
all four bytes of that address is a candidate. The existing park
check verifies that the word changed, then atomically consumes the
watch before signaling. Notifications can coalesce. A missed hint
still has the previous 80 us requested wait bound, subject to OS
scheduling. No global SPURS DMA observer is required. The diagnostic
-DmaWake option selects the older observer instead. -GcmNotify:$false
selects the previous 32 us poll without selective notifications.
The profiler reports registrations as armed, independent of successful
DMA signals or actual sleeps.

The first two runs below both logged unmapped FIFO jumps. In several
dumps the same address had already changed to zero by the time the
SDK printed it. A fast reader could see the head before the rest of
a DMA copy. To reduce that risk, the final build checks transfers
from images 34 and 39 of at least 16 bytes at word-aligned addresses.
A jump encoding whose target shares the destination page offset is
a hint to copy the body first and release-store the head last. This
changes the order only within one transfer. Original range checks,
reservation handling, callbacks and barriers remain. Configure with
-DQUIZTV_ORDERED_PUT=OFF to exclude the copy adaptation. A separate
bounded recheck retries an unmapped jump only if the word changed.
Persistent invalid targets still use SDK recovery.

Run python -B games/quiztv/test_publication.py <build> in the
Clang x64 developer prompt. It exercises the generated consumer and
producer with a mock word, including partial transfers, high guest
addresses, a busy lock, publication before registration, stale wakes
and byte-for-byte copies for both jump encodings from 16 to 16384
bytes. It does not simulate concurrent workers.

Windows Release x64, BCES00305 1.00 PL, Ryzen 9 7900, RTX 4060 Ti,
Vulkan 1280x720, four workers and two scripted handsets. The first
two runs used one binary. The earlier 46.59 FPS run was in another
session. Even the control below ran substantially faster, so that
difference cannot be attributed to this patch. Camera and question
selection varied. Round boundaries use three-second sampling.

| Variant | Seconds | FPS | Median FPS (1s) | P95 ms | Max ms | Idle ms | Draws/flip |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Selective wake | 124-254 | 62.63 | 62 | 19.10 | 140.81 | 7.89 | 721 |
| Control | 127-257 | 61.42 | 60 | 20.07 | 63.52 | 8.22 | 690 |
| Selective wake and ordered copies | 121-251 | 60.52 | 60 | 19.22 | 24.90 | 8.71 | 657 |

All three runs reached the next category, with one observed game process
per run. Intervals above 33.33 ms numbered 3, 2 and 0 respectively.
The final music round scored 250 to 250. It covered 7867 intervals
at 16.52 ms mean, with 60.49 FPS from the Vulkan present counters.
The questions window at 145-235 seconds measured 60.27 FPS. The
renderer registered 59.02 waits per flip and observed 38.23 DMA signals
per flip. Both image 34 and 39 logged ordered copies. The first two runs
each reached the SDK log limit of eight FIFO resyncs. The final run
logged none. An earlier studio window at 66-90 seconds still included
one 218.04 ms interval. The results support keeping the ordered path
for this experiment, but do not establish lower mean idle time or a
repeatable FPS gain.

## PPU stack saves and completion polling

A separate instrumented studio run (roughly seconds 73-87) mapped 560
of 1714 PPU samples to sys_timer_usleep, 147 to vm_write64 and 121 to
vm_write32. These are sample counts, not additive frame costs. The
sampler pauses threads and was not used for round timing.

With -DQUIZTV_EXTENDED_PACKETS=ON the generator covers units 001
through 003, including
0x7164C, 0x752A8, 0x76020, 0x834F0 and 0x85CF0. In those three units
it also accepts straight-line regions with at least four 64-bit stores
relative to the stack pointer. This gives 672 regions with 4750 stores.
The same VM guards and fallback apply. The packet fixture matched
21504 cases. Disable with -NativePackets:$false for comparison.

In the Windows short spin path, six reviewed usleep(10) return sites
can finish early when their aligned guest completion word matches.
The PPU still performs its own test after returning. No word is set
by the adapter. Other sleeps and registered waits retain SDK behavior.
Use -CompletionPoll to enable. Compile test_ready.c as C17
with assertions enabled to test the predicates and address checks.
Frame profiling logs cumulative counts every 65536 eligible calls
per thread. The printed LR identifies only the last call in each batch.

Use timing.py runtime.log START-STOP --waits --target-fps 90 to see
the mean excess over 11.11 ms, P99 and the count of intervals at or
below the target duration. The intervals measure nonempty batches,
not physical monitor refreshes.

The SPURS pool reported five virtual SPUs in this test, including the
reserved lane zero. Four workers already use all eligible lanes. In the
polling run, the PPU loop at 0x34460 (callers 0x3C24C and 0x3C770)
accounted for roughly 4.49 million reported sleep calls in the round.
The five-second site summaries count requested sleeps, not wall time.
Between the first and last complete polling reports inside the round
(about 122-262 seconds), 320887 of 6684672 calls saw completion early.
Even saving all 10 us on each hit would only remove about 0.40 ms per
flip from the requested delays. This excludes OS scheduling effects.
The remaining time depends on when the producer finishes, and the
RSX idle interval can overlap the same PPU wait.

Windows x64 Release on the same Ryzen 9 7900 and RTX 4060 Ti, Vulkan
1280x720, PL BCES00305 1.00, two scripted players. One game process
observed per run. Boundaries use three-second captures from the first
BUZZ transition to the next category selection.

| Variant | Seconds | FPS | Mean ms | P95 ms | P99 ms | Idle ms | FIFO ms | Draws/flip |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Previous music run | 121-251 | 60.52 | 16.52 | 19.22 | 20.69 | 8.71 | 7.63 | 657 |
| Extended and polling, sport | 121-263 | 57.95 | 17.26 | 21.03 | 25.53 | 8.31 | 8.74 | 686 |
| Extended only, music | 124-263 | 56.19 | 17.80 | 20.75 | 21.94 | 9.02 | 8.62 | 617 |

The new runs scored 500-250 and 750-0. Present counters gave 57.86
and 56.19 FPS. Neither log showed a FIFO resync. Of 8229 and 7809
intervals, 13 and 1 exceeded 33.33 ms respectively. None met 11.11 ms.
The 145-235 second windows gave 60.27, 56.04 and 55.77 FPS in table
order. At 650-749 draws per flip the three runs measured 61.74, 62.24
and 54.56 FPS. At 750-849 they measured 56.38, 53.82 and 54.18 FPS.
Questions, cameras and characters varied. Neither change demonstrated
a consistent gain. Both remain opt-in. The default packet generator
output matched both previous units byte for byte after text decoding.

## Windows host scheduling for geometry

Use -HostSchedule with -Vulkan in smoke.ps1 to set QUIZTV_HOST_SCHEDULE=1.
This opt-in experiment targets the native Windows build. The PPU still
authors the guest descriptors. The host takes over published JOBLIST
planning and work distribution for independent geometry images 34 and 39.
It can join adjacent mixed lists, stopping at a different command, an
overlap or a descriptor it cannot validate. A plan contains up to 32
ranges and 256 jobs. Other images and unsuitable groups retain SDK
handling. The SDK walker owns guards, JTS, barriers and completion jobs.

For a validated stage the producer flattens the descriptors and queues
at most one ticket per available worker. Workers use an atomic cursor
to claim jobs without returning to the shared queue per job. A ticket
can finish empty. The stage lives until all tickets have returned,
including the slowest worker. Only then can a continuation repopulate
the array. Dynamic helper lanes and borrowed lanes use SDK dispatch.

The workers keep their exclusive virtual SPU numbers. Execution retains
the SDK fingerprint check, LS setup, native and lifted compute routines
and same-thread mailbox handling. Each worker writes EDGE packets into
mapped RSX memory through the reservation-aware DMA path. Common packet
lengths have fixed-size payload copies. The self-jump word is replaced
last with release ordering, before the existing selective DMA wake.
There is no intermediate stage output queue or new asynchronous PUT.
This does not replace the entire guest renderer or SPU instruction set.

From a Windows x64 Clang developer shell run the following against the
configured build directory, replacing BUILD with its path.

    python -B games/quiztv/test_schedule.py BUILD
    python -B games/quiztv/test_publication.py BUILD

The first test covers planner bounds, mixed images, overlap, flags,
barriers, parallel claims and two concurrent chains alternating host and
fallback stages. The pool fixture uses the generated scheduler with
mock jobs and tracing disabled. The second test exercises notification
races and compares both output paths for 16-byte multiples up to 16 KiB.

### Full round under RDP

Windows x64 Release, Ryzen 9 7900, RTX 4060 Ti, Vulkan mailbox 1280x720,
four geometry workers, BCES00305 1.00 PL and two scripted buzzers.
Each muted background run used its own directory. One game process and
an active RDP session were observed at every two-second sample. There
was no disconnected or local-console control. Rounds run from the first
BUZZ transition to the next category, sampled at three-second intervals.

| Run in test order | Seconds | FPS | Mean ms | P95 ms | P99 ms | Max ms | Idle ms | FIFO ms | Draws/flip |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Previous executable | 121-260 | 52.93 | 18.89 | 25.03 | 30.01 | 66.77 | 9.42 | 9.11 | 719 |
| Host schedule on | 121-263 | 60.91 | 16.42 | 19.21 | 20.84 | 33.20 | 8.55 | 7.66 | 670 |
| Same executable, off | 124-257 | 59.45 | 16.82 | 19.51 | 20.88 | 27.38 | 8.75 | 7.88 | 705 |

Present counters gave 52.94, 60.88 and 59.47 FPS respectively. The
scheduled run reached 1000-250 and logged host publication for both
images as well as ordinary fallback copies. No run logged a FIFO resync.
Neither run on the new binary exceeded 33.33 ms during the round, and
none of the 8648 host intervals met the 11.11 ms budget. At 650-749
draws per flip the host and off runs measured 62.48 and 61.60 FPS.
At 750-849 they measured 56.08 and 58.77 FPS. Scene, questions and
characters varied. The measured 0.40 ms difference between the two runs
on one binary does not establish a repeatable speedup.

## AVX2 skinning pairs and mesh descriptor spans

On the reviewed AVX2 build use -SkinSimd and -FastDescriptors with
-Vulkan. Both switches are independent of -HostSchedule. The SIMD path
requires native geometry mode 1, jobs and local register promotion.
The descriptor path requires native PPU packets. Both are opt-in.

Six skinning stages in images 34 and 39 have alternate native bodies.
The generator pairs independent same-input SHUFB operations sharing
a control vector, and unscaled CUFLT 155 operations. Across the six
stages there are 356 static permutation pairs and 32 conversion pairs.
The AVX2 byte shuffle respects the special selector values. Weight
conversion uses the job's round-towards-zero environment and falls
back for high-bit unsigned inputs. No pair crosses a control transfer.
Other operations retain their existing native or lifted implementation.

The PPU region 0x36800_16 validates the mesh record and destination
range once for 28 fixed-width reads and 21 descriptor stores. Alignment,
VM bounds, instrumentation and the GCM control page can reject the
fast path. Each store still tests reservations and notifies SPURS.
The original load and store order is retained even for overlapping data.

From an x64 Clang developer shell use test_skin.py BUILD for the generated
stage comparisons, test_packets.py PPU for packet equivalence and
test_loops.py BUILD SAMPLES for the helper and loop fixtures. The local
tests matched 11584 synthetic comparisons across the changed spans,
21504 packet cases, 65536 selector patterns, 65536 weight input groups
and 161 captured loops. A separate 89-second -Locals 2 check verified
64 live calls of image 34 stage 0xB300 against the reference. The other
five changed stages have synthetic coverage only in that check.

Windows x64 Release, Ryzen 9 7900 and RTX 4060 Ti, Vulkan mailbox
1280x720, BCES00305 1.00 PL. Both runs used the same executable,
host scheduling, four workers, two scripted players and separate
muted background runs. All 148 samples per run showed one process
and active RDP. Round boundaries use three-second screen captures.

| Variant | Seconds | FPS | Mean ms | P95 ms | P99 ms | Max ms | Idle ms | FIFO ms | Draws/flip |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Paired skin and descriptors | 124-257 | 55.61 | 17.98 | 22.85 | 29.86 | 60.41 | 9.00 | 8.79 | 709 |
| Both off | 127-266 | 56.86 | 17.59 | 20.60 | 21.87 | 26.63 | 8.91 | 8.50 | 599 |

The first run logged the mesh fast path and paired 34/0xB300. It scored
1000-250, the control 750-250. Both reached the next category with no
logged FIFO resyncs. Vulkan present counters measured 55.57 and 56.80
FPS. The first run had 13 of 7394 intervals above 33.33 ms, all during
seconds 180-196 (41.93 FPS). The control had none of 7902. Neither run
met the 90 FPS budget for any complete interval. At 650-749 draws/flip
the runs measured 60.27 and 55.24 FPS, at 750-849 they measured 56.52
and 55.13, and at 550-649 they measured 50.93 and 55.46. The shots,
characters and questions varied. The comparison does not establish a
repeatable gain. A separate local synthetic test of packet 0x36800_16
with inline VM reads and 32 rotating destinations measured median costs
of 72.7 ns before and 40.7 ns after over six million-call batches each.
That isolated timing excludes the rest of the PPU and concurrent DMA.
