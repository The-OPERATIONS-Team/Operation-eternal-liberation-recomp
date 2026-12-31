# 09f. SPURS work distribution at 0x2871a0

## What the guest submits

In NPUB31347 sub_286cb8, the PPU appends descriptor addresses to the command list at 0x286fb8 and 0x287088, advances its cursor and calls sub_b34374. The final kick is followed by the event wait described in 09e. The static path allows a conditional final descriptor.

In a separate instrumented build record QPC at both calls after the append. Read the descriptor address and the program EA in its first doubleword. Re-read the list before the final kick, record SPU body entry and exit times and match the next reloc_run_0 signal. In 384 DUMMY intervals, all 12,288 individually recorded appends matched the final 32 descriptors by index, address and program. The busiest thread used 88,807 of 131,072 records.

| Program | Commands per list | Matched body starts |
| --- | ---: | ---: |
| c91780 | 7 in 327 lists, 8 in 57 lists | 2,745 |
| ca3480 | 32 in all 384 lists | 12,288 |

Count relocated variants by the same image EA. All 384 windows between consecutive chain signals had the expected counts. c1eb80 was active on these workers but absent from this list. Do not attribute it to this chain on timing alone. The trace identifies the batch, without mapping an individual descriptor to a specific worker.

## Worker timing

| Interval in microseconds | Mean | Median | P95 |
| --- | ---: | ---: | ---: |
| First ca3480 append marker to final kick | 11.06 | 10.10 | 17.20 |
| First append marker to first ca3480 entry | 186.45 | 181.45 | 250.30 |
| Final kick to last c91780 exit | 188.47 | 174.35 | 315.70 |
| First ca3480 entry to last exit | 119.17 | 110.35 | 169.30 |
| First to last worker finishing ca3480 | 11.22 | 6.50 | 33.30 |
| Last ca3480 exit to completion signal | 23.55 | 22.60 | 38.40 |

Two, three, four and five workers participated in 25, 88, 163 and 108 batches respectively. All five workers finished last in different batches. Task counts vary but the finish spread is small. Preserve dynamic scheduling. The initial 186.45 microseconds includes overlapping work and guest dependencies. It is not a measurement of idle queue time. The experiment records elapsed intervals, including preemption.

## Verification cache experiment

SPU workers concurrently use the unsynchronized g_jobfp replacement cursor and cache entries. Test worker-local storage and a 256-bucket index over the same 128 slots. Preserve the complete 300-byte fingerprint check, LS identity, base, positive and negative semantics and round-robin replacement within each worker. A synthetic 200,000-case differential test with two local stores and varied bases and bytes matched the original sequential verifier. It cannot establish concurrent correctness of the original. No changes to job order, DMA or flag handling.

## Decision

Keep the [indexed cache experiment](09f-Job-cache.patch) out of Release. It applies to 873869d. The temporary timing wrapper and counters are excluded. The original shared-cache race remains a separate correctness concern. Investigate isolating the cache without adding an index, including multithreaded tests before deployment.

Windows x64 Release, DUMMY flight, 2x rendering, 240 FPS ceiling and GPU MLAA. After tracing, alternate original and candidate in ABBA BAAB order at 128-flip boundaries. Require 128 successful GPU passes per block, mean render time between 2.7 and 5 ms, and no interval of 100 ms or more. No full foreground cycle was available. The following five background cycles (blocks 72–111) are exploratory only. Skip six initial intervals per block for timing, giving 2,440 intervals per variant. CPU uses complete blocks. Times are milliseconds.

| Mode | Mean | FPS | Median | P95 | P99 | FIFO render | Empty FIFO wait | CPU cores |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Shared | 14.0718 | 71.06 | 13.9976 | 16.1127 | 17.3101 | 3.3774 | 9.0848 | 3.4521 |
| Worker-local indexed | 14.1644 | 70.60 | 14.1176 | 16.0425 | 17.2242 | 3.3883 | 9.1629 | 3.5577 |

Mean differences were +0.0961, -0.1006, -0.2152, +0.4805 and +0.2023 ms. The candidate averaged 0.0926 ms slower and consumed more CPU. There is no evidence to enable it for performance.

Next, correlate the first ca3480 entry with the preceding task on each worker and with the SPURS command fetch, distinguishing dispatch overhead from work already in progress.
