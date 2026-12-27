# Main menu baseline before stage 08

2026-12-27, ACI-CN-Dev c0138c7, NPUB31347, Windows x64 Release, Ryzen 9 8945HX. Online Co-op highlighted in the foreground, rotating aircraft background, no dialogs. Render scale 2x, mailbox, 240 FPS limit, 16x anisotropic filtering, FPS display and OEL debug enabled.

A temporary build recorded QPC intervals at the existing GCM flip counter and buffered FIFO counters in blocks of 128. Each block end sampled process kernel plus user time and foreground ownership. Exclude startup and the interval around focus loss. FPS is 1000 divided by mean flip interval. It measures game output, not physical display refresh. CPU cores are process CPU seconds per elapsed second.

The local configuration omitted both SPU_MLAA and RSX_WB. Under ppu_mlaa_has_input in gen/ppu_rt.c this disables SPU MLAA. The stage 07 measurements used active MLAA and an earlier build. Do not attribute the difference between runs to an optimization.

## Results

Intervals 13441 through 23680, 63.614 seconds, all 80 block endpoints in the foreground. Median uses the two central values. Percentiles use the sorted sample at zero-based index floor(p * N).

| Frames | Mean ms | Median ms | P95 ms | P99 ms | Max ms | FPS | CPU cores |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10240 | 6.2123 | 6.2160 | 7.4533 | 8.0502 | 10.5435 | 160.97 | 3.156 |

Four consecutive 2560-frame windows averaged 158.13, 162.61, 161.12 and 162.09 FPS. An earlier 4096-frame foreground sample averaged 162.29 FPS with two intervals over 16.67 ms, including a 28.71 ms outlier. Neither occurred in the longer sample.

| Mean milliseconds | FIFO game wait | FIFO render | Flip pending wait | Acquire | JTS |
| --- | ---: | ---: | ---: | ---: | ---: |
| All | 2.5131 | 2.1913 | 0.8819 | 0.0003 | 0.0000 |
| Slowest 103 intervals | 3.8713 | 2.4732 | 0.9875 | 0.0000 | 0.0000 |

These counters cover parts of the FIFO loop. Game wait includes scheduler sleeps and yields while waiting for work. Render measures command processing on the host. Flip pending includes waits while a flip is queued. None directly measures GPU execution time.

Next profile command production, queue wakeups and flip pacing separately. Game wait accounts for the largest increase on slow frames. Acquire is negligible here. Evaluate compute MLAA against a separate baseline with valid writeback and SPU MLAA enabled. No flight or multiplayer measurements were taken.

## Repeat with SPU MLAA forced on

Same revision, menu selection, maximized window and video settings. Only SPU_MLAA = 1 changed in the local configuration. RSX_WB remained unset. The second timing build also counted traced MLAA submissions and their final return codes. All 40,960 submissions returned success across 10,240 intervals, averaging four per frame. This verifies submission activity. With render target writeback disabled, the test does not establish that MLAA received current pixels or changed the displayed image.

Intervals 9217 through 19456 took 93.022 seconds. All 80 block endpoints were in the foreground. Four consecutive windows averaged 109.34, 109.94, 109.96 and 111.10 FPS.

| Metric | Default off | Forced on |
| --- | ---: | ---: |
| FPS | 160.97 | 110.08 |
| Mean ms | 6.2123 | 9.0842 |
| Median ms | 6.2160 | 9.0193 |
| P95 ms | 7.4533 | 10.6003 |
| P99 ms | 8.0502 | 11.5607 |
| Max ms | 10.5435 | 34.3144 |
| Process CPU cores | 3.156 | 4.174 |
| CPU ms per frame across all threads | 19.61 | 37.91 |

| Mean milliseconds | FIFO game wait | FIFO render | Flip pending wait | Acquire | JTS |
| --- | ---: | ---: | ---: | ---: | ---: |
| All | 0.4853 | 2.4507 | 0.6452 | 4.8506 | 0.0000 |
| Slowest 103 intervals | 1.8880 | 2.6115 | 0.9053 | 5.8137 | 0.0000 |

Frame 12801 was the only interval above 16.67 ms. It followed a block flush and recorded 4.03 ms of acquire wait. The cause of the spike is unresolved. It remains in all statistics.

In these separate runs, mean frame time increased by 2.872 ms (+46.23%) and FPS fell by 31.61%. Acquire became the largest recorded wait, while game wait fell by about 2.03 ms. The entire acquire interval cannot be counted as recoverable time. Verify the input and output images before evaluating a replacement MLAA pass. The local exports are Build/Temp/menu-c0138c7.csv and Build/Temp/menu-c0138c7-mlaa.csv.
