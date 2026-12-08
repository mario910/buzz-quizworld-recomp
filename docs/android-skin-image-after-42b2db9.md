# Mobile skinning, object transforms and SPURS image copies from 42b2db9

This pass tested 29 code variants on saved EU 1.00 image-41 submissions. Baseline and release use the mobile CPU preset, including its round-toward-zero and flush-to-zero modes. All replay timings used Android NDK r30 AArch64/Bionic binaries under QEMU user mode on an x86 PC. The unit of work is one submitted geometry job or one complete image copy. The capture has no frame timing or preceding SPURS worker state.

## Measured result

| Work | Set | Baseline instructions | Release instructions | Change |
| --- | --- | --- | --- | --- |
| Geometry prepare and commit | selection (480) | 28,870,207 | 28,093,442 | -2.69% |
| Geometry prepare and commit | confirmation (480) | 25,321,690 | 24,647,124 | -2.66% |
| Geometry prepare and commit | holdout (600) | 30,553,006 | 29,719,947 | -2.73% |
| Geometry prepare and commit | all (19,508) | 880,259,786 | 855,492,619 | -2.81% |
| Full image copy | confirmation-chain (480) | 3,567,840 | 2,228,640 | -37.54% |
| Full image copy | hold-chain (600) | 4,459,800 | 2,785,800 | -37.54% |
| Full image copy | all-chain (19,508) | 145,002,964 | 90,575,644 | -37.54% |

The selection and confirmation groups each contain 80 captures from each of six menu, solo and multiplayer sources. The holdout contains 100 per source, drawn with seed 0x42b2db9. Decompressed SHA-256 identities exclude duplicates across the three groups and exclude the earlier 600-job holdout from the new one. The full 19,508-job archive includes these groups.

Production timing alternated persistent baseline and release processes on one host CPU. Each reported geometry interval covers preparation, fallbacks up to the admission decision and any native commits. Input inflation and comparison run outside the timer. The following rows omit two warm-ups and report the median time for each arm, median paired change and number of faster pairs.

| Work | Set | Baseline ms | Release ms | Paired change | Faster pairs |
| --- | --- | --- | --- | --- | --- |
| Geometry | confirmation | 83.082 | 78.424 | -5.39% | 10/10 |
| Geometry | holdout | 101.553 | 94.758 | -6.81% | 10/10 |
| Full image copy | confirmation | 3.203 | 2.785 | -11.63% | 7/7 |
| Full image copy | holdout | 3.326 | 2.896 | -11.63% | 9/9 |

A separate build timed the skinning function after it selected the recipe. It charged rigid and weighted work separately, including repeated calls for deferred fields. The fixed instrumentation and placement can affect inlining. Calls and milliseconds are per pass over the entire set.

| Stage | Set | Calls | Baseline ms | Release ms | Paired change | Faster pairs |
| --- | --- | --- | --- | --- | --- | --- |
| Rigid transforms | selection | 595 | 23.357 | 15.689 | -31.90% | 10/10 |
| Weighted skinning | selection | 51 | 9.121 | 8.902 | -1.27% | 7/10 |
| Rigid transforms | holdout | 800 | 27.098 | 18.237 | -32.14% | 10/10 |
| Weighted skinning | holdout | 54 | 7.945 | 7.627 | -3.78% | 8/10 |

## Geometry decisions

A matrix inventory, taken before the job could reuse its input span, found a pure translation in 149 of 422 selection objects, 138 of 433 confirmation objects and 160 of 541 holdout objects. Identity matrices accounted for another 6, 1 and 3 respectively. On the holdout, pure translations covered 74,234 vertices. The release checks the entire linear basis and the existing arithmetic bounds. For a qualifying position it computes each original coordinate plus W times the translation, retaining the fallback for exceptional inputs. For a qualifying direction it skips the identity dot products and performs the original normalization. The archived PS3 Ghidra listing places the inverse-square-root estimate at 0x2ce4 and interpolation at 0x2cf0.

Weighted transforms preserve the order of the cyclic dot products. Finite intermediates can carry either zero sign until output. Each published component has the original SPU zero representation. A zero-weight bone index still passes through the same range check.

The first combined build reduced instructions but its median whole-job CPU changed by +0.24% on confirmation and +1.39% on the holdout. That result prompted the matrix inventory and field-level translation experiment. A crossover then randomized arm order on every pass. The next table gives median paired time changes against the same 42b2db9 build. The weighted-only cohort contains all 25 admitted weighted jobs in the holdout. This cohort is small.

| Set | Rigid matrix changes | Matrix + weighted changes | Complete candidate |
| --- | --- | --- | --- |
| Selection | -5.79% | -5.97% | -6.81% |
| Confirmation | -8.57% | -8.48% | -8.94% |
| Weighted only | -0.56% | -1.31% | -0.80% |

The complete candidate had the lowest median whole-job CPU time on both mixed sets. The matrix-plus-weighted alternative was marginally faster on the 25-job weighted subset. The release uses the complete candidate.

## Full SPURS image copy

The full-copy path receives 59,008 bytes for image 41. It loads two consecutive 64-byte NEON groups before storing them and repeats 461 times. The SDK still decides whether the image requires a full copy or a 640-byte suffix. Every captured descriptor has the same full image length, so a second set alone gives little information about cache sensitivity. A separate replay rotated four destinations with one image source, then 32 destinations with 16 equivalent source buffers. The baseline-only control used the same implementation in both arms.

| Destinations | Sources | Comparison | Baseline ms | Candidate ms | Paired change | Faster pairs |
| --- | --- | --- | --- | --- | --- | --- |
| 4 | 1 | Baseline-only control | 3.157 | 3.152 | -0.72% | 6/9 |
| 4 | 1 | Two forward cache lines | 3.010 | 2.655 | -13.27% | 9/9 |
| 4 | 1 | Backward fixed copies | 2.983 | 3.158 | +5.36% | 0/9 |
| 32 | 16 | Baseline-only control | 3.261 | 3.323 | +0.21% | 3/9 |
| 32 | 16 | Two forward cache lines | 3.081 | 2.730 | -10.35% | 9/9 |
| 32 | 16 | Backward fixed copies | 3.184 | 3.309 | +4.03% | 0/9 |

The rotating replay checks all bytes after each pair and alternates call order and destination assignment. Each timing measures one transfer. The copy frequency in a live session and the performance of a physical Android memory subsystem remain unmeasured.

## Iterations

Each geometry trial compares with its last retained parent. Advancement at this stage required identical admission and local-store CRCs plus more than 0.1% fewer instructions on each 480-job group. The nine image alternatives each compare directly with the original copy and were also timed. The table gives marginal changes in dynamic instructions. A negative value indicates fewer instructions.

| Trial | Parent | Change | Selection | Confirmation | In release |
| --- | --- | --- | --- | --- | --- |
| r01 | base | Use bounded products to normalize blocks with ordinary squared lengths | -0.611% | -0.705% | yes |
| r02 | r01 | Defer signed-zero repair for directions until normalization | -0.214% | -0.247% | yes |
| r03 | r02 | Reduce weighted input magnitude directly across NEON lanes | -0.108% | -0.089% | no |
| r04 | r02 | Convert unsigned weight bytes with a single finite multiply | -0.087% | -0.058% | no |
| r05 | r02 | Determine active influences directly from packed weight bytes | -0.152% | -0.099% | no |
| r06 | r02 | Repair weighted transform zero signs only at output | -0.414% | -0.347% | yes |
| r07 | r06 | Hoist each rigid field base out of the vertex loop | -0.216% | -0.220% | yes |
| r08 | r07 | Decode the 48-byte object matrix with NEON byte reversals | -0.203% | -0.242% | yes |
| r09 | base | Expose the full image length as a constant to Bionic memcpy | +0.013% | +0.013% | no |
| r10 | base | Inline a fixed-size full image copy through the compiler | -1.197% | -1.197% | no |
| r11 | base | Move one cache line with paired NEON structure loads and stores | -0.323% | -0.323% | no |
| r12 | base | Load two full cache lines before storing either line | -37.535% | -37.535% | yes |
| r13 | base | Use a 256-byte fixed-copy loop and a 128-byte tail | -31.266% | -31.266% | no |
| r14 | base | Use streaming stores for full-image cache lines | +98.924% | +98.924% | no |
| r15 | base | Pipeline 128-byte copies with bounded source prefetch | +18.189% | +18.189% | no |
| r16 | base | Copy the image backwards in 128-byte groups | -25.091% | -25.091% | no |
| r17 | base | Split the full copy into page-sized Bionic transfers | +5.193% | +5.193% | no |
| r18 | r08 | Validate all four bone-index vectors with one horizontal maximum | -0.105% | -0.071% | no |
| r19 | r08 | Compare repeated influence blocks with four NEON XORs | +0.005% | +0.019% | no |
| r20 | r08 | Broadcast a single palette coefficient for uniform bone-index lanes | -0.011% | -0.039% | no |
| r21 | r08 | Use finite byte weights and detect contributing lanes before conversion | -0.246% | -0.163% | yes |
| r22 | r21 | Clear signed zero with a magnitude test on the result bits | +2.180% | +2.041% | no |
| r23 | r21 | Unroll rigid and weighted codec signature validation | +0.000% | +0.000% | no |
| r24 | r21 | Specialize the weighted vertex transform for all four semantics | -0.085% | -0.038% | no |
| r25 | r21 | Fully unroll the four component bounds for rigid positions | +0.000% | +0.000% | no |
| r26 | r21 | Unroll the rigid object loop for two complete vertex blocks | -0.157% | -0.145% | yes |
| r27 | r26 | Apply only the translation term to bounded rigid positions with an identity basis | +0.541% | +0.624% | no |
| r28 | r26 | Normalize bounded identity-basis directions without applying the identity matrix | -0.210% | -0.231% | yes |
| r29 | r28 | Dispatch translation-only position blocks once per field | -0.452% | -0.396% | yes |

## Correctness and package

The comparator replayed baseline and release independently. For each of 19,508 jobs it compared the admission byte and all 262,144 local-store bytes. Both admitted 18,487 jobs. The 5,113,924,660-byte stream matched byte for byte and had SHA-256 `7db32f9991d7e020f22acbe83be5cf7e40ad49b925453f17c580b6e506d83a24`. Image staging also matched the reference on the complete descriptor corpus, with its guarded source and both destination regions checked.

The original full skin producer matched on 19,399 captured jobs. The weighted kernel compared 640,000 component words. Rigid tests covered all tail masks, signed zeros, subnormal square underflow and values crossing the admitted bound. Translation tests varied W and verified that rejection leaves the input untouched. Image-copy guard tests covered the exact image and its neighboring lengths, two image IDs and independent source/destination offsets. The desktop AVX2 skin test also passed.

The single debug APK is in `analysis/android-mobile-cpu/eu100-skin-image-after-42b2db9/Buzz-EU100-mobile-cpu-debug.apk`. SHA-256 is `ce22d68fd46539e0a83508ad03b5610fea662dd0439cc7cfa409d8dae319aa29` and the AArch64 library build ID is `df2721d2af7267f53748b40049c75b421b8e5144`. Package verification covered v2 signing, the debug certificate, ZIP integrity and alignment, ELF load alignment and all 11 JNI/SDL exports. Only libmain.so differs among the 16 entries compared with the preceding APK. Input manifests, trial patches, harnesses and raw per-pass results are retained locally in the adjacent `replay` directory.
