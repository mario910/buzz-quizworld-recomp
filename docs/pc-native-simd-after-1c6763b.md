# Native x86 geometry and SPURS on PC

Windows x86-64, Ryzen 9 7900, RTX 4060 Ti, Vulkan 1280×720 at 100% render scale, uncapped. The control is the EU 1.00 executable built from release v0.3.13 (e1f5452). The native candidate is 1c6763b plus the x86 SIMD changes in this pass. Both builds use the same guest ELF, native geometry and animation jobs, save and shader cache. The candidate uses the nine portable geometry switches of the previous mobile-cpu comparison and the direct image-41 SPURS input adapter. The AVX2/FMA geometry specializations now also run in a qualified desktop build. The x86 runtime retains its MXCSR rounding and denormal settings.

## Scripted challenge

A Windows driver starts the game, navigates the studio, selects Adam, answers questions and matches the post-game screen by image. Four independent runs used release, candidate, candidate, release order. A profile-selection stall was excluded and repeated before the last release run. The second pair used the scheduled GPU readback to confirm that the quiz was running when desktop captures became unavailable. Only visually confirmed menu and whole-challenge pairs contribute to those two rows. The FPS measurement divides Vulkan presentations by elapsed time. Each available matched pair contributes equal weight. The game selects questions during play. The longest interval includes animations and up to one screenshot period (roughly 12 s) before detecting the end. Screenshot margins and the GPU readback were excluded. The fixed quiz windows overlap.

| Scene | Release FPS | Candidate FPS | Difference | CPU ms per frame, release / candidate | P95 frame ms, release / candidate |
| --- | ---: | ---: | ---: | ---: | ---: |
| Studio menu | 110.46 | 114.77 | +3.91% | 52.27 / 51.20 | 13.59 / 13.03 |
| Questions, 204–242 s | 127.33 | 131.13 | +2.98% | 42.14 / 40.91 | 10.73 / 10.49 |
| Questions and scoring, 210–295 s | 124.79 | 131.12 | +5.07% | 42.99 / 41.20 | 11.42 / 11.01 |
| Challenge through post-game detection | 131.99 | 134.04 | +1.55% | 39.62 / 39.91 | 11.01 / 11.01 |

| Run | Studio FPS | Questions FPS | Questions and scoring FPS | Challenge FPS | Post-game screen |
| --- | ---: | ---: | ---: | ---: | --- |
| release1 | 110.46 | 124.47 | 122.66 | 131.99 | Post-game menu matched 319-play.png, MAE 0.00 on 8-bit RGB. |
| branch1 | 114.77 | 128.57 | 129.53 | 134.04 | Post-game menu matched 331-play.png, MAE 0.00 on 8-bit RGB. |
| branch2 | – | 133.68 | 132.71 | – | Endpoint inferred from stable 27-draw menu signature. Last window capture 406-play.png. Exclude from whole-round and menu FPS. |
| release2 | – | 130.18 | 126.92 | – | Endpoint inferred from stable 27-draw menu signature. Last window capture 320-play.png. Exclude from whole-round and menu FPS. |

## Kernel measurements

The kernel control is the previous 1c6763b mobile-cpu configuration on x86. Native Linux x86-64 replay (WSL, Clang, one pinned logical CPU) used the 600 SHA-256 identified captures in the previous Android holdout. The comparator checked the admission decision and all 262,144 local-store bytes for each job, including fallbacks. All matched. The same 565 jobs were admitted in each run. Nine alternating passes included two warm-ups. Median aggregate geometry thread CPU time was 2.128 ms before and 2.053 ms after. Median paired time change was −5.27%. Decompression and validation were outside the timed interval.

On native Windows, 8,192 complete 59,008-byte image transfers per pass used four destinations and one source or 32 destinations and 16 sources. Ten measured paired passes followed two warm-ups, with alternating order. Median paired wall-time changes against the former memcpy path were −6.40% and −2.62% respectively. Disassembly of the production objects confirmed XMM MOVUPS in the full-image specialization and YMM integer operations and FMA in geometry. Tests covered all 32,768 DMA input lengths and inaccessible guard pages, the 8,388,608 projection mantissas and exceptional floating-point inputs. The ARM64 skinning and copy tests also passed under QEMU.

The complete game figures compare whole builds. The kernel figures isolate the new implementation. The capture timings and round durations describe different workloads.

Across all 19,508 archived EU 1.00 submissions, the two x86 implementations agreed byte for byte on every admission decision and complete local store. Both admitted 18,487 jobs. Combined output SHA-256 is `7db32f9991d7e020f22acbe83be5cf7e40ad49b925453f17c580b6e506d83a24`. This also matches the archived Android ARM64 output digest in the same capture order.
