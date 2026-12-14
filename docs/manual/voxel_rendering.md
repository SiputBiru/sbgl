# Voxel Rendering Examples

SBgl contains two voxel examples with different data and rendering paths. Neither should be treated as a measured performance comparison with another engine. The descriptions below reflect the current source implementation.

## Heightmap example

`examples/voxels/voxel_main.c` builds a periodic height field on the CPU, uploads it as a storage buffer, and synthesizes cube geometry in the vertex shader. The height field contains `2048 × 2048` floating-point values. Its CPU construction evaluates six octaves of `stb_perlin_noise3` for each sample.

The example divides the height field into a 2D grid of 32-unit chunks. The default radius is 5, so each frame submits `(2 × 5 + 1)² = 121` instances to a render queue. The vertex shader uses `gl_VertexIndex` to select local cube coordinates and reads heights from the uploaded buffer. The world lookup wraps at 2048 samples, so the terrain is periodic rather than unbounded.

The application can change the radius with the `+` and `-` keys. The radius is clamped to 1 through 50, and the camera far plane is adjusted with it. This changes the submitted grid size quadratically. The example does not perform chunk-level frustum culling or exposed-face meshing.

## 3D voxel example

`examples/voxels/voxel3D_main.c` uses a separate GPU compute pipeline. The default configuration is 256 chunk slots and radius 3. For the current camera position, the update requests a horizontal `7 × 7` area and four vertical layers, for 196 chunk coordinates.

Each chunk represents a `64³` occupancy grid. `voxel_gen.comp` evaluates three-octave noise and sets bits for solid cells. `voxel_mesh.comp` scans vertical columns and packs maximal solid runs into two-word instance descriptors. Each run is later drawn as a stretched cube with all six faces. The mesher's exposure check does not remove enclosed maximal runs because the bottom of each run is adjacent to an empty voxel or the chunk boundary.

The renderer maintains chunk coordinates and use timestamps in a CPU-side slot pool. Instance descriptors, occupancy masks, shell counts, AABBs, and indirect commands use GPU buffers. Culling tests chunk bounding spheres against the view frustum and a distance limit, then writes one indirect command per slot. The draw call submits the full slot capacity, including disabled commands.

Generation and shell extraction are recorded when the camera crosses a chunk boundary. The work is issued on the graphics queue in the current command stream; there is no per-frame generation budget. Culling runs for the configured pool capacity each frame. The implementation has no cached exposed-face mesh, greedy meshing, or per-face occlusion pass.

### Current limits and correctness notes

- `voxel_cull.comp` uses a fixed upper bound of 512 instead of the configured slot capacity. Capacities above 512 are not fully processed; capacities below 512 that are not multiples of 64 can cause out-of-bounds accesses in the final workgroup. The default capacity of 256 avoids these specific bounds cases.
- `voxel_mesh.comp` caps output at 65,536 runs per slot. The atomic count can exceed this cap; output is truncated at the buffer boundary, so high-density chunks need an explicit overflow policy before changing occupancy or capacity assumptions.
- Indirect commands use nonzero `firstInstance` values. The Vulkan backend currently enables `multiDrawIndirect`, but does not enable the `drawIndirectFirstInstance` feature. Feature support and enablement must be corrected before treating this path as portable.
- The current indirect-command telemetry maps a frame slot after its prior fence has completed but before the newly recorded culling commands execute. It therefore reads older slot contents; the counters are not current-frame results unless explicitly attributed to the producing frame.
- The GPU timestamp interval surrounds the render section and does not provide separate generation, meshing, or culling durations. Its boundaries do not guarantee isolated graphics execution because earlier compute work and pipeline dependencies can overlap.

These limitations are documented to describe the source, not to imply that every configuration has been runtime-tested.

## Profiling and improvement direction

Performance bottlenecks have not been established with a GPU capture or controlled benchmark. Useful initial measurements should separate height-field construction, initial 3D population, stationary rendering, and chunk-boundary movement.

For the 3D path, likely experiments include bounding per-frame generation work, emitting only faces adjacent to empty cells using neighboring chunk data, and caching completed chunk geometry. Exposed unit faces can increase geometry compared with long vertical runs, so compare emitted triangles and total stage time. Greedy merging can be evaluated after face visibility and boundary correctness are established.

On unified-memory hardware, memory-access costs still depend on resource placement, access patterns, and synchronization. Discrete-GPU staging recommendations should not be assumed to apply to Apple Silicon without measurement.

Detailed hypotheses, algorithms, implementation options, and benchmark criteria are maintained in the local review artifacts under `.tmp/.reviews/` and are not part of the published documentation set.
