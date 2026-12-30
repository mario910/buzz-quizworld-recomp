# Quiz TV boot experiment

This is a developer harness for the Polish Special Edition (BCES00305 1.00).
It uses the pinned PS3Recomp template with a port extension. It does not add
Quiz TV to the launcher, installer, Studio, mod API or Quiz World release profiles.

## Reproduce locally on Windows x64

Use an x64 Visual Studio developer shell with Ninja, CMake, Qt 6, Python and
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
cmake --build $prep --target QuizTvProbe BuzzPrepare
& "$prep/QuizTvProbe.exe" $elf $gen
& "$prep/BuzzPrepare.exe" --lift-multistream $elf --title-id BCES00305 --firmware $flash --out "$gen/analysis/audio"
$ext = (Resolve-Path experiments/quiztv/port.cmake).Path.Replace('\','/')
$avx = if ([System.Runtime.Intrinsics.X86.Avx2]::IsSupported -and [System.Runtime.Intrinsics.X86.Fma]::IsSupported) { 'ON' } else { 'OFF' }
cmake -S ps3recomp/templates/project -B $game -G Ninja -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl `
    "-DRECOMP_DIR=$gen/port/recompiled" "-DSPU_DIR=$gen/port/spu" `
    "-DPORT_EXTENSIONS=$ext" "-DQUIZTV_AVX2=$avx" "-DQUIZTV_NATIVE=$avx" -DQUIZTV_AUDIO=ON
cmake --build $game
& ./experiments/quiztv/smoke.ps1 -Runner "$game/MyGameRecomp.exe" -Elf $elf `
    -TestDisc $disc -DevFlash $flash -RunDirectory "$scratch/run1" -Seconds 90 -Capture `
    -BuzzerScript '15:1,20:1,25:1,30:1,35:1,40:1,45:1,50:1,55:1,60:1,65:1,70:1,75:1,80:1'
```

The test shows a muted window in the background. It stops its own process at
the time limit. Input is a four-handset virtual receiver with 120 ms pulses.
The script uses seconds and a five-bit mask per player. Red is 1 for P1 and
32 for P2. Inspect runtime.log, guest.log and captured frames. The timed test checks survival, decompression and indexed draw commands.
Inspect the image separately for missing models or incorrect lighting. Capture changes
timings. Use a fresh run directory each time.

## Play with the keyboard

Use the same invocation with a fresh run directory and -Interactive in place
of -Seconds, -Capture and -BuzzerScript. Focus the game window to play.
Escape closes the window. Keyboard input accepts the shared default bindings
for one receiver. The harness does not read or modify user input profiles.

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
the full chain ABI. Only geometry lists 34 and 39 qualify for parallel
execution. Joins and barriers stay under SDK control. The SDK submodule and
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
700–900 draws per frame, skip 30 frames and measure the next 280. FPS is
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

The AVX2 build requires Python 3. The generator promotes registers in closed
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
- Run `python -B experiments/quiztv/test_lower.py` for generator tests.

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
keep the lifted decoder. Clip sampling, skinning, clipping and output
publication still depend on generated Quiz TV code.

- Use `-Jobs 0` to skip host kernels. A separate `-DQUIZTV_JOBS=OFF` build
  also disables branch fusion.
- `-Locals 2` checks the kernel loops against their original instructions.
  It skips the whole index replacement so that scratch LS and GPRs are still
  observable. For the index decoder use
  `python -B experiments/quiztv/test_indices.py <build> <samples>` with
  clang-cl in a developer shell. Use only trusted local 256 KiB entry LS
  captures named sample-34-N.bin and sample-39-N.bin. The replay compares
  valid triangle bytes and the output descriptor, excluding scratch bytes.
- For a timed Vulkan run, add `-FrameTimes -SampleFrames` to smoke.ps1.
  The latter requests a GPU readback every three seconds. Omit it for a run
  without frame captures. Use `python -B experiments/quiztv/timing.py <runtime.log> 140-260`
  with the actual time range of interest in seconds. The helper computes
  mean FPS from all complete batch intervals and nearest-rank P95 frame time.
  Segment boundaries based on screenshots are approximate.

### Full round check

BCES00305 1.00, Polish, Windows x64 Release, Ryzen 9 7900 and RTX 4060 Ti,
Vulkan 1280x720 in a background window, four geometry workers, two scripted
virtual handsets. The first run with region verification reached the next
category at 250–0. All 312 visited regions matched on first execution.
The earlier baseline stopped making frames after the first question.

With the host index path active, a second six-question round including a
photo question reached the next category at 0–0. The sample window from
134 to 283 seconds contained 1,808 complete nonempty batch intervals.
Mean throughput was 12.14 FPS, mean interval 82.38 ms, P95 100.38 ms,
maximum 131.43 ms. The host presentation counter averaged 20.82 FPS.
Screenshots were sampled every three seconds with continuous readback off.
These runs covered different categories and verification settings. They do
not establish a speedup over the previous build. All 102 local index replay
cases matched (51 per image). No full round on another profile or platform
was tested.
