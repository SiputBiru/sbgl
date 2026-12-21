# Opt-in cached-column voxel meshing

Run `./build/examples/voxel3D_main --voxel-meshing cached-columns` to enable
the new path. The default remains `cubes`. Cached columns use batched
generation, reserve 24 MiB more GPU buffer memory at 256 slots, and issue
separate indirect commands for each chunk's interior and horizontal borders.
Partly covered sides retain their original quad and ambient-occlusion endpoints.

## Correctness

`voxel_cached_mesh_test` uses synthetic GPU masks with partial overlap,
horizontal and vertical neighbors, unloads, and a recycled slot. It checks
face records, dirty mesh parts, indirect counts and offsets, and repeatability.
`voxel_generation_band_test` checks the production CPU skip predicate against
the unskipped GPU generator around the current terrain band.

The port and the prior whole-side prototype matched byte for byte in color
and depth at startup and all 60 moving poses on the reverse path. The cube
control likewise matched its scratch reference. The earlier differences
between whole sides and cubes remain (one coverage pixel in one pose, and
some edge color differences).

## Release A/B

Apple M1 Pro / KosmicKrisp, 2560×1440, reverse trajectory, uncapped generation.
Five alternating pairs per recipe from one instrumented copy of the port;
capture was disabled during timing. The normal and FIFO recipes used
90 warmup, 240 stationary, and 60 moving frames. The completion-drain
recipe used 30 warmup, 20 stationary, and 60 moving frames, with a fence
wait before presentation. Instrumentation is outside the shipping tree.

Values below are medians of the five per-run statistics, in milliseconds.
Steady phases generated no chunks; crossings are the six moving frames
that generated chunks.

| Recipe | Measurement | Cubes | Cached columns |
|---|---|---:|---:|
| Drain | Startup submit-to-fence | 23.927 | 16.661 |
| Drain | Crossing submit-to-fence median | 5.613 | 3.367 |
| IMMEDIATE | Steady GPU render median | 1.645 | 1.371 |
| IMMEDIATE | Steady CPU frame p95 | 6.571 | 6.817 |
| IMMEDIATE | Steady acquire / fence p95 | 5.376 / 3.004 | 5.808 / 2.890 |
| IMMEDIATE | Steady CPU p95 excluding both waits | 0.559 | 0.669 |
| IMMEDIATE | Crossing CPU frame p95 | 6.362 | 6.240 |
| IMMEDIATE | Crossing acquire / fence p95 | 4.713 / 3.205 | 5.338 / 3.565 |
| FIFO | Steady GPU render median | 3.266 | 2.284 |
| FIFO | Steady CPU frame p95 | 9.870 | 9.804 |
| FIFO | Steady acquire / fence p95 | 9.115 / 0.002 | 9.064 / 0.002 |
| FIFO | Steady CPU p95 excluding both waits | 0.991 | 0.993 |

Startup and crossing completion improved in all five pairs (paired median
reductions of 22.8% and 28.9%). Steady GPU rendering improved in all five
pairs under both presentation modes. Normal CPU frame tails were mixed;
FIFO steady CPU p95 was essentially flat. These results support keeping
the mode opt-in.

## Exposed spans for terrain fly-throughs

`./build/examples/voxel3D_main --voxel-meshing cached-spans` emits only the
exposed vertical spans of partly covered sides. The existing `cached-columns`
option retains whole sides; `cubes` remains the default.

The span path matched the earlier scratch prototype at ten reverse-path
poses, byte for byte in both color and depth. A separate fixed fly-through
moved from X = −106 to 194 at Y = 146, Z = −998, crossing solid terrain
between X = −88 and 176. At its midpoint, whole sides filled the view
with terrain while spans exposed the hollow interior. The synthetic GPU test
also checks that a covered section between two exposed spans emits no quad.

Five alternating, capture-free runs per mode measured the same fly-through
at 2560×1440 with IMMEDIATE presentation. The table excludes the one moving
frame that generated chunks and shows medians of per-run measurements.

| Phase | Measurement (ms) | Whole sides | Exposed spans |
|---|---|---:|---:|
| Inside | GPU render median | 1.611 | 1.308 |
| Inside | CPU frame p95 | 11.476 | 10.075 |
| Outside | GPU render median | 1.459 | 1.404 |
| Outside | CPU frame p95 | 7.177 | 10.487 |

Inside GPU render time improved in four of five pairs. Outside CPU p95
got worse in four of five, based on just eight outside frames per run.
The fly-through confirms the visual behavior and does not establish an
overall FPS gain.
