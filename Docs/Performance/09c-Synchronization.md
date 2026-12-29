# 09c. SPU notifications and RSX label waits

## Separate the waits

Profile NPUB31347 DUMMY on Windows x64 with 2x scale, 240 FPS cap and both MLAA options enabled. In a temporary build record QPC before and after PPU condition-variable sleeps and immediately before notifications. Match successful returns to the latest notification on the same condition variable during that sleep, separating SPU event flags from PPU notifications. Multiple signals can make the last-signal estimate shorter than the time from the first signal. This measures a return from a Windows wait, including lock reacquisition. It does not time the final SPU instruction or prove all waits delay presentation.

Across 1,280 foreground flight intervals ending at flip 7,040 (14.865 ms mean), the main PPU thread returned from 21,660 waits matched to SPU flag notifications. It spent 3.7523 ms per frame in these waits. Only 0.1558 ms per frame elapsed after notification, with median 8.2 microseconds and P95 15.9 microseconds per return. Most of this wait precedes the signal. Avoid changing SPU reservations, flag semantics or worker priorities.

A second PPU thread made 5,038 syscall 141 requests for 100 microseconds at 0x842e84. It spent 1.9971 ms per frame sleeping, 1.6035 ms over the requested total. Its wait can overlap work on other threads. These numbers cannot be added to the main PPU time.

## Experiment

In sub_842e24 the guest sends a backend release for label 255 via sub_94f408, flushes commands and compares the label with its sequence. It sleeps and repeats the load until they match. In the candidate, restrict WaitOnAddress to the observed LR, sleep length and label pointer. Compare the guest load from r0 in big-endian memory order. A release before parking changes the compared value. After storing the label, the FIFO worker wakes waiters. A 1 ms timeout or spurious return leads back to the guest comparison. No sequence is fabricated. Other wait sites keep the original timer.

## Live comparison

Alternate the original timer and the candidate at 128-flip boundaries in ABBA BAAB order. Log candidate entries per block. Both modes share the notification after label writes. Use complete foreground DUMMY cycles with all 128 GPU MLAA passes per block, mean FIFO render time between 2.7 and 5 ms and no interval of 100 ms or longer. Skip six initial intervals per block for timing and use whole blocks for CPU cost. Times are milliseconds.

Five complete cycles (blocks 104–143) yielded 2,440 retained intervals per mode. The candidate path ran 5,510 times across the timed blocks including warmup.

| Wait | Mean | FPS | Median | P95 | P99 | FIFO render | Empty FIFO wait | CPU cores |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Timer | 13.9755 | 71.55 | 13.9017 | 15.6096 | 16.4154 | 3.5412 | 8.8668 | 3.4800 |
| Label | 14.1307 | 70.77 | 14.0592 | 15.7588 | 16.5874 | 3.5727 | 8.9518 | 3.4985 |

## Decision

Keep the timer. The [experimental patch](09c-Label-wait.patch) is for reproduction on 5c4cb4a only. The test wrapper and counters were temporary. Candidate minus timer mean times were +0.1415, +0.1988, +0.3854, +0.1753 and -0.1246 ms. The candidate lost four of five cycles and raised mean interval by 1.11%. The first cycle's CPU reduction did not persist. The large observed timer overshoot therefore does not translate directly into recoverable frame time.

Next, trace work before the SPU flag notification. Correlate the main PPU wait site and flag bit with the issuing worker and its job entry, separating queue delay from work inside the job. Avoid inferring the critical path from aggregate SPU sample counts.
