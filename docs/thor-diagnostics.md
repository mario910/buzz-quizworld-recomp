# AYN Thor investigation (2026-11-08)

Status: **the reported sustained slowdown/overheating is not fixed or
qualified**. Do not infer gameplay performance from loading-screen FPS.

Device: Android 13, QCS8550/Adreno 740, system Vulkan driver. EU 1.00,
reference29 build properties. No device security, governor, thermal threshold
or driver changes were made. Tests used an application deadline and a separate
device-local supervisor, stopping at 63 C on any watched CPU/GPU sensor.
This is a conservative diagnostic threshold, not a manufacturer safety rating.

## 2026-12-06: update 1.02 menu at the 30 FPS cap

First device runs of the 1.02 APK (BCES00647 with its update, branch
`perf/android-mobile-cpu`), default CPU policy, five red presses to the main menu,
frame CSV window 54-84 s. Every run used the ordered slot join and native completion
mode 2; no run blocked on the frame flag 0x701EB380.

| Build and driver | Menu FPS | Median / P95 ms | CPU | Max temp |
|---|---|---|---|---|
| mobile-cpu plus settle, lock trim, lean PUT; system Adreno driver | 17.9-18.0 | 39 / 105 | - | - |
| same, join and settle off at run time | 17.9 | 39 / 106 | - | - |
| same build; Turnip v26.0.0 R8 | 24.5 | 41 / 51 | - | - |
| EU 1.00 options without regional PPU, SPU records or the CRI decoder; Turnip | 29.9 | 33.3 / 37.0 | 281% | 93.5 C (61 C start) |
| unified mobile-cpu (regional PPU chunk 015, SPU records, native CRI decoder); Turnip | 30.00 | 33.3 / 37.0 | 259% | 86.8 C (61.7 C start) |
| same, plus image 41 binary reuse and the image 7 SIMD layout for 1.02; Turnip | 29.90 | 33.3 / 36.7 | 250% | 91.1 C (82 C start) |

With the system driver the first 30 s after the menu appears took about 102 ms per
frame: the renderer drain waited about 86 ms per frame off-CPU while
`gpu_busy_percentage` read 98%. Turnip brings that window to 22-24% GPU busy. The
EU app had Turnip selected since 2026-11-08; the new application ID started on the
system driver. The CRI compare mode (`buzzCriMpv=2`, 29.97 FPS) decoded 1,200
pictures with no slice errors, worst picture 72.5 dB, maximum sample difference 1,
native 1.0 ms against 7.7 ms per picture, so 1.02 now uses the native decoder like
1.00.

1.02 against US 1.00, both with the unified profile (simpleperf `cpu-clock`, 300 Hz,
20 s in the menu window; 269% against 248% process CPU in those profiled runs): the
1.02 geometry jobs already run the same native host pipeline as 1.00
(`project/skin/cull_geometry_host_*`). Two 1.00 optimizations were keyed to 1.00
addresses and accounted for almost all of the gap:

- **Job binary reuse (image 41).** `run_spurs_job_context` was 11.7% of one core
  against 3.1%: 70% of it copying the 58 KB geometry binary into the local store for
  every job. On 1.00 the native driver vouches that the binary below 0xE400 stays
  intact (`spurs_job_binary_clean_below`), so the next job on that lane copies only
  the top. The 1.02 binary ends 0x180 lower (0xE500 against 0xE680) and so do its
  globals (constant stores 0xE3F0-0xE420 against 0xE570-0xE5A0); the 1.02 native
  path now vouches for 0xE280. `SPURS_JOB_BINARY_REUSE_CHECK=1` compared about
  2 million reused image-41 prefixes in the menu: 0 mismatches. After the change the
  three geometry lanes are within 1.3 points of US.
- **Image 7 SIMD conversion.** 1.02 ran `buzz_image7_8638_native` at 8.2% against
  1.7% for the SIMD path on US. The 1.02 leaf (0x8638) has the same live-in and
  loop-carried registers, increments, exit test, shuffle tables and 16 stores as
  the 1.00 leaf (0x86B8), but keeps the U coefficients in r105 and V in r104.
  Symbolic evaluation of both lifts gives identical stored expressions with r104 and
  r105 exchanged (and different ones without), so the admission now accepts that
  order for the 0x8638 layout. The NEON bulk test passes for both layouts on the
  Thor against each lift's exact oracle (64 full states, 183 rejections each), and
  in-game compare mode (`buzzCompareImage7=true`, `SPU_DIRECT_HOPS=0`, because a
  direct-hop reference runs past the loop exit) compared 240,000 calls, all through
  the SIMD path, with 0 mismatches.

The measured run after both changes started at 82 C (back-to-back runs), so its
peak temperature does not compare with the 61.7 C start above.

Measured over the same task-snapshot window (45-85 s), that run used 245.3% against
244.2% for US 1.00. Window placement moves both by several points (US runs range
241.8-252.0% across windows and runs), so the totals no longer separate the
versions. The audio threads did not cost more either: in the profiles, 1.02 audio,
ATRAC and mixer samples were at or below US. One audio leaf still differed:

- **Mixer loop at EU 0x4F24.** The 1.02 lift breaks this loop into 0x4F6C and
  0x4FF0, with the back-edge in 0x4FF0; the EU lift keeps the back-edge inside
  0x4F24. The native 1.02 leaf therefore covered only the first half of the body,
  and every trip left it through the trampoline into the lifted second half
  (0.49% native plus 0.40% lifted samples, against 0.39% on US). `--update-102`
  now joins the two functions before localizing the leaf, with exits 0x4F34 and
  0x5058 (EU 0x4EEC and 0x5010). `tests/scripts/test-audio-mixer-join.sh` compares
  the original split pieces, chained through their own trampoline, with the joined
  lift and the native leaf on 4,000 complete states (both exits taken) for the
  default, `--arm64-local` and `--x86-rtz` kernels; a deliberately broken join
  fails it. EU/US generator output is byte-identical. In the profiled run that
  followed (u102h, 29.93 FPS) the leaf took 0.37% and 0x4FF0 no longer appeared.
  That run measured 239.0% (45-85 s) against 248.4% for the profiled US run, but its
  little cores ran at 2.02 GHz against 1.31 GHz from a cool start (75.6 C peak), so
  most of that difference is run conditions; the leaf itself saved about 0.5% of
  samples, roughly 1.3 points of one core. A remaining split in the PCM conversion
  (0x8414/0x8488) takes two hops per trip on EU too (0x83EC/0x8400/0x8460) and
  costs about 0.1% on both.

## 2026-12-06: US 1.00 menu at the 30 FPS cap

First device run of the US 1.00 APK (BCUS98209, `org.buzzrecomp.game.us100`,
Turnip copied from the EU app, five presses, window 54-84 s): unified mobile-cpu
profile with regional PPU chunk 014 and the native CRI decoder (about 1.0 ms per
picture, no blocks). 29.87 FPS, median 33.3 ms, p95 36.2 ms, 244% CPU, maximum
81.2 C from a 44 C start. US and EU 1.00 share their SPU images, so the SPU
generators serve both.

## 2026-12-03: EU 1.00 menu at the 30 FPS cap

Branch `perf/android-mobile-cpu` at 092d225 plus the changes below, EU 1.00,
system Adreno driver, 30 FPS presentation cap, `perf/android-menu.sh` main-menu
window (30 s, ten seconds after the menu appears). The device supervisor only
recorded temperatures (no stop threshold); the screen stayed on over USB.
One run per build; repeated runs of the same build differed by about 0.3 FPS.
A simpleperf `cpu-clock` profile ran for 20 s inside each window.

| Build | Change | Menu FPS | Median / p95 ms | Max C |
|---|---|---:|---:|---:|
| mobile-cpu | branch profile | 19.1, 20.5 | 49.8 / 70.0 | 82 |
| + renderer bundle | state packets, descriptor writes, draw state, FIFO fast path, index prepare, host commands, zero padding | 22.8, 23.1 | 41.6 / 56.3 | 88 |
| v2 | drain-loop TLS caching, direct SPU hops | 23.0 | 42.4 / 54.0 | 88 |
| v3 | native image 40 animation pipeline | 24.9 | 36.8 / 55.9 | 96 |
| v4 | image 39 native bounds and requests | 26.2 | 35.6 / 54.8 | 85 |
| v6 | GETLLAR lock trim (neutral, kept) | 26.3 | 35.3 / 52.3 | 83 |
| v8 | NEON audio kernels actually compiled; prime core in the policy | 28.2 | 34.0 / 47.9 | 88 |
| v9 | policy waits for the full core set | **30.0** | 33.3 / 38.7 | 95 |
| v11 | v9 without the prime core (CPUs 3–6, three workers) | **30.0** | 33.2 / 36.9 | 89 |
| v12 | lean DMA list PUT elements | **29.9** | 33.3 / 37.3 | 89 |
| v13 | native MPEG-1 picture decoder for the studio monitors | **29.9** | 33.3 / 36.0 | 88 |
| v16 | v13 corrected (real command fetch) + boot hang fixes | **30.0** | 33.3 / 36.4 | 84 |
| v17 | non-generated native sources at -O2 (`buzzNativeOptimization=2`) | **29.9** | 33.3 / 36.6 | 86 |
| v20 | v17 + NEON radix and record kernels (`buzzSpuRecords`, not kept in the profile) | **30.0** | 33.3 / 37.1 | 82 |
| v21 | v17 + lane-wise NEON gathers and masked loads (not kept) | **30.0** | 33.3 / 36.7 | 82 |

Findings behind the last rows:

- The frame waits on SPU job lists (timeline: the main PPU blocks ~28 ms per
  46 ms frame in `event_flag_wait@0024F27C`). GPU busy averaged 27%.
- `port/CMakeLists.txt` replaced every SPU source's definitions and options
  after the audio block had appended `BUZZ_AUDIO_COMPRESSOR_NEON=1` and
  `-frounding-math`, so the checked NEON audio kernels never compiled on Android
  and the adapters ran the generic float helpers. Re-applied after that block;
  the audio SPU thread fell from about 50% to 34% of a core.
- The CPU policy accepted the subset the foreground cpuset allowed just after
  focus (0x38 or 0x58) for the whole session, so ordinary launches used three
  fast cores. It now waits up to 2 s for the full mask. With the prime core
  (v9) the work spread over CPUs 3–7; the prime core throttled to about
  2.0–2.3 GHz and the SoC stayed at 92–95 C.
- Without the prime core (v11, CPUs 3–6 and three workers) the menu still
  held 30 FPS with less process CPU (263–272% of one core against 278%).
  From comparable starting temperatures (62–67 C) the 30 s window averaged
  81.9 C against 89.4–89.8 C with the prime core, so the policy keeps
  excluding it. Starting temperature dominates these readings: compare only
  runs that start alike, and profile in separate runs (simpleperf adds load).
- DMA list PUT elements now take the lean single-PUT path (same conditions,
  coherence handling, hooks and observer; diagnostics still use the full
  path). The CRI MPEG decoder writes every macroblock row with a PUTL (LS
  0x17F58): that function fell from 21.1% to 15.6% of the decoder's time and
  process CPU from 272% to 266%. The studio monitors' video was captured
  afterwards and shows no artifacts. Most of what remains there is the copy
  itself and the per-PUT waiter notification (`spurs_command_dma_written`,
  whose fence the PPU word wait depends on).
- The studio monitors' MPEG-1 video is now decoded natively (v13,
  `port/native_cri_mpv.h`, written from ISO/IEC 11172-2 with an IEEE 1180
  integer IDCT). The generated wrapper takes the CRI task's picture command at
  LS 0x36D0, claims slices through the same lock-line counter and writes the
  frame directly; anything it does not recognise runs the lifted decoder.
  Compare mode (`BUZZ_CRI_MPV=2`) decoded 1,200 in-game pictures beside the
  original: no slice errors, worst picture 72.3 dB PSNR, no sample off by
  more than one level (IDCT rounding). A picture took 1.25 ms natively against
  8.5 ms for the lifted decoder. Process CPU at the cap fell from about
  263–266% to 253% of one core (v16; the 234% first measured for v13 was
  taken while the repeated-transfer detector described below was
  throttling the task).
  The native path must still issue the original's first DMA (the 80-byte
  command GET into LS 0x29A80) through the MFC. Without it the task's only
  transfers were its identical context GET/PUT, so the runtime's repeated-
  transfer detector throttled the task and after 30 s halted it, and the game
  hung on the task's event flag when a round started. In a single-player
  round ("Wyzwanie nad krawędzią", seconds 10–60) both decoders hold 30 FPS:
  213% of one core native against 217% with the lifted decoder (p95 36.6 vs
  34.8 ms; the round shows little monitor video).
- Boot hang (guest stops after about 20–40 flips, roughly one Android launch
  in six to ten): a race in the game's job-list manager, not in the runtime.
  Each of the 12 job chains signals a lap twice, first its bit in the frame
  flag (0x701EB380, consumed by the waiter loop at 0x267F00, which drops a
  bit no slot waits for) and then bit 0 of its own flag (slot + 0x600). The
  dependency setup (0x269828, under the manager mutex) treats a producer that
  is still in flight with no pending slot bit as unfinished and registers the
  consumer on the frame bit. The slot join (0x269C08) consumed the slot bit
  before taking that mutex and only then cleared the in-flight bytes, so a
  join preempted in between let a consumer register on a bit that had
  already been dropped: chain 5 waited for 9 while 9 and 11 waited for 5.
  There are two such windows. The slot join (0x269C08) consumed the slot bit
  before taking the manager mutex; the generated completion adapter now
  joins in order for EU 1.00 (`port/native_join.h`: wait for the slot bit
  without consuming it, take the mutex, then consume, retire and clear in one
  critical section; `BUZZ_JOIN_ORDERED=0` restores the original). And the
  signal job itself publishes the frame bit about 15 us before the slot bit:
  on a PS3 the PPU waiter is woken by an SPU event long after both, here it
  polls guest memory and wakes on the first. `buzzSpursPublishSettle`
  (`cmake/BuzzSpursPublishSettle.cmake`) counts signal jobs in flight and
  makes EventFlagWait, TryWait and the native busy probe re-read the flag
  once any in-flight signal job has finished. The join fix alone still hung
  once in 17 boots. Found with zero-cost counters in the 3 s SPURS dump;
  per-event tracing hid the race.
- Debug APKs compiled every source without its own -O flag at -O1: the
  runtime, port adapters and the native geometry/animation kernels that run
  on the list workers (37% of all samples). `buzzNativeOptimization=2` raises
  them to -O2: process CPU 253% -> 243% of one core at the same FPS; the
  30 s window temperature did not move measurably (76.5 vs 77.0 C from the
  same start). -O3 was no better (254%) and larger.
- Chain 0 jobs: the reviewed radix and record kernels of images 2b4b and
  6874 (`generate-spu-records.py`, x86 only until now) gained a NEON backend
  and the `buzzSpuRecords` option; the region test passes on the Thor
  (`tests/test-native-spu-records.py --android`). No measurable gain: job
  6874, the costliest lifted chain job, stayed at 1.3% of all samples (632
  vs 602) and process CPU read 250% (v17: 243%). About 80% of that job's
  time is runtime overhead (libc copies, dynamic TLS, LS accessors, DMA
  submission), not its own arithmetic, so the option stays off.
- Runtime overhead after v17 is flat. Of all samples: libc copies about 8%
  (pool lanes 3.5, RSX 1.3, chain walkers 1.5: job image/input staging and
  DMA), dynamic TLS 3% spread over dozens of call sites (the largest
  0.19%), guest-memory accessors about 3% in the PPU threads. The AVX2
  emulation in `geometry_neon_vectors.h` is real geometry work; rewriting
  its gathers and masked loads to fill lanes directly (no stack round
  trip) left their inclusive cost unchanged (2.23% vs 2.33%, v21): the
  scattered loads themselves dominate. Not kept; the gather cases were
  added to `tests/geometry-neon-vectors-test.cpp`.
- Audio mixer (SPU image 1), v22: `generate-audio-compressor.py --arm64-local`
  localizes the mixer and compressor entries for ARM64 (registers in locals,
  checked NEON arithmetic under an FPCR RZ+FZ scope) and runs the FFT
  butterfly loop at 0x5048 natively (`port/native_audio_butterfly.h`).
  Thor microbenchmarks: 5048 2.75×, 53DC 2.46×, 47B4 3.18×, 8400 15.8×,
  A504 3.64×, 2FCD8 3.06×. In the game: 30 FPS, 246.6% CPU (v17: 243–250%),
  audio thread samples −7%, lifted image 1 time halved. Compare, measure and
  profile runs were all clean. v24 rebuilt this scope after the v23
  rejection: 29.97 FPS, p95 37.2 ms, 248.7% CPU, 83.2 °C; compare mode 416
  PASS, 0 MISMATCH; no FIFO resync or freeze in three runs.
- Image 7 bulk conversion on ARM64, v25: the exact AVX2 YUV→RGBA path
  (`native_image7_simd.h`) now has a NEON backend with the same admission
  (pinned coefficient registers, shuffle tables, spans) and the same FMA
  order. Thor tests (`tests/scripts/test-image7-neon.sh`): all 16,777,216
  YUV triples against the integer SPU oracle, full synthetic states against
  the lifted oracle, every guarded byte rejected without mutation. In the
  game: 29.9 FPS, p95 35.1 ms, 243.8% CPU (v24: 248.7%), spu workload thread
  19.9% → 16.8% of samples; image-7 compare mode had no mismatches.
- Ranked index remap on ARM64, v26: `renderer_index_packed_fusion.h` gets
  NEON versions of the byte-swap/min-max and sparse-rank helpers, so the
  branch-free rank path (sorted unique vertices) replaces the first-use loop
  that mispredicts on every new vertex. `BUZZ_INDEX_RANK_CHECK=1`: 1.55
  million menu draws, 0 bad; 30.0 FPS, 241.4% CPU (v25: 243.8%).
  `buzz_index_packed_spans` was 11% of the RSX thread.
- Checked NEON helpers, v28: `buzz_neon_finish` classifies only the result.
  IEEE add/mul/fma return an infinity or NaN whenever an operand is one, so
  the separate operand-magnitude maximum selected no extra lanes.
  `tests/spu-neon-rtz-test.c` checks 96 million lane results (signed zeros,
  denormals, max-finite, exponent 255) against the exact SPU helpers on the
  Thor; the localized audio kernels run 11–17% faster. In the game the
  helper share fell from ~1.8% to 0.7% of samples; 30.0 FPS, 241.1% CPU.
- Static TLS is not an option for `libmain.so`: bionic refuses to dlopen a
  library that uses the initial-exec model (probe on the Thor, Android 13),
  so the ~3% in `tlsdesc_resolver_dynamic` stays spread over its call sites.
- Rejected (v23): adding the ATRAC entries to `--arm64-local`. The host and
  Thor tests pass, but 2 of 3 game runs corrupted the RSX command buffer
  (float words in the FIFO, "FIFO resync", then the 0x701EB380 freeze). It
  also happened in compare mode (`BUZZ_AUDIO_COMPRESSOR=2`, where the game
  keeps the reference results) and not with `BUZZ_AUDIO_COMPRESSOR=0` (2 clean
  runs), so the native ATRAC path has a side effect outside its shadow
  context, most likely a tail exit reaching lifted code that issues DMA.
  ATRAC stays on the plain adapters.
- Rejected: moving the busiest SPU workload threads (audio, image 7, MPEG)
  to the efficiency cores with taskset: 28.6 FPS and 349% CPU, no cooler.
- Rejected: fewer job-pool wake-ups (skip broadcasts without sleepers, wake at
  most one lane per job): process CPU unchanged (280% vs 278%), the lanes really
  are asleep at each stage boundary.
- Rejected: polling idle pool lanes for 250 us on 8-CPU phones (no FPS change,
  ~18% of lane time in clock reads).

Remaining load at the cap is about 2.3 cores. The global lock-line spinlock
and dynamic TLS each cost about 3% of all samples (v12 profile).
Gameplay rounds, sustained sessions and audio listening were not checked.

## Evidence

- The original unrestricted run failed from the user's perspective: about
  1 FPS, full CPU, temperatures above 70 C, requiring a device reset. Recovered
  logs are partial/zero-filled; they do not identify a conclusive crash cause.
- A 30-second diagnostic restricted to CPUs 0–2 (the three little cores on this
  device) progressed to language selection and buzzer instructions at about
  30 FPS. This is not unrestricted or gameplay qualification.
- Instruction-pointer sampling attributed the busiest native thread to the
  original SPU audio/MultiStream routines, including the compressor. That
  thread used approximately 59–60% of one little core. The render thread used
  approximately 26–28% of one core during these startup scenes, including shader
  compilation. This is sampled evidence, not proof of the original stall's
  root cause. Do not replace exact SPU arithmetic globally on this evidence.
- Before the audio change, the measured audio period rate was already
  186.6–188.9 blocks/s (nominal 187.5). The hypothesis that this device was
  continuously mixing at 500 blocks/s was **not confirmed**. Observed queue
  snapshots were 1280–2816 samples.
- After the audio change, observed queue snapshots were 512–1024 samples and
  the measured period rate remained near 187.5 blocks/s. These short, thermally
  interrupted runs do not establish a repeatable FPS or CPU gain.
- A fresh-settings run logged `configured=0 ... cap=30` and displayed about
  30 FPS at language selection. Near the end, a CPU sensor jumped from 54.3 C
  to 77.2 C between one-second samples; the supervisor killed the game. Another
  candidate run stopped at 63.7 C. Both are failed thermal tests, not passes.
- A post-test system snapshot, with the game stopped, also showed activity in
  the dual-screen launcher/assistant and compositor. Do not attribute every
  SoC temperature change solely to the game, or stop unrelated apps silently.

## Changes retained for review

1. Android defaults to a 30 FPS presentation cap without a settings file.
   Explicit saved settings (including uncapped) still win. Desktop behavior is
   unchanged. This removes unintended unlimited startup work, not the heavy
   game's computation.
2. POSIX cellAudio checks SDL queue room before mixing and issuing guest
   period events. A missing device uses an exact rational monotonic clock,
   with no missed-block catch-up burst. Windows is unchanged. The fallback
   clock's cadence, fractional phase, jitter, stall rebase and reset are tested.
3. Debug-only, opt-in bounded runs, affinity and native PC sampling are
   documented in the Android guide. Normal launches have no diagnostic timer,
   signal handler, sampling file or affinity restriction.

Build and checks: Android Debug APK succeeds; the fallback-clock test passes
with ASan/UBSan; the PC preferences/menu regression test passes. The installed
initial safety/pacing candidate APK SHA-256 was
`fc12a31a477fa730d7155bc2c5990d0467a95867e15a4d7ce4890091174a6800`.
Device logs, screenshots, APKs and matching unstripped ELFs are private test
artifacts, not distribution content.

## Subsequent repairs and validation

- Android now enables the SDK's existing, version-qualified SPIR-V disk cache
  before rendering starts. Previously only `RSX_SHADER_CACHE_DIR` was set,
  which is not the Vulkan translator's persistent cache. A cold run translated
  shaders and left complete atomic cache files even when stopped by the guard.
  The next run recorded 19 disk hits and 3 new translations; a later run
  recorded **22 disk hits and zero translations** in its initial window.
  Driver pipeline creation is not cached by this change.
- Added opt-in, hash-bound adapters for nine SPU audio leaves: compressor
  `2FF18/301D8`, mixer `B078/C758/C8D4`, transform loops
  `4E00/4F24/513C/51F8`. Other functions, mixed/double-precision code, DMA,
  channels, reciprocal estimates and interpolation are unchanged. Registers
  are local only for owned LS with debug hooks disabled. The ARM64 path scopes
  the existing checked RZ+FZ helpers and restores FPCR/FPSR at each exit.
- Local-register allocation alone did not produce a meaningful Thor speedup.
  With checked NEON arithmetic, representative, reset-input microbenchmarks
  showed typical times around 34 -> 15 us for compressor `2FF18`,
  11 -> 4.5 us for `4E00`, and 6 -> 2.5 us for `513C`. ABBA samples include
  scheduling outliers; these numbers are **not full-game FPS gains**.
- The microbenchmark resets both registers and LS outside each timed call.
  Reusing in-place filter outputs causes progressively overflowing inputs and
  is not a valid like-for-like comparison. Synthetic finite LS values are
  encoded big-endian. The test also covers arbitrary words, signed zeros,
  denormals, extended SPU exponents, saturation boundaries, overlapping buffers,
  external LS, link returns and both conditional tail exits.
- **7200 complete-state comparisons passed on the actual Thor**, including
  exact FPCR/FPSR restoration. The host ASan/UBSan comparison also passed.
  Bounded in-game compare mode then passed **144/144** complete-state checks
  across all nine entries, retaining original results. None of this validates
  every possible future game state or sustained gameplay performance.
- The optional comparison shadow is lazily allocated, not embedded as a large
  per-thread TLS object. Normal workers do not pay for a full diagnostic SPU
  context. Original/native/compare wrapper routing has an ASan/UBSan test.
- Per-thread status/residency confirmed productive PPU, SPU, renderer and job
  workers stayed on CPUs 0–2 in restricted diagnostics. Existing ART, binder
  and Android UI threads retained their ordinary masks; no global affinity
  policy was installed.
- A native two-leaf run without screenshots completed its bounded interval
  with a maximum observed sensor value of 62.5 C. Later screenshot-free runs
  still reached the 63 C stop threshold. Screenshots can perturb measurement,
  but have **not** been established as the cause of all thermal excursions.
- The final nine-leaf unrestricted-core smoke test, with a warm shader cache,
  was stopped at **64.1 C within about three seconds**. It did not reproduce
  or diagnose the original sustained 1 FPS failure. No longer unrestricted
  stress run followed. Android's thermal service reported `HAL Ready: false`;
  its empty temperature list/zero status must not be treated as proof of
  adequate cooling.

The audio adapters remain OFF in ordinary CMake/reference29 builds. The test
APK explicitly selects them. Its final SHA-256 is
`5c062324ae6412fd39e02a81f41ad42320697787bf97d47cb1c5a309f149156a`.
The large comparison shadow's lazy allocation reduced ELF TLS reservation by
268,848 bytes; this is a layout observation, not a measured RSS/FPS gain.
Generation, source cache values, correctness
tests and rollback are documented in the Android guide. Generated game-derived
sources, runtime cache, captured states and binaries stay private. The newly
installed APK is recorded with the private test artifacts; the older hash
above identifies only the initial pacing candidate.

## Follow-up: Standard mode, automatic fan

The owner confirmed Standard power mode and automatic fan control. No global
governor, affinity, fan policy, security setting or thermal limit was changed.
The diagnostic CPU mask below remains per-process and opt-in.

- The POSIX coherence-line lock now uses test-and-test-and-set with relaxed
  polling and an architecture pause hint, rather than repeatedly issuing an
  exclusive exchange while held. The Windows implementation is unchanged.
  Host ASan/UBSan and ThreadSanitizer contention tests passed, as did the SDK
  registry regression suite and 195 coherence checks on Thor. A noisy isolated
  lock comparison does not establish a game FPS improvement.
- The Android link version script reduced defined public symbols to the
  audited SDL/JNI surface. Dynamic relocations fell from 59,487 to 1,655 in
  this build. This is a binary-layout observation, not an FPS claim.
- Added independent visibility/menu pause ownership. A bounded HOME/resume
  test retained the same PID and kept an already-open menu paused. Closing
  the menu then resumed the guest. Initial surface readiness does not emit
  spurious system-menu callbacks; existing surface-lifetime locking remains.
- Some earlier captures were invalid visible-game tests: the device was
  asleep, and default `screencap` selected the secondary display. Subsequent
  tests explicitly woke the device and captured its primary physical display.
  Neither a black sleeping display nor a paused redraw counter qualifies FPS.
- Replaced high-overhead per-thread polling with a lightweight monitor for
  UI runs. Thermal excursions still occurred in earlier lightweight runs;
  monitoring overhead is not established as the sole cause.

The lifecycle candidate APK is identified by SHA-256
`15ccbaa4d49f0634f2240aa5f6267c4073cb0270b1be4d0a64f9460367e11006`.
Its matching unstripped ELF SHA-256 is
`d5e7cd23f51da1b0d2634edaf7908307e87fc13cba3bca312f3ea5c087d094e5`.
Private diagnostic series, all with native workers restricted to CPUs 0–2:

| Series | Result | Maximum sampled CPU/GPU sensor |
| --- | --- | --- |
| probe20 | HOME/resume with menu still open; visible language/settings UI | 53.3 C |
| probe23 | Observed language/buzzer UI progression with menu pauses | 52.1 C |
| probe24 | Failed: presentation stopped at boot, SPURS event wait blocked | 52.9 C |
| probe25 | Original audio; boot kept presenting through bounded interval | 52.5 C |
| probe26 | Native audio; boot also kept presenting through bounded interval | 53.3 C |
| probe27 | Native audio; visible original intro, mostly near 30 presentations/s | 54.5 C |

The probe24 stall left a productive SPU thread while a PPU event-flag wait at
`0x701EB380` blocked. It is a concrete failure, not a thermal abort. Neither
the original-audio comparison nor the subsequent native-audio run reproduced
it, so these observations do not isolate its cause. The monitoring helper also
had a progress bug: repeatedly visiting both tail rows reset its timeout even
when the newest row was unchanged. It now compares the maximum frame in each
snapshot once against the previous snapshot, also allowing a newly opened CSV
to reset a previous run's serial; independent thermal/deadline stops were
active throughout. No result here establishes sustained studio/gameplay FPS.

### First studio-frame investigation

The next APK exposed the desktop's startup-only video skip through a bounded,
debug-only Android extra; its ELF export audit passed with 11 public JNI/SDL
symbols. `probe28` (native audio) and `probe29` (original audio plus sampling)
both stopped making visible frame progress at the first menu/studio transition.
The 8-second progress watchdog ended those tests. Their maximum sampled
CPU/GPU sensors were 54.9 C and 59.3 C respectively. Thus the native audio
adapters are not required to reproduce this transition problem.

The final 1000 CPU samples from probe29 included SPIRV-Tools' debug def-use
reconstruction/comparison on the renderer, and the Adreno shader compiler.
This is evidence of compilation work, not proof that the blocked SPURS wait
is the root cause or that a true deadlock occurred. The sampler's synchronous
cache-stat query can itself wait behind a translation; tail samples are not a
precisely timestamped wall-clock window.

Android now defaults `BUZZ_ANDROID_SHADER_CONTEXT_CHECKS=OFF`, selecting the
upstream `SPIRV_CHECK_CONTEXT` build option before configuring shader libraries.
This removes expensive developer IR checks, not shader legalization,
optimization or the Vulkan binding contract. It is explicitly reversible and
does not affect desktop builds. Generated build commands confirmed the check
define absent; the APK build and complete 11-symbol export audit passed.

**This change did not fix studio performance.** Probe30, with checks disabled,
continued constructing surfaces but had no new visible studio frame within its
bounded interval (maximum 56.9 C). Probe31 reused that APK and its warm cache,
with zero new translations and 81 disk hits at an intermediate snapshot, then
encountered further compilation/rendering work. Its CSV recorded a 24,416.8 ms
FIFO-heavy gap before the first subsequent presentation, followed by 586.2 ms
and 803.5 ms intervals. These are first-visit transition measurements on three
little cores with profiling, **not steady-state studio FPS**. Maximum sensor:
58.9 C. Both runs retained the 63 C thermal guard and 60-second app deadline;
the short no-frame watchdog was intentionally disabled to allow compilation.

Installed shader-context-off APK SHA-256:
`a5a9e2bb2b7a8aea07a01232b88f65736a7c29ff6a3f4708a6e47afd39e84d3b`.
Matching unstripped ELF SHA-256:
`2d18e2d7d1392151410fffb4531dc164702e020dea46b7bf92e48ea7e05807a1`.

Finally, **probe32**, without native-worker affinity or PC sampling, failed
the thermal guard almost immediately: its first two device-supervisor reads
were 57.7 C and 66.1 C, 250 ms apart. The supervisor killed the app; the host
observed exit about 3.6 seconds after launch. The preflight was below 52 C.
This is a failed unrestricted test, not a crash or a safe sustained-performance
result. No further unrestricted stress run followed, and the app was left
stopped. Standard/Auto does not by itself qualify this build for sustained use.

### Owner-authorized 80 C diagnostic threshold

The owner subsequently explicitly requested an 80 C stop threshold with the
fan active. The private supervisor now accepts a validated, explicit threshold
(default remains 63 C; maximum 80 C). The application deadline and device-local
supervisor remain enabled; no hardware thermal policy was modified.

Probe33 used all available CPUs, the installed shader-context-off APK, system
Adreno 740 driver, warm translation cache and startup-only video skip. It began
presenting studio frames, at roughly 7–8 presentations/s. Repeated one-second
backend intervals showed about 750 ms waiting on submission/context fences
and 65 ms of backend draw CPU time per eight frames; these CPU-observed waits
are not GPU timestamp measurements. The sensor crossed the requested threshold
at 80.8 C between quarter-second samples; the supervisor killed the app. This
was a failed thermal qualification, although it established post-startup frame
progress on unrestricted CPUs.

Probe34 excluded only CPU 7 (native-worker mask 0x7f) as a diagnostic. It
continued at 30 presentations/s through simple startup screens, but around
the first studio transition ADB shell calls stopped responding. The sample
at 35.3 seconds reported frame 845; later probes timed out. Neither the final
process state nor the device supervisor's final log could be retrieved, so
the process deadline must not be reported as a successful shutdown. A scoped
ADB transport reconnect was attempted; the device then disappeared from ADB.
Further device testing requires the owner's recovery/reconnection. A kernel/
driver-level hang is a hypothesis, not yet a proven cause; an in-app watchdog
cannot guarantee recovery from an unresponsive OS/driver.

For the next isolated comparison, a regular a6xx/a7xx Mesa Turnip R8 ADPKG
was downloaded from its publisher's GitHub release, not an a8xx experimental
package. Archive SHA-256 matches GitHub's asset digest:
`e634db0f929e2205e95511c769071817d0390180ec72c8e690bc76375e813715`.
It was subsequently imported through the existing application-private importer
in probe36; the system driver was not replaced. Downloaded drivers and device
test artifacts remain private. `GPU -> Options -> Use system driver` rolls back
the selection after restarting the process.

### Recovery and Turnip comparison

The owner confirmed the device UI still responded during the earlier ADB loss.
ADB subsequently recovered without a device reboot initiated by this agent.
No game PID remained. The recovered probe34 supervisor log ends with `Target
already exited`; this confirms later process exit but does not establish its
precise time or prove a kernel/driver hang. The earlier whole-device-hang
hypothesis is not supported by the owner's observation.

The private supervisor was also corrected to compare `/proc/uptime` against an
absolute deadline. Counting nominal 250 ms sleeps can extend a deadline under
load; the independent Java deadline already used a monotonic absolute clock.
Actual polling can overshoot the temperature threshold between samples; an
80 C request is not a guarantee that no sensor ever exceeds exactly 80 C.

Probe37 confirmed `Driver loaded from ZIP package` / `Turnip Adreno (TM) 740`.
Observed presentation-call time fell to roughly 4–6 ms versus about 90 ms on the
system driver in probe33. Conditions were not a matched ABBA GPU benchmark;
this is a promising observation, not a universal driver-speed claim. Seven
native-worker CPUs still reached 80.4 C and triggered the guard. The studio
menu was visibly rendered, rather than just inferred from frame counters.

Probe39 used CPUs 0–4 and a 30 FPS limit with Turnip and completed its bounded
run (maximum sampled CPU/GPU sensor 75.6 C). The 40–58 second main-menu window
averaged **5.44 presentations/s**. It is a stable diagnostic scene, not a
qualified full-device/steady-gameplay result. A separate 60-FPS-limit probe38
encountered a save-loading error (no save file exists; no save was removed),
so it is not a valid studio comparison.

An opt-in candidate allowed the existing FIFO-readiness proof at a 30 FPS cap.
Its pure policy ASan/UBSan test and Android build/export audit passed, but
probe41 remained around 5–6 FPS. The change was removed from source rather
than promoted. That run visibly rendered all six monitor logos and the menu
panels; BUZZ then successfully opened the game-mode menu. Probe42 retained
the immutable candidate for profiling: audio, admitted host geometry, image36
job work, DMA and coherence locking dominated the final CPU samples. Only
about 0.4% of the final 1400 samples lay in the custom driver. These CPU sample
fractions do not measure the frame's dependency-critical path.

Private candidate identity for probe41/42: APK SHA-256
`dc4cf8ddcbcda2329326cf256b2a58a9bec82ccc87efb580fe21a2ecf303248b`,
matching ELF SHA-256
`4ea7ed3290f8c7719eeab7202f8920cdaf96cf32fea363252db5bbbb6fdb26ba`.
No usable-FPS claim is made from successful input/menu navigation alone.

The next debug APK exposes a bounded `buzz_test_idle_ms` override through
SDL's existing `nativeSetenv`. Normal launches retain the 4 ms FIFO retry.
Probe43 selected 1 ms, retaining the 30 FPS cap, Turnip and CPUs 0–4. It rendered
the visible studio menu at **5.53 presentations/s in the 38–50 second window**,
with a maximum sensor of 75.6 C. More, shorter waits did not remove the total
producer-dependent idle time. It is not an established improvement over
probe39's approximately 5.44 FPS (which used a different time window). No
default retry-time change was made. The corrected device-local hard deadline
ended probe43 at about 53.8 seconds; the process was confirmed stopped.

Installed idle-diagnostic APK SHA-256:
`122f51afcc3087fabc031126572dd306829e04b9809d9d6fea6511a936fbc231`.
The failed ready-at-30 policy experiment has been removed; the selected custom
driver remains application-private. Subsequent work should address productive
audio/geometry and job handoff costs, not assume shorter polling, a build flag
or input responsiveness demonstrates usable FPS.

## ARM64 animation and ATRAC follow-up

The full image40 native animation owner was not part of the Android build.
It now accepts the pinned adapter on ARM64, uses the existing paired NEON
vectors and exact exceptional-lane repair, and saves/restores FPCR **and**
FPSR. Desktop AVX2 qualification is unchanged. Android remains explicitly
opt-in (`PORT_ANIMATION_JOB_DEFAULT`), not a new reference29 default.
The missing masked 8-lane load/store operations preserve sign-mask semantics
and never access disabled tails. The native Thor test passed all 256 masks
and 0–8-lane tails at a protected-page boundary.

Probe44 checked at least **40,000 complete animation jobs** against retained
job-boundary I/O with no reported mismatch. The checker is not an FPS test.
Probe45 used native-only animation on CPUs 0–4: 5.71 FPS in seconds 38–47,
median interval 170.3 ms, maximum sensor 75.2 C. This does not establish a
meaningful gain over the previous approximately 5.5 FPS diagnosis.

The existing bounded-skin/coarse-clip geometry candidates were also tested,
without relaxed reciprocal or changed output padding. Probe47 remained at
5.68 FPS in the same 38–47 window (75.2 C maximum). Probe50's whole-job checker
passed at least **55,000 geometry jobs**; three observed concurrently-changing
inputs were explicitly unrecordable, not successful comparisons. No reported
output mismatch. These optional candidates have no demonstrated phone FPS win
and their source defaults remain OFF.

Probe51 changed both scheduling constraints: CPUs 3,4,6 and two list workers.
It reached 7.92 FPS in seconds 38–47 (median 123.7 ms, maximum 77.2 C).
Because two variables changed, this is a configuration observation, not a
40% animation/kernel-speed claim. Probe52 with four workers and CPU sampling
remained around 7–8 FPS. CPU frequencies on the selected big cores were
observed at 2.8032 GHz. Its final 2,000 CPU samples still included coherence
locking, host geometry, ATRAC and image36 work; the custom driver accounted
for only 0.6%. CPU samples cannot establish the frame's critical wait path.

Two additional hash-pinned ATRAC filter blocks (`36538`, `36710`) now have
optional register-localized, scoped NEON variants. The whole decoder and
channel behavior are not replaced. `tests/audio-atrac-test.c` passed 1,600
complete-state cases under host ASan/UBSan and natively on Thor, including
aliased streams, foreign-LS fallback, finite loop trip counts, all three tail
continuations and FPCR/FPSR restoration. The initial test fixture lacked the
36538 finite-loop bound and its alarm correctly terminated it; that fixture
was corrected before the gate passed. Probe53 then passed all 176 live
comparisons (16 each for the previous nine DSP blocks and these two).
Native-only probe54 reached 7.32 FPS in seconds 38–47, maximum 79.6 C.
There is **no established whole-game FPS improvement** from the ATRAC change.

Unrestricted probe49 was stopped by the existing thermal guard at 81.6 C
about seven seconds into startup. The 0.25-second sampling interval cannot
guarantee zero overshoot above 80 C. No higher threshold or global power/fan
change was made. This is not a qualified unrestricted configuration.

Several affinity runs are **invalid startup tests**, not FPS measurements:
46/48 were rejected before game execution; 55/56/57 also failed to apply the
requested exact CPU set. Probe57 reported requested `0x58`, observed `0x18`.
The test must not silently claim three-core results when the kernel admits
only two. Affinity is now requested on the foreground SDL thread, with bounded
surface/focus waiting and startup task-profile retries; UI and Java watchdog
affinities stay unchanged. A planned pre-Vulkan diagnostic abort removes only
the app-private driver-pending marker so it does not quarantine a driver that
never ran. The earlier invalid launch had caused the normal recovery policy
to deselect Turnip; the same already-imported driver was restored, with no
system-driver change. Prior successful device identity is recorded in each
run; stale logs are not evidence of the failed launch's driver.

The runner now saves/removes only its previous frame CSV before a new run,
so rejected launches cannot masquerade as fresh frame progress. It also
captures PID-filtered Android lifecycle logs. The bounded debug Activity can
select 1–4 list workers and capture a capped 10-second dependency timeline;
these are diagnostics, not ordinary-launch scheduling defaults.

Latest private diagnostic APK SHA-256:
`8e16f3e20a7d197a37354b84074872eb98ac5dc366b3a5f17ca09c98fb4b8dea`;
matching unstripped ELF:
`2332d42a1ba21dec02825c6d6bb297699eaede4972b0384dd3f8c8919d1e02aa`.
No game sources, firmware, traces or driver ZIPs are published.

### Remaining target

Probe58 finally captured the dependency timeline on CPUs 3–4 with two list
workers, Turnip explicitly confirmed in the **new run's** log. The 32–42
second studio window contains 290,191 spans, **zero dropped**, and 48 complete
guest-flip intervals (median 199.9 ms). That flip rate is not a substitute for
host-present timing. Main PPU thread 1 spent about 180.6 ms/frame blocked in
`event_flag_wait` at guest LR `0024F27C`. Chain `701EC500` parallel-list spans
cover about 173.6 ms/frame, averaging 138.3 jobs/list. Image41 contributes
about 3,057 job calls/frame, 228.8 ms/frame **summed job elapsed time**, which
overlaps across workers and cannot be added to the wait/chain figures. The
RSX FIFO drain spans total about 36.2 ms/frame; this is not GPU execution time.

This supports geometry-list completion as the next dependency-critical target,
not the hypothesis that audio/kernel sampling percentages alone explain the
frame. Do not optimize the eight long guard spans as if they were serial frame
stalls: these include independently idle chains. The next substantial approach
is safe reuse/batching of repeated static geometry work, with explicit input
content/camera/skin/format admission and whole-job publication comparisons.
Do not cache by guest address alone, skip dynamic meshes, drop jobs, weaken
coherence or substitute approximate projection to inflate FPS.

The trace and matching binary remain private under
`D:/buzz-android-tests-20261108/probe58-two-big-timeline`; use
`tools/inspect/inspect-chain-timeline.py` and SDK `tools/ftrace_report.py`.
The installed APK is the matching timeline-fixed diagnostic above. The game
is stopped after tests. No playable-FPS, sustained-session or unrestricted
device qualification has been achieved.

Keep tests bounded and do not exceed the owner's explicit 80 C diagnostic
threshold (63 C remains the default). Confirm the
device is awake and the primary game display is selected. Power/fan settings
are now confirmed; qualify a fixed, repeatable studio/gameplay scene and measure complete
frame/CPU effects of the scoped audio adapters. Preserve the exact ELF per run
and compare matching conditions;
little-core diagnostics cannot establish full-device performance or a fix for
the original stall. Do not disable audio, alter SPU rounding globally, lower
resolution or remove the thermal guard to manufacture a speed result.

## 2026-11-09: write guard, DMA ordering, core placement (device runs)

Main menu after the startup video skip, Turnip, 30 FPS cap, device-local
supervisor at 80 C. `perf/android-menu.sh` reaches the menu with scripted
presses (`buzz_test_input_file`) and reports seconds 62–92; one run per row.

| Build / configuration | Menu FPS | Process CPU |
| --- | --- | --- |
| Before, CPUs 0–4, 4 workers (38–58 s window, guard at 59 s) | 5.55 | 3.2 cores |
| POSIX job-binary write guard, same window | 6.00 | 3.1 cores |
| + thread names, CPUs 0–4, 4 workers | 6.47 | 3.0 cores |
| CPUs 0–4, 3 workers | 6.93 | 2.85 cores |
| + DMA ordering fences, CPUs 3/4/6, 3 workers (three runs) | 9.43–9.73 | 2.8 cores |

- **Job-binary write guard.** A cache hit in the SPU job fingerprint cache
  compared the whole job binary (~59 KB for geometry) on every dispatch on
  POSIX; Windows already used a page write guard. It was 4.5% of all samples
  (about a fifth of each lane) and is 0.8% with the guard.
- **Hang at SPURS event flag `0x701EB380`** (also probe24). One run on the
  performance cores stopped presenting after an RSX FIFO "bad word" resync: a
  float where a command belonged. SPU DMA PUTs are plain copies; arm64 gives
  other cores no ordering between two of them, so a consumer could follow the
  later PUT (a JUMP, a completion word) into bytes the earlier one had not
  made visible. `spu_dma.h` now issues a release fence before a PUT's bytes
  and an acquire fence before a GET's (nothing on x86). Three repeats of the
  failing configuration ran to their deadline with no resync. One failure
  before and none in three after is evidence, not proof.
- **Core placement.** The app's threads may use CPUs 0–4 and 6 here (a request
  for 0x78 reads back 0x58). CPUs 0–2 are the efficiency cores. Keeping the
  game on 3/4/6 with three workers gave the best result so far.
- Rejected: `SPURS_POOL_SPIN_US=200` with `SPURS_JTS_SPIN_US=200` (6.33 FPS for
  10% more CPU).

## 2026-11-10: where the frame goes (offline analysis, no device)

Inputs: the DWARF-callgraph simpleperf profile of the menu from 2026-11-09
(build ID `64bde348…`, CPUs 0–4, four workers, 5,722 samples at 300 Hz, thread
names), the per-thread CPU of the CPUs 3/4/6 runs, and a **PC twin**: the same
EU 1.00 native pipeline (`host-groups-v1` geometry, `host-soa-v1` animation)
built for Windows in a prepared workspace, same menu, on a Ryzen 7 9800X3D.
The unstripped library matching the profile was rebuilt reproducibly (same
build ID). Scripts: `perf/android-threads.py`; category tables come from
`simpleperf report --csv` with the matching `libmain.so`.

### The three usable performance cores are saturated

CPUs 3/4/6, three workers, 9.7 FPS (103 ms per frame): 2.78 of 3.0 cores busy.

| Thread | Share of one core | CPU per frame |
| --- | --- | --- |
| Three list workers (geometry) | 3 × 37% | 114 ms |
| MultiStream audio SPU | 55% (constant) | 57 ms |
| Chain `701EB500` (object visibility, animation, serial) | 34% | 35 ms |
| PPU threads, video decode for the menu monitors | ~30% | ~31 ms |
| RSX worker | 24% | 25 ms |

The PC twin without idle polling runs the same scene at 64.6 FPS on 4.5
cores: 69 ms of CPU per frame against the Thor's 287 ms. Per thread the Thor's
performance cores take 3.6–3.8 times as long for SPU-style work (workers
31.7 → 114 ms, chain 9.2 → 35 ms, audio 15% → 55% of a core) and 2.2 times
for the scalar RSX worker. The PC needs about 2.1 of its cores for 30 FPS;
at that ratio the Thor would need seven to eight performance cores and has
four plus one prime. **No setting gets this scene to 30 FPS on this SoC; it
needs roughly 2.5 times less CPU work per frame and all five fast cores.**
The S25 Ultra's 19.5 FPS is consistent with the same model (cores about
twice as fast).

Frame time follows the serial chain: PPU main → chain `701EB500` on its own
thread → the geometry lists on the workers; the RSX worker runs alongside.

### What the workers spend their time on (profile, share of worker CPU)

- Native geometry math 50%: skinning 9%, projection 15%, culling 5%, vertex
  emit 5%, index decode 4%, input capture 5%, object transform 4%.
- Publishing a job's output through the emulated SPU channels 23%: ring
  allocation with GETLLAR/PUTLLC under the global lock-line lock (which
  `sched_yield`s under contention between workers), DMA PUTs, reservation
  register/unregister/notify, a `calloc` per notify.
- Per-job staging in `run_spurs_job_context` about 4%: the 59 KB job binary
  is copied into the local store for every job and the regions are zeroed.
- `sigsetjmp`/`longjmp` around every job 2.8% (two `rt_sigprocmask` calls
  through ART's sigchain: bionic's `setjmp` saves the signal mask).
- Thread-local access 3.8% (every access is a `tlsdesc_resolver_dynamic` call
  in a dlopen'ed library; the SPU trampoline variable is one).
- Remaining lifted image-41 code 9%.

Chain `701EB500` is half overhead: trampoline/step hooks 16%, thread-local
access 10%, DMA and lock-line 10%, copies 9%.

### Measured and ruled out

- **Compiler flags.** Hot paths (SDK runtime, lifted SPU, native geometry
  flow, audio adapters) are built `-O2`; `-O1` applies to the lifted PPU and
  thin wrappers only.
- **Surround mixing.** Reporting a stereo-only audio output makes the title
  configure two channels, but it still opens an eight-channel port and the
  audio SPU thread's CPU does not change (PC twin, 15.2% vs 15.4%).
- **Reusing a previous frame's geometry output.**
  `BUZZ_GEOMETRY_REPEAT_STATS=1` (diagnostic) on the PC twin: 1,500–2,600 jobs
  per frame, 5.2 KB of input each; inputs byte-identical to a job of the two
  previous frames 2.7%; identical apart from the palette 2.7%; identical
  vertex/index data with different viewport/object matrices 99.9%. The meshes
  repeat, the matrices do not: whole-output reuse cannot pay in this scene;
  only caching of decoded mesh inputs could (index and stream decode, about
  12% of worker CPU).

### Changes made without the device (need a device run)

- **Default CPU placement** (`port/android_cpu_policy.h`): on a CPU with
  efficiency cores and at least three performance cores (by `cpu_capacity`),
  the game's native threads are kept on the performance cores and three list
  workers are used (four from six performance cores up). The mask is restored
  on the native threads after a return from the background, when Android's
  cpuset move resets it. Homogeneous CPUs (Snapdragon 8 Elite) are untouched.
  `BUZZ_ANDROID_CPU_POLICY=0` turns it off; a diagnostic CPU mask replaces it;
  an explicit `buzz_test_job_workers` is kept. Host test:
  `tests/android-cpu-policy-test.cpp`.
- SDK: `_setjmp`/`_longjmp` for the SPU halt on POSIX (no signal-mask system
  calls per job); semaphore wait/post read their diagnostic switches once;
  PPU and SPU host threads name themselves on POSIX.
- `perf/android-supervisor.sh` records each cpufreq policy's current
  frequency, so thermal frequency limits show up in the next runs.

### Next device session

1. Ordinary launch (no mask): confirm the `CPU policy` log line, the menu FPS
   against 9.4–9.7, temperatures, and that adb stays responsive.
2. Frequencies of policies 3 and 7 while hot: a clamp below 2.8 GHz would
   explain part of the 3.6× ratio.
3. `--es buzz_test_env SPURS_MERGE_EXTRA_IMAGES=39,36,34,38` (existing opt-in:
   the chain's one-job lists run on the workers). It cannot help while every
   core is saturated; it should once CPUs 5 and 7 are available, and on
   devices with spare fast cores.
4. The studio itself: the save data with three profiles is staged; the route
   takes about three minutes and the supervisor's 80 C limit has so far
   stopped runs on CPUs 0–4 before it.

## 2026-11-27 offline ARM64 candidate

The mobile-cpu profile targets the measured geometry-worker and audio load.
The Android reference build also omitted the desktop PPU scene adapter, so its
graphics menu could not bypass the three studio passes. The candidate binds the
reviewed EU 1.00 dispatcher at `0x293000` during the build. A mismatched
dispatcher fails generation before the graphics controls can be enabled.

Targeted Ghidra decompilation of the EU 1.00 executable identified 25 VMX
permutations in `0x2CACB8` and three in `0x28F930`. The dispatcher has an
indirect branch at `0x2930A8`; the hash-checked lift supplies its jump table.
Disassembly of the linked Android candidate shows 4, 3, 3, 25 and 4 ARM64
`TBL` instructions in `0x2719D0`, `0x28F930`, `0x28D870`, `0x2CACB8`
and `0x2CF700`, respectively. Host and ARM64/QEMU permutation checks cover
all 256 selector bytes and overlapping source, control and output registers.

In 800 archived image-41 menu jobs, 95 weighted jobs contained 10,178
vertices. Of their 1,251 full eight-vertex blocks, 224 had the exact same
64 weight/index bytes as the preceding block in the same job. Those blocks
can reuse all 12 blended coefficients. The palette lifetime ends at the job
boundary. Partial blocks use a bounded copy and check every active bone index.

ARM64/QEMU replay compared 1,768,358 component values in 794 admitted jobs
with the lifted skin producer. The other six used an unsupported input format.
All 129 additional floating-point corner cases and 14 rejection cases passed.
The index-cache oracle passed all 800 jobs, 2,730 mutations and 448 collision
variants. The blend-table conversion passed an independent byte-order and
guard-page check in both directions for every active length from zero to eight.
ARM64/QEMU audio checks passed for 7,200 complete compressor/mixer states and
1,600 ATRAC states. Both ARM64 debug APKs passed signature, alignment and JNI
export checks. The mobile-cpu APK has SHA-256
`517a80ed183440af82af807aa0e823f11e83fb513e9b2ab1ae3fb0730b434bc9`.
Its matching unstripped `libmain.so` has build ID
`1b70851e28ef27a081a5a8aa6e01faf590c4547c`. The reference29 control APK has
SHA-256 `704f902e96fef4981f8703dcf472f3e78533cdeafa80131c3e62492741189285`.

Build both profiles using the [Android build guide](../android/README.md).
For the device comparison, reuse the same runtime, save, driver, frame cap
and warm shader cache. Run reference/candidate/candidate/reference in the
same visible menu and compare frame intervals, worker CPU and temperatures.
For a separate graphics comparison use the candidate alone and toggle the
three effects in the same studio scene. Preserve a screenshot outside the
timing window and check question text, score progression and audio playback.
Device frame times, thermals and sustained gameplay for this candidate remain
unmeasured.

## Offline EU 1.00 geometry and SPURS replay

The follow-up to the first mobile-cpu APK used the original big-endian Cell
SPU job images. Ghidra 11.0.3 decompiled image 41 (`6eba`) at LS PCs
`0x6188`, `0x6e08` and `0x6ee8`. The cull loop multiplies at `0x6f10`
and `0x6f20`, subtracts at `0x6f60` and `0x6f70`, and branches back at
`0x7104`. The audited projection and cull instruction ranges matched the
saved LS bytes in all 1,200 benchmark captures. Image 36 (`14b4`) loads and
compares words at `0x15ac` and `0x15b4`. Its `0x0a40` block issues two
MFC commands at `0x0aa0` and `0x0ab8`. This replay had entry captures for
image 41. The image-36 search and guest channel commands retain their existing
implementation. [Ghidra Cell SPU processor revision](https://github.com/aleph-void/GhidraSPU/tree/a2efc11569d4a80511416fadaafdbeed15fc81b0)

The ARM64 comparison used all 800 menu image-41 jobs and 100 evenly spaced
captures from each of solo-session, multi-session, multi-private and
multi-verified. Android NDK r30 Clang compiled the kernels at O2 with FP
contraction disabled. Geometry ran with round-toward-zero and flush-to-zero
enabled. QEMU 6.2 counted dynamically executed AArch64
instructions in marked regions, including callees. Tests used the AArch64
Linux ABI and libc. File reads, inflation, clock calls and fixture setup took
place outside the counted regions. The figures describe these specific CPU
stages.

| Stage | Before | Mobile CPU | Change |
| --- | ---: | ---: | ---: |
| Projection, including the new XY bound | 36,985,809 | 37,921,306 | +2.53% |
| Triangle culling | 14,533,220 | 12,614,584 | −13.20% |
| Projection and culling together | 51,519,029 | 50,535,890 | −1.91% |
| Final big-endian index output | 1,167,092 | 252,476 | −78.37% |
| Input DMA list staging | 2,073,195 | 1,863,778 | −10.10% |

Counting projection, culling and index output together gave 4.73% fewer
instructions on menu jobs, 2.97% fewer on solo and 0.48–1.10% fewer in the
three multiplayer samples. For projection plus culling alone the multiplayer
samples used 0.02–0.56% more instructions. The index writer supplied the net
gain there.

- `buzzNeonCullArea` tracks maximum absolute projected XY over all active
  vertices. With magnitudes at most 2^60, intermediates fit the ordinary
  exponent range. ARM64 uses the same subtract/multiply/subtract sequence as
  the existing bounded desktop path. A larger or extended operand selects
  checked SPU arithmetic. The projection row includes the cost of this test.
- `buzzNeonIndexOutput` byte-swaps and interleaves eight complete triangles
  at a time. The remainder and the final packet padding follow the original
  producer. The replay checks odd and even destination addresses.
- `buzzSpursDirectInputs` stages nonempty descriptors in order for the
  21-entry image-41 list. Of 25,200 slots, 10,130 were nonempty and only 55
  adjacent pairs qualified for coalescing. This removes lookahead and prefetch
  on that list. The SDK retains its copy bounds, padding, deferred zeros and
  handling of all other lists. Independent replay compared the complete
  256 KiB LS and end cursor for each job in both clear modes and for 7,200
  generated boundary cases. On x86-64 Linux, the median of five warm-input
  runs of 300 repetitions per list fell from 32.49 ms to 29.37 ms of thread CPU
  time. Cold-cache and phone scheduling effects remain unmeasured.

The 1,193 admitted benchmark jobs produced the same 190,224 retained indices
and all 4,624 padding bytes as the lifted original. Seven jobs followed the
unsupported input-format path. A subsequent untimed run in full-corpus mode
exercised all 19,508 entries. The native path admitted 19,399 and matched
5,280,336 output bytes from the original producer, including 2,617,893
logical indices and 44,550 padding bytes. All 40 last-group/alignment shapes
passed, as did the guarded and odd-address output cases. The remaining 109
entries used unsupported input storage. A negative test now clears the second
palette length when injecting an oversized first length, so unsigned addition
cannot turn that fixture into a valid small palette on some captures.

The arm64 debug APK passed v2 signature, 16 KiB
ZIP alignment and all 11 JNI/SDL export checks. SHA-256 is
`69b37998d6fe3745aacd00a0908b9d522e27af576b67fc2e573aee5f2d5a5b72`.
The packaged and unstripped libraries have build ID
`9d45659a604cee782958d8201ff95f1beea36227`.
The APK, symbols, private guest disassembly and decompilation, and replay
evidence are under `analysis/android-mobile-cpu/eu100-geometry-spurs/`.

The next offline pass compared 32 individual changes and the resulting
profile against this build, including a separate held-out replay.
[ARM64 geometry and SPURS experiments](android-geometry-spurs-iterations.md)
