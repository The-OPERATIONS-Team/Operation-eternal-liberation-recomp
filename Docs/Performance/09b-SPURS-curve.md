# 09b. SPURS curve lookup in spu_job_c1b200

## Profile and scope

In the Windows NPUB31347 DUMMY sample used for 09a, 2,098 in-image samples landed in spu_job_c1b200. The COFF label table maps the dominant host cluster to the SPU routine beginning at 0x73b8. It normalizes an input, searches byte breakpoints in three steps and interpolates adjacent values. It reads local store without issuing DMA or writing the queue. The surrounding job still handles SPURS synchronization.

The 14,672-byte image at guest 0xc1b200 matched the game/spu_lifts.csv digest and reproduced the original generated C. Test the block dispatch generator on this job. Reducing address-taken labels from 3,668 to 263 lets Clang optimize across guest instruction boundaries. An indirect resume without a sparse entry goes back to the full body at the normalized PC. This experiment retains the guest arithmetic and avoids a hand-written approximation.

## Differential test

Build the updated spu-lift, pass the original job image with the name spu_job_c1b200 and --raw 0x4c00 0x4c00, and save as spu_body_spu_job_c1b200.c in the generated directory. Compile tests/test-spu-curve.c with Clang 22, -O2 -march=x86-64-v3 and that include directory, with assertions enabled.

Start both paths at the curve entry with identical register contents, compare all 128 registers and the return PC. Include ordinary floats, arbitrary float bit patterns, ordered and random tables, wrapping addresses and relocated PCs. Case 45495 initially returned two different NaN payloads (0x7ffb683c and 0x7fc98130). Fall back at entry if any lane of r4 or r5 is nonfinite. All 100,000 cases then matched. This does not verify every path through the surrounding job or multiplayer.

## Timing

Use the same foreground DUMMY flight protocol as 09a with PPU caching on in both modes. Alternate full and sparse bodies in ABBA BAAB order every 128 flips, selecting the body on job entry. Use 2x scale, 240 FPS cap and Vulkan MLAA. Keep complete foreground cycles with 128 successful MLAA passes per block, mean render time between 2.7 and 5 ms and no interval of 100 ms or more. Drop the first six intervals per block for timing. Measure process CPU over full blocks.

## Decision

Keep full dispatch. The [experimental patch](09b-SPURS-curve.patch) contains the generator change and differential test for reproduction on 9801765. Apply with git apply in a disposable checkout before following the test instructions. The timing harness used a separate temporary wrapper and is excluded from the patch.

Five complete cycles (blocks 72–111) yielded 2,440 intervals per mode. Times are milliseconds.

| Dispatch | Mean | Median | P95 | P99 | FPS | FIFO render | Empty FIFO wait | CPU cores |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Full | 13.7730 | 13.7029 | 15.5708 | 16.9947 | 72.61 | 3.4790 | 8.7067 | 3.5175 |
| Sparse | 13.8028 | 13.7719 | 15.4782 | 16.2796 | 72.45 | 3.4729 | 8.7294 | 3.4763 |

Sparse minus full mean intervals by cycle were +0.1161, -0.1325, +0.4758, +0.1212 and -0.4317 ms. The pooled P99 fell by 0.7151 ms but mean throughput did not improve consistently. A single flight cannot establish a repeatable tail benefit. Restore the generator, verify the generated C against the original byte for byte and rebuild Release. No configuration change is required.

For 09c measure the time between job completion and the waiting PPU resuming before replacing more SPU code. The sample count alone cannot show whether a worker delays presentation.
