# 09e. SPURS chain submission and c62580 local-store clear

## Static analysis

For NPUB31347, sub_21d890 calls sub_21d348, then issues syscall 85 at 0x21d8c4 with mask 1 and mode 17. LR at the wait is 0x21d8ac. The helper appends a jump command to the list at object offset 16, increments the cursor at offset 20 and calls the SPURS module via sub_b34374. After the wait the guest resets the cursor to three, restores the list entries and calls sub_b34334. Preserve the sequence and the event flag.

To distinguish the seven calls, instrument the kick at 0x21d384, read the saved caller LR from the outer frame and record the list cursor. Match it to the subsequent flag wait and reloc_run_0 notification before the next kick. The kick is a publication point for the list, not a per-job enqueue timestamp. A worker entering c62580 after a kick may have other dependencies.

## Candidate

The 09a host samples mapped through the matching COFF label-table offsets show a cluster in the 0x6740–0x677f region of spu_job_c62580. At 0x6750 the lifted code subtracts 128 from r9 in all lanes, stores eight copies of r11, advances r4 and r8 and branches until lane zero is clear. Test a bulk memset only when the exact instruction sequence matches, the first address agrees with r8, r11 is zero, the count is a positive multiple of 128 and the aligned span fits in local storage. Update every lane of the three affected registers. Preserve the original loop and all interior labels for other cases. Do not change DMA, scheduling, signaling or other job images.

The synthetic test compares 4,096 executions against the original lifted instructions, checking the PC, all registers and every byte of the 256 KiB local store. Include nonzero fill, wraparound, different first destination, interior entry and a mismatched instruction signature. All cases passed.

## Measured chain order

In DUMMY flight, 384 traced intervals produced 2,688 kicks, 2,688 waits and 2,688 reloc_run_0 signals. The busiest thread used 61,403 of 131,072 records. Group the 13,056 c62580 body starts by consecutive completion signals, including starts before the final kick. The six caller LRs form seven slots. Wait is mean milliseconds between the PPU entering the condition-variable wait and the SPU setting the flag, excluding wake latency.

| Slot in trace | Caller LR | Mean list cursor | Mean wait | c62580 starts |
| --- | --- | ---: | ---: | ---: |
| 1 | 0x47b274 | 14.77 | 0.21832 | 0 |
| 2 | 0x479934 | 24 | 0.18055 | 0 |
| 3 | 0x5faffc | 21 | 0.25945 | 17 |
| 4 | 0x2871a0 | 43 | 0.31872 | 0 |
| 5 | 0x2641c8 | 5 | 0.07015 | 0 |
| 6 | 0x7c1608 | 7.29 | 0.25331 | 0 |
| 7 | 0x5faffc | 21 | 0.26732 | 17 |

The two c62580 batches account for 0.52677 ms of the 1.56782 ms summed wait. In slots 3 and 7, respectively, an average of 1.15 and 1.12 bodies started before the final kick. The last observed c62580 exit preceded the flag by 31.45 and 29.39 microseconds on average. No observed exit in these batches extended past its signal. This establishes timing and order, not the dependency of every item in the command list. Moving or removing the wait would require separate correctness evidence.

## Timing protocol

Windows x64 Release, 2x rendering, 240 FPS limit and GPU MLAA. After the trace, disable worker logging and alternate original and bulk clear every 128 flips in ABBA BAAB order. Keep complete foreground cycles with 128 successful GPU passes per block, mean render time between 2.7 and 5 ms and no interval of 100 ms or longer. Exclude six initial intervals per block from timing. CPU uses full blocks. The temporary mode check at loop entry adds overhead to the original path. The harness measures the whole frame without a per-clear hit counter.

## Decision

Keep the original loop. Five complete foreground cycles (blocks 64–103) yielded 2,440 intervals per variant. Times are milliseconds.

| Mode | Mean | FPS | Median | P95 | P99 | FIFO render | Empty FIFO wait | CPU cores |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Original | 13.8874 | 72.01 | 13.8447 | 15.5168 | 16.2510 | 3.4401 | 8.8514 | 3.5104 |
| Bulk | 13.8307 | 72.30 | 13.7815 | 15.5758 | 16.5420 | 3.4491 | 8.7861 | 3.5008 |

Bulk minus original per-cycle means were +0.2406, +0.1118, -0.1915, -0.2992 and -0.1452 ms. The pooled mean improvement of 0.0567 ms is small compared with the cycle variation. P99 rose by 0.2910 ms. These results do not demonstrate a reliable improvement.

The [experimental patch](09e-SPU-clear.patch) includes the generator and differential test. Apply to a disposable checkout of 575af09, build spu-lift and run python tests/test-spu-clear.py with the lifter and Clang paths in a developer shell. Timing instrumentation is excluded. The restored generator reproduced the original job source and the experiment used a separate executable.

Next, examine the largest individual wait at 0x2871a0. Record the commands as they enter the list, correlate them with worker start times and distinguish parallel work from the last worker delaying the signal.
