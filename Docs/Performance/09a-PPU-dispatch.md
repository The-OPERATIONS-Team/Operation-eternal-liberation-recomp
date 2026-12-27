# 09a. Flight PPU dispatch

## Why measure this before rewriting SPURS jobs?

In NPUB31347 DUMMY flight on 50c3115, the FIFO spent about 9–10 ms per frame waiting for game commands. This measures an empty queue and includes scheduling delays. It cannot identify a single job responsible for the delay.

A separate Windows x64 sampling build used a matching linker map. Sample the instruction pointer of CPU-active threads, exclude addresses outside the executable and group by nearest function. The busy PPU thread had 224 of 5,419 in-image samples in ppu_lookup_ex (4.13%). SPU workers also showed spu_run_jc, spu_wrch and spu_job_c1b200. Sampling suspends threads briefly, so none of these timings enter the comparison. Sample proportions are not wall-time savings.

## Implementation

The generator emits a sorted immutable entry table. Cache 1,024 exact address/function pairs per thread (16 KiB on x64). Fold high address bits into the word index and compare the entire address before using a non-null function. On collision, run the original binary search. Never cache an interior resume or a miss. Those paths must update resume_pc or the diagnostic address on every call.

Run `python tests/test-ppu-lookup.py clang` in a developer shell to test the emitted routines. The test alternates two colliding keys including zero, resumes inside both functions and rejects unaligned and end addresses.

## Live comparison

In a temporary build switch lookup mode every 128 flips in ABBA BAAB order, A for binary search and B for caching. Use the same process and DUMMY flight, 2x scale, 240 FPS ceiling and Vulkan MLAA. Keep full cycles with foreground ownership at block boundaries, 128 successful GPU passes per block, mean FIFO render time between 2.7 and 5 ms and no interval of 100 ms or more. Drop the first six intervals per block except for process CPU accounting. CPU is process seconds per wall second. All time columns are milliseconds.

Use the four complete qualifying cycles before starting the compiler (blocks 64–95, 1,952 retained frames per variant).

| Variant | Mean | Median | P95 | P99 | FPS | FIFO render | Empty FIFO wait | CPU cores |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Binary search | 14.1625 | 14.1061 | 15.8139 | 16.4838 | 70.61 | 3.5665 | 9.0338 | 3.4261 |
| Cached | 13.9857 | 13.8939 | 15.7358 | 16.6031 | 71.50 | 3.6049 | 8.7894 | 3.5312 |

Mean savings by cycle were 0.3756, 0.2079, 0.1221 and 0.0016 ms. Keep the small throughput improvement (1.25% lower mean interval). The final cycle was effectively tied. P99 rose by 0.1193 ms and process use rose by 0.1051 core. No evidence of less stutter, reduced CPU cost or equivalent gains in other missions. The timing build has an extra mode check. The release build always uses the cache. To revert, remove the cache probe and fill in src/recompile_main.cpp, regenerate ppc_hle.c and rebuild.

The next SPURS experiment should isolate the work in spu_job_c1b200 and compare job outputs before replacing guest instructions.
