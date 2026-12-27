# 09g. Isolate SPU verification caches

The original job fingerprint table and its replacement cursor were updated without synchronization on multiple SPU workers. A reader could see a slot during replacement. The relocation mismatch hint and lazy body metadata also had unsynchronized writes. This is a source-level race finding. No particular gameplay failure has been attributed to it.

Keep all four caches and the cursor in host thread-local storage. Worker threads no longer share partially populated entries. The immutable body table and guest images remain shared. Keep the existing 128 slots, LS identity, base, complete 300-byte fingerprint, positive and negative lookup rules and replacement order within a thread. No lock spans guest execution. The cost is about 43 KiB of TLS per host thread on x64.

Run python tests/test-spu-job-cache.py CLANG from a Windows developer shell. Eight simultaneous workers use different local stores, deliberately colliding images and three base addresses. Each performs 50,000 rounds with three lookups, testing rejection, acceptance, repeated queries, eviction and separate table and cursor addresses. All 1,200,000 checks passed with Clang 22. Release linked successfully. This synthetic test targets the fingerprint cache and does not cover unrelated mutable state in the emulator.
