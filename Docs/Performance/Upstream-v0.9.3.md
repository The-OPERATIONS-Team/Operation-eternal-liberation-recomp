# v0.9.3 integration on ACI-CN-Dev

The merge starts at d312d9a (including PR #2) and imports dc2da47 from main. Their common ancestor is ed4c978. Rebuild the tools before generating the runtime and all SPU bodies. Do not combine old fixed-address bodies with the new SPU dispatch tables.

## Runtime decisions

- Use the upstream PPU page table and retain interior-PC fallback. This supersedes the 09a direct-mapped cache. An aligned LVRX returns zero without touching the next block, including in polling loops.
- Use one lift per SPU job and dispatch through the new relocation bias. Keep 09g/09h thread-local verification and bucket masks. The job-size and bare-image prefix caches are also local to each worker. The old relocation-image table and its miss cache are obsolete.
- Keep the SPU MLAA specialization. The v0.9.3 cold dispatcher can resume at 0x8000 inside the 0x7f48 loop. A normal entry takes the optimized helper and jumps over the original body. An interior resume executes the retained instructions until it leaves the loop or reaches its next iteration.
- Use the upstream background shader preparation option. Leave PrepareShaders blank in [Video] for the default on. Set it to 0 before startup to disable. The executable-specific shader history is under cache next to the executable.
- Store the four HUD stencil fields after the original 17 descriptor fields. Select the corresponding render pass both on demand and in the preparation worker. A new file signature invalidates previous layouts. Include the effective terrain half-texel option and point-size cap in cache compatibility checks. When two keys share a prepared pipeline, both retain its ownership flag.

## Verification on NPUB31347 02.11

Generated 70,330 PPU functions across three modules and lifted 35 SPU inputs. Built game and rsxreplay with Clang 22 on Windows. The PPU vector, SPU shuffle, PPU lookup, SPU cache, blit source, SPU dispatch, AVC2, OEL and MLAA tests passed. The cache test exercises 1.2 million lookups. MLAA compares 1,024 register and local-store inputs per loop.

Replayed the 766-frame DUMMY recording rec_1226_132754.rsxc at 2x. With preparation disabled, recording enabled and cache reuse enabled, the same 48 retained BMP files matched by SHA-256. The final warm replay reported 66 prepared pipelines from 68 records. Records may share a pipeline. The comparison covers retained snapshots only. It does not measure live PPU performance.

## Flight timing

The first merged build used the upstream -fno-inline-functions setting. The pilot confirmed normal gun sights and handling but reported reduced frame rate. The run included other build and replay work. Its five-second flight windows ranged from 56.8 to 67.4 flips/s. This is not a controlled comparison against the previous release.

COFF inspection found out-of-line PPU_LW in 158 translation units and ppu_setcrf_s in 164. Use -finline-hint-functions on generated PPU units to allow explicitly inline helpers while keeping guest entry points separate. Retain -O2 and -fwrapv.

The second build retained the same 2x rendering, 240 FPS cap, SPU MLAA and Vulkan MLAA settings. With compilation and replay stopped, the pilot reported 105–120 FPS in DUMMY flight. Eight successive five-second GCM windows measured 104.6, 109.8, 110.0, 109.0, 108.2, 111.6, 116.4 and 118.8 flips/s. Their arithmetic mean was 111.05 flips/s. This second run also included the cache compatibility change above. The flights were manually controlled, so the improvement cannot be attributed solely to the compiler flag. Multiplayer and VR were not tested in this merge.
