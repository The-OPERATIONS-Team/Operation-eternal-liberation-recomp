# 09d. Matching PPU waits to SPURS jobs

## Method

NPUB31347 DUMMY flight on Windows x64, 2x scale, Vulkan MLAA active and a 240 FPS cap. Record QPC around the condition-variable sleep in event-flag syscalls, including thread, LR, event ID and bit mask. Record the signaling SPU thread immediately after setting the bit, before notification. Match the latest signal inside each wait by exact ID and mask. Use a matching linker map to resolve worker function addresses.

An initial all-dispatch trace filled five worker buffers early due to repeated transitions through spu_run_jc and spu_run_sre_b. Exclude this trace from quantitative results. In the second run, retain SPU body entry and exit intervals starting at local-store PCs at or above 0x4c00, plus all flag notifications. Trace 384 intervals before timing. Each thread has room for 131,072 records.

For each main PPU wait, split elapsed time at entry to the signaling body on the issuing worker. The earlier interval can include other jobs, scheduling and dependencies. The later interval includes time inside the body until the flag write, including any blocking or preemption. Neither interval is a direct measurement of queue residence. A small notifying task can finish a longer chain of work.

## Candidate

The relocated job path verifies an image on resolution and again on execution. Test a 32-byte equality check in jobimg_diff before scalar comparison. Advance by 32 only on exact equality. Keep the original big-endian relocation checks, partial tails and first-mismatch offsets. Compare returned offsets with the original over 200,000 randomized 512-byte buffers with varied bounds, identical regions and changed bytes. All matched.

Use a separate untraced timing window after the trace has been written. Alternate scalar and candidate comparisons in ABBA BAAB order every 128 flips. Include complete foreground cycles with 128 GPU passes per block, mean FIFO render time between 2.7 and 5 ms, and no interval of 100 ms or more. Drop six initial intervals per block for frame statistics and use whole blocks for process CPU. Times are milliseconds.
## Attribution

The second trace had 138,573 records and at most 24,893 records per thread. The game was rendering flight in the background for the trace. Use these data for attribution only. The main thread had 6,505 matched returns, with 3.7289 ms per frame from sleep entry to the matching signal. The separate thread waiting at 0x1e8030d8 is excluded.

| PPU LR | Signaling body | Waits | Before body entry | Inside body until signal | Total |
| --- | --- | ---: | ---: | ---: | ---: |
| 0x21d8ac | reloc_run_0 | 2,688 | 1.6551 | 0.0190 | 1.6741 |
| 0x21df20 | spu_job_c05d00 | 779 | 0.8103 | 0.0026 | 0.8130 |
| 0x211204 | spu_job_c1b200 | 627 | 0.0000 | 0.4842 | 0.4842 |
| 0x22bad4 | spu_job_c2aa00 | 720 | 0.0243 | 0.3657 | 0.3900 |

The 0x21d8ac site waited seven times per frame on flag 0x7037 bit zero in this run. On the signaling worker, earlier bodies overlapping this wait included c62580 (0.3828 ms), cb0f00 (0.1881 ms) and c47380 (0.1462 ms). At 0x21df20, c43c00 (0.3106 ms), c2cf80 (0.2570 ms) and c3f400 (0.1523 ms) dominated the overlap. These are subsets of the table totals. The worker can process unrelated tasks during a wait. Establish dependencies before treating overlaps as potential savings.

## Timing result and decision

The planned foreground criterion was not met. The game remained in the background at all block boundaries in cycles 88–127. Report those five cycles separately as exploratory data only, using the same other filters. Each variant has 2,440 retained intervals.

| Comparison | Mean | Median | P95 | P99 | FPS | FIFO render | Empty FIFO wait | CPU cores |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Scalar | 13.9213 | 13.8412 | 16.2100 | 17.5654 | 71.83 | 3.2651 | 9.0306 | 3.4846 |
| 32 bytes | 13.8033 | 13.7354 | 16.2593 | 17.4953 | 72.45 | 3.2275 | 8.9298 | 3.4732 |

Candidate minus scalar mean time by cycle was +0.1588, +0.0015, -0.3578, +0.0706 and -0.4632 ms. The mean difference was small, only two cycles favored the candidate and render load varied over the flight. Leave Release unchanged. The [isolated change](09d-Image-compare.patch) applies to 6639698 for future experiments. The temporary instrumentation and timing switch are excluded.

For the next stage trace enqueue and dependency edges feeding the seven waits at LR 0x21d8ac, starting with c62580. The 0.0190 ms spent inside the final body is too small to explain the whole wait. Verification at resolution occurs outside the body and needs separate measurement. The 0.6043 ms outside logged bodies on that worker includes omitted scheduler execution and cannot be attributed entirely to queue delay.
