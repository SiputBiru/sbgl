# Voxel terrain-band early-out: M1 Pro

The campaign used Release builds on an Apple M1 Pro with the Vulkan SDK
1.4.370.0 KosmicKrisp driver, a 2560×1440 drawable, 256 slots, chunk radius 3,
seed 42, and the reverse camera path. Generation was uncapped.

KosmicKrisp's compute timestamps did not resolve individual stages. A separate
instrumented build ended and submitted the compute command buffer at each
stage boundary and waited on a dedicated fence. The measured drain overhead
(0.08–0.14 ms) was subtracted from the attribution. The initial batched frame
generated 196 chunks; generation accounted for a median 13.95 ms, roughly
70–80% of the generation block.

The shipped change evaluates the height taper first and skips noise when a
conservative upper bound on density cannot pass the threshold. Paired runs
alternated variant order. The table shows instrumented GPU measurements;
these are separate from shipping CPU frame times and image-acquisition waits.

| Metric | Baseline | Early-out | Ratio |
| --- | ---: | ---: | ---: |
| Startup GPU completion interval | 19.29 ms | 12.05 ms | 0.68× |
| Crossing GPU completion interval | 4.57 ms | 3.39 ms | 0.73× |
| Steady GPU completion interval | | | 0.99× |
| Startup generation phase | 11.12 ms | 4.91 ms | 0.44× |
| Crossing generation phase | 1.62 ms | 0.79 ms | 0.48× |

A separate mask-stride reduction from 65536 to 32768 bytes was rejected
(0.91× generation time, 1.04× total generation-block time).

The final occupancy mask digest was `0x9c80c033ef4b670b` in all six runs.
Per-slot instance multisets, AABBs and counters matched, including a 510-frame
comparison. Both staging modes ran cleanly with synchronization validation.
Rendered comparisons at identical poses found zero sky/terrain classification
differences. The 600 image pairs fell within the atomic mesher's repeat-run
variation (permutation p = 0.23); some same-build comparisons differed by
roughly 3700 pixels. A separate earlier scheduler comparison at `22902e8`
measured up to 1700 differing pixels within a mode and 1709 across modes.
