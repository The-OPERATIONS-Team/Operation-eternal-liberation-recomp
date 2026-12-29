# 08. Experimental Vulkan compute MLAA

## Selection

For NPUB31347, put the following entries in config.ini and leave RSX_WB blank.

~~~ini
[Optimizations]
SPU_MLAA = 1
VULKAN_MLAA = 1
~~~

SPU_MLAA requests the original game pass. VULKAN_MLAA lets the renderer handle a matching request. Both remain opt-in with the default writeback settings. Clear VULKAN_MLAA and restart to return to the SPU implementation. Clear both entries to restore the default. There is no extra runtime shader compiler dependency.

## Observed path and limits

In the live main menu, the local 1152 by 648 color target at offset 0x2c70000 (EA 0x22870000) was copied in two horizontal pieces, 1024 and 128 pixels wide. The first main-memory destination was 0x30a70280 and the second started 4096 bytes later. The request used identical input and output pointers and a 4608-byte row pitch. The handler at 0x461448 received four jobs and used the label at offset 0x820. Later postprocessing sampled the local surface, including texture unit 0 for the 0x22e70000 target. No subsequent sampling of 0x30a70280 was observed in that trace. The default flip path discards queued blit writebacks when RSX_WB is unset.

The [FIFO handler](../../gen/ppu_rt.c) checks the descriptor and label. The [compute pass](../../rsx/vk_mlaa.inc) checks both blits and the source color version, then copies the scaled local scene into a device-local buffer. The output plane starts immediately after the input. Transfer and compute barriers order reuse, dispatch and copy-back on the graphics queue. The scene is updated before postprocessing and HUD composition. No new CPU readback or blocking queue wait is needed.

The guest label and done word release the guest after recording commands. GPU consumers remain ordered by queue dependencies. This route does not publish filtered pixels into guest RAM. It requires GPU-only image consumption. Explicit writeback, VR, unmatched requests, unsupported queues, allocation failures and incompatible dimensions use the guest path. The first successful pipeline uses one fixed extent per process. Scratch size is eight bytes per scaled pixel (22.78 MiB at 2304 by 1296). Capture replay without PPU callbacks does not reproduce this pass.

## Filter and verification

[mlaa.comp](../../rsx/mlaa.comp) implements a morphological approximation at render resolution. It uses signed luma contrast, searches up to eight pixels in each tangent direction and mixes the strongest corner coverage. Neighbors clamp at the boundary and alpha passes through unchanged. Exact reproduction of the original SPU filter has not been demonstrated.

From the repo root with the Vulkan SDK tools on PATH, rebuild and check the embedded shader with

~~~powershell
glslangValidator -V -Os rsx/mlaa.comp -o Build/Temp/mlaa.spv
spirv-val Build/Temp/mlaa.spv
glslangValidator -V -Os -x rsx/mlaa.comp -o rsx/mlaa_spv.inc
~~~

For a diagnostic build only, call snap_surface_bmp on the same scene surface before the copy and after surf_dst_done, outside the timing window. Run

~~~powershell
python tests/test-vulkan-mlaa.py Build/Temp/ab_in.bmp Build/Temp/ab_out.bmp
~~~

The first floating-point luma version differed from the scalar reference at 67 tested positions. Integer-weight luma removed ambiguous half-contrast decisions. In a new 2304 by 1296 main-menu pair the shader changed 16,492 pixels. All alpha bytes matched. The [scalar test](../../tests/test-vulkan-mlaa.py) checked all changed pixels, the perimeter and every 97th pixel, with zero errors across 54,223 samples at one byte level tolerance per channel. This comparison checks the new algorithm only.

## Main-menu comparison

Use the same NPUB31347 Online Co-op selection, maximized window, 240 FPS cap, 2x render scale, 16x filtering and mailbox presentation as the [baseline](08-Baseline.md). Dismiss notices before starting. The instrumented executable used the local INI settings above. Only the diagnostic build alternated the two paths using the request number divided by 256, repeating SPU, GPU, GPU, SPU, GPU, SPU, SPU, GPU. Count matching requests and successful replacements at 128-flip boundaries. Require one request per frame and foreground ownership at every sampled boundary. Exclude six intervals after each 256-request block begins. Measure process CPU seconds per elapsed second in the aligned 128-frame window fully inside each block. The timing run excludes the two synchronous image dumps.

For fallback verification a standalone stub of the renderer tested the FIFO decision with a wrong count, wrong label, zero or truncated descriptor, wrong extent, wrong pitch/flags, distinct output pointer, renderer rejection and renderer acceptance. Only the accepted case published completion. This test does not exercise real device failure.

The eight cycles started at zero-based request 10240. Every cycle favored the GPU path on mean interval. All sampled foreground checks passed. The local CSV is Build/Temp/menu-08-ab.csv.

| Path | Frames | Mean ms | Median ms | P95 ms | P99 ms | Max ms | FPS | FIFO render ms | Acquire ms | CPU cores |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| SPU | 8000 | 9.0654 | 9.0024 | 10.7418 | 11.7829 | 27.6647 | 110.31 | 2.4918 | 4.7075 | 4.183 |
| Vulkan | 8000 | 6.1925 | 6.1207 | 7.4468 | 8.0715 | 45.6395 | 161.49 | 2.2627 | 0.0000 | 3.203 |

The mean fell 2.873 ms (31.7%). The longest GPU interval at 11659 included zero measured acquire wait. Its cause is unresolved. Keep this mode experimental pending long multiplayer sessions and other render scales. No claim of visual parity with the original SPU output or improvement in worst-case latency is made.

## Flight follow-up: overlapping source surfaces

During a DUMMY test flight with the original stage 08 build (194d3e8), 453 sampled pairs had different color versions. The graphics pipeline existed, but the version check declined the requests. A separate 24.99-second foreground observation of the game flip counter gave 62.46 FPS (16.01 ms mean). This was an external observation, with no matched camera path or in-process timing controls.

The local RSXCAP2 recording rec_1226_132754.rsxc reproduces the source selection error in all 766 frames. On frame 0 the first blit selected the 1152 by 648 surface at 0x22870000, version 463. The second source starts at 0x22871000. Both the scene and an older 256 by 256 surface at the same base contain this address and had been used during the same frame. The old offset lookup took the first matching cache slot, selecting version 211 of the small surface. The 4096-byte offset means column 1024 of row 0 in the scene but row 4 in the small surface. The latter cannot supply 648 rows. No intervening scene rewrite was required to explain the mismatch.

[Source selection](../../rsx/vk_xfer.inc) retains exact matches. Otherwise, sized blits prefer a candidate containing the entire rectangle, ranking by frame and then color version. A partial match still allows the existing clipping path if nothing fits. Unsized memory transfers keep their old lookup behavior. Neither the version guard nor the SPU fallback was removed.

In an isolated diagnostic replay at 2x, both pieces selected the same scene and color version in all 766 frames. Replay lacks the game interrupt, so this test explicitly called rsxd_compute_mlaa after the second blit. All 766 dispatches succeeded. On frame 60 the scalar image check found 171,811 changed pixels, 207,783 checked positions, no mismatches and identical alpha. Run the lookup regression in a developer shell using the following command.

~~~powershell
python tests/test-blit-source.py Build/Temp/clang-22/Library/bin/clang-22.exe
~~~

### Live verification

In a second DUMMY flight, the instrumented Release build used the actual PPU handler with both options enabled and writeback unset. After loading, intervals 16385 through 18176 covered 26.728 seconds. All 14 foreground checkpoints passed and the renderer accepted all 1,792 MLAA requests. No fallback occurred in this sample. The local CSV is Build/Temp/flight-fixed-08.csv.

| FPS | Mean ms | Median ms | P95 ms | P99 ms | Max ms | CPU cores |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 67.05 | 14.915 | 14.878 | 16.912 | 18.084 | 21.162 | 3.436 |

Mean FIFO acquire time was below 0.001 ms, rendering took 3.686 ms, game wait took 9.524 ms and flip pending took 0.852 ms. Game wait includes FIFO scheduling. Profile the producer and wakeup path separately before attributing that time to simulation. The camera path and timing method differed from the earlier flight, so the FPS difference is observational.
