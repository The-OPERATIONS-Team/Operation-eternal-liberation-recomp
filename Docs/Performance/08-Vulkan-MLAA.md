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

The mean fell 2.873 ms (31.7%). The longest GPU interval at 11659 included zero measured acquire wait. Its cause is unresolved. Keep this mode experimental pending flight, long multiplayer sessions and other render scales. No claim of visual parity with the original SPU output or improvement in worst-case latency is made.
