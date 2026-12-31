# 09h. SPU verification lookup after cache isolation

## Implementation

Compare with the thread-local linear verifier in 545a5f5. Both variants use private relocation hints and body metadata. The candidate uses the first image word and LS base to select one of 256 buckets. The header word varies across the 24 JOBCRT images checked in this build. Each bucket has two 64-bit masks whose set bits identify candidate slots. Visit those bits in ascending slot order and compare LS identity, base and all three fingerprint ranges directly. No temporary 300-byte copy is needed on a hit. The index is only a filter. A negative for one EA cannot displace a matching positive elsewhere in the bucket.

A miss keeps the original image and relocation checks. Because only this thread can fill the cache and it just missed, no second duplicate scan is needed. Clear the old index bit before reusing a slot and publish the new bit after populating the fingerprint. The masks cost 4 KiB per host thread plus the bucket field and structure alignment.

## Validation

Run tests/test-spu-job-cache.py with Clang 22. The two synthetic images deliberately share the first word. Their differences lie outside the index key, forcing full comparison and testing collisions under eviction. The test runs eight workers concurrently with independent caches.

Windows x64 Release, NPUB31347 DUMMY, GPU MLAA, 2x rendering and 240 FPS cap. Alternate thread-local linear and indexed caches every 128 flips in ABBA BAAB order. Use foreground cycles only, with 128 successful GPU passes per block, mean render time between 2.7 and 5 ms and no interval of 100 ms or longer. Skip six initial intervals per block for timing, with process CPU over complete blocks. Both caches persist across switches. All time columns are milliseconds.

## Results

Six complete foreground cycles (blocks 80–127) yielded 2,928 retained intervals per variant. The extended worker test also verified that all reused slots appear in exactly the expected bucket.

| Lookup | Mean | FPS | Median | P95 | P99 | FIFO render | Empty FIFO wait | CPU cores |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Linear | 13.9748 | 71.56 | 13.9658 | 15.8298 | 16.5874 | 3.3425 | 9.0725 | 3.5477 |
| Indexed | 13.8911 | 71.99 | 13.8720 | 15.5673 | 16.3230 | 3.3206 | 9.0159 | 3.5031 |

Indexed minus linear mean times by cycle were -0.1045, +0.0788, -0.2679, -0.1256, -0.2226 and +0.1398 ms. Keep the indexed path. Mean interval decreased by 0.60% in this flight. Variation between cycles exceeded the pooled difference, so repeat measurements before extrapolating to other workloads.

A separate QPC microbenchmark used 24 JOBCRT images from the local EBOOT.ELF at LS offset 0x4c00. After priming the caches, alternate eight passes in ABBA BAAB order. With distinct local stores and one million round-robin queries per pass, mean times were 26.63 ns linear and 26.53 ns indexed. With a common store, restore the first 0x160 bytes of each image and repeat 500 queries before switching images, for 1.2 million hits per pass. The means were 42.76 and 19.30 ns including the amortized copy. This second layout exercises repeated fingerprint comparisons at the same base. Neither synthetic result predicts the game's hit distribution.

The control was the thread-safe implementation from 545a5f5. These measurements do not quantify the cost of fixing the original race. The Release build has no measurement toggle. To revert the optimization alone, use the 545a5f5 verifier and test.
