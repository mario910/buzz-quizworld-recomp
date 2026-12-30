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
$avx = if ([System.Runtime.Intrinsics.X86.Avx2]::IsSupported) { 'ON' } else { 'OFF' }
cmake -S ps3recomp/templates/project -B $game -G Ninja -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl `
    "-DRECOMP_DIR=$gen/port/recompiled" "-DSPU_DIR=$gen/port/spu" `
    "-DPORT_EXTENSIONS=$ext" "-DQUIZTV_AVX2=$avx" -DQUIZTV_AUDIO=ON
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
  -ParallelJobs requests additional list scheduling for images 34 and 39.
  Check for [job-pool] before attributing any improvement to parallelism.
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
