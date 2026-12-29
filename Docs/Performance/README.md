# Frame time optimization plan

See [v0.9.3 integration](Upstream-v0.9.3.md) for changes to PPU lookup, SPU dispatch, MLAA and shader preparation.

Work in increasing order of implementation and validation difficulty. The previous SPU dispatch change is the baseline. A lower number means easier to implement, independent of expected speedup.

| Order | Area | Change to evaluate | Acceptance check | State |
| --- | --- | --- | --- | --- |
| 01 | [SPU scheduling](01-SPU-scheduling.md) | Compare normal and below-normal workers with verified thread priorities | Stable frame time and CPU cost in the same menu | Below normal restored |
| 02 | [SPU polling](02-SPU-polling.md) | Compare complete reservation lines directly during idle detection | Same idle decisions on test streams, no lost wakeups, lower cost | Prototype rejected |
| 03 | [SPU byte shuffles](03-SPU-shuffle.md) | Simplify endian conversions in SHUFB using native lane indices | Compare every selector and overlapping register case against the scalar path | Implemented |
| 04 | [RSX draw setup](04-RSX-draw.md) | Profile descriptor updates and skip identical bindings inside a command buffer | Replay identical frames and check state resets, CPU time and image differences | Implemented |
| 05 | [SPU code generation](05-SPU-codegen.md) | Extend block dispatch to other measured hot jobs individually | Verify continuation PCs, relocation and fallback. Check code size and build time | spu_run_ss prototype rejected |
| 06 | [Texture and vertex uploads](06-Uploads.md) | Reuse unchanged data with explicit invalidation on writes and render target aliases | Check terrain, sprites, missile trails and explosions in replay and live flight | Prototypes rejected |
| 07 | [Native MLAA on CPU](07-MLAA.md) | Translate one measured SPU pass at a time to SIMD | Compare output bytes, borders, pitch, job completion and labels against original SPU work | Three hot loops implemented |
| 08 | [Vulkan compute MLAA](08-Vulkan-MLAA.md) | Keep intermediate data on the GPU where CPU visibility permits | Compare with [baselines](08-Baseline.md), check image output and frame latency | Opt-in, menu and DUMMY flight tested |
| 09a | [PPU dispatch](09a-PPU-dispatch.md) | Cache exact function entries per thread | Test collisions and resume paths, compare DUMMY flight intervals | Implemented, small mean gain |
| 09b | [SPURS curve lookup](09b-SPURS-curve.md) | Compare sparse and full dispatch for spu_job_c1b200 | Register equivalence and DUMMY flight timing | Sparse prototype rejected |
| 09c | [SPU notifications and RSX waits](09c-Synchronization.md) | Measure notification latency and test label 255 wakeups | Compare DUMMY flight timing | Label wait prototype rejected |
| 09d | [SPURS wait attribution](09d-SPURS-waits.md) | Match event flags to worker dispatches and test image comparison | Check mismatch offsets and flight timing | Profiled, candidate unverified in foreground |
| 09e | [SPURS chain submission](09e-SPURS-chain.md) | Identify the seven waits and test c62580 bulk clear | Local-store equivalence and foreground flight | Bulk clear rejected |
| 09f | [SPURS worker distribution](09f-SPURS-distribution.md) | Match 0x2871a0 descriptors and measure worker finish spread | Verify task counts and compare indexed cache | Distribution measured, cache withheld |
| 09g | [SPU cache isolation](09g-SPU-cache.md) | Remove concurrent job verification cache writes | Concurrent eviction and lookup test | Implemented |
| 09h | [SPU cache index](09h-SPU-cache-index.md) | Filter slots before fingerprint comparisons | Collision and eviction tests, foreground flight | Implemented |
| 09i | Native SPURS work | Replace selected hot jobs with host implementations while retaining guest fallback | Verify DMA ordering, reservations, job completion and multiplayer stability | Planned |
| 10 | Flight simulation | Profile high NPC counts and optimize specific AI or physics routines | Compare trajectories, collisions, simulation timing and network behavior | Planned |

## Measurement protocol

- Record build, settings, scene and selection before sampling. Exclude launch, title screen, popups and transitions from main-menu figures.
- Alternate variants in one process. Record frame intervals, median, P95, P99, wait time and process CPU time. Report FPS as 1000 divided by mean milliseconds.
- Profile separately from timing. Per-thread CPU times overlap and cannot be added to obtain frame time.
- Preserve SPU MLAA, simulation speed, rendering fixes and original assets. Keep an existing implementation available for correctness comparisons.
- Use a separate numbered report for each attempted change, including rejected experiments, reproduction, measurements, limitations and rollback instructions.
- Repeat promising results during manual flight. A menu measurement does not establish flight performance.

## Baseline

Commit 1bc329b introduced sparse dispatch for spu_task_a with a full-table fallback. In the NPUB31347 main menu, 4,000 frames per variant yielded 10.470 to 10.024 ms mean and 12.103 to 11.560 ms P95. The synthetic continuation test lives in [test-spu-dispatch.py](../../tests/test-spu-dispatch.py). See also [rendering and MLAA correctness](../Rendering_Fixes.md).
