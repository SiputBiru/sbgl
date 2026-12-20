# 3D Voxel Benchmark

The `voxel3D_main` example has an opt-in, deterministic benchmark. It measures
startup, a stationary camera, and movement across three chunk boundaries. It
prints a summary and can save the frame-attributed measurements as CSV.
Normal interactive controls are unchanged.

## Build and run

Build the examples in Release mode using the platform setup in the project
README. For example, on macOS with the Vulkan SDK installed:

```sh
cmake -S . -B build-release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DSBGL_BUILD_EXAMPLES=ON \
  -DVULKAN_HEADERS_INSTALL_DIR="$HOME/VulkanSDK/1.4.370.0/macOS"
cmake --build build-release --target voxel3D_main
export VK_DRIVER_FILES="$HOME/VulkanSDK/1.4.370.0/macOS/share/vulkan/icd.d/libkosmickrisp_icd.json"
./build-release/examples/voxel3D_main --benchmark --csv voxel-baseline.csv \
  | tee voxel-baseline.log
```

The CSV path is optional and is **overwritten** if it already exists. The log
includes the GPU selected by Vulkan; record the Git revision, OS, SDK/driver
version, display configuration, power state, build type, and command alongside
the output. Run several times under similar conditions before comparing
changes. The window must remain open at a constant drawable size; resizing or
closing it aborts the benchmark. Do not compare runs with different drawable
sizes, drivers, validation settings, or instrumentation.

Defaults are 90 warmup frames, 180 stationary samples, and 240 moving samples.
They can be changed with `--warmup N`, `--stationary N`, and `--moving N`
(warmup and stationary must be positive; moving must be at least 3, so no
chunk boundary is skipped). `--validation` enables Vulkan validation for a
correctness run. Validation is **off by default in benchmark mode**, including
Debug builds, because it can materially affect timings. A short smoke run is:

```sh
./build-release/examples/voxel3D_main --benchmark \
  --warmup 4 --stationary 6 --moving 12 --validation --csv smoke.csv
```

## Staging modes

`--voxel-staging interleaved|batched` selects how newly generated chunks are
recorded into the GPU command stream. The default is `interleaved`, which
processes every chunk completely (clear, generate, mesh) before moving to the
next one. `batched` groups the work into three per-frame phases: all clears,
then all generation dispatches, then all meshing dispatches, with one barrier
between the phases. Chunks only depend on their own slot, so a single barrier
per phase is sufficient.

Both modes produce the same voxel data. The batched mode reduces the number
of recorded barriers and pipeline binds, which lowers the CPU recording cost
and the GPU completion interval on frames that generate chunks. Frames that
generate no chunks are unaffected.

```sh
./build-release/examples/voxel3D_main --benchmark --voxel-staging batched \
  --csv voxel-batched.csv
```

The mode is recorded in the CSV metadata and in the report line, so paired
comparisons can confirm both variants came from the same binary. Because the
two modes affect only the order in which identical instances are recorded, the
rendered output can differ slightly at chunk seams from run to run. Compare
rendered frames against repeat runs of the same mode before treating a
difference as a mode-specific effect.

## Generation band early-out

The terrain is limited to a vertical band. The height taper is
`smoothstep(-64, 64, y) * (1 - smoothstep(192, 320, y))`, so the taper is zero
below `y = -64` and above `y = 320`. A voxel becomes solid when
`noise * taper > 0.45`, and the fractal noise is bounded by the sum of its
octave weights, `0.5 + 0.25 + 0.125 = 0.875`. The product therefore cannot
reach the threshold once `taper * 0.875 <= 0.45`, and the generation shader
skips the noise evaluation for those voxels.

The early-out is a bound, not an approximation: a skipped voxel would have
failed the density test anyway, so the occupancy mask is bit-identical to the
mask of a build without the early-out. The saved work is the noise
evaluation, which dominates the generation phase on chunks that lie mostly
outside the band.

Most chunks of the initial population are empty, because the band covers only
a small part of the vertical chunk rows. The early-out removes that dead work
from the GPU, which lowers the GPU completion interval of the startup frame
and of the frames that cross a chunk boundary. It does not change the number
of generated chunks, the visible chunks, or the instance counts.

Use the same paired protocol as for any other change: run the pre-change and
the post-change binary alternately, compare the per-frame counters of the CSV
for mismatches, and compare rendered frames at identical poses against repeat
runs of the same build.

The `voxel_generation_band_test` test guards the early-out in CI. It compares
the occupancy mask of the shader against a CPU implementation of the density
test and fails when the shader drops voxels that the density test keeps.

## Workload and interpretation

- The scene uses 256 slots, radius 3, seed 42, and requests a 1280×720 window.
  The report and each CSV row record the actual drawable dimensions, which can
  be larger on high-DPI displays. Presentation and synchronization can affect
  results.
- Frame 0 initializes the chunk population and is reported separately as
  **startup**. The remaining warmup frames are in the CSV but excluded from
  stationary and moving summaries. The report also measures context creation
  and subsequent example setup separately; these wall times can vary with
  driver and shader caches.
- The camera stays at `(0, 400, -800)` during warmup and stationary frames.
  In the moving phase it travels from `x = 0` to `x = 768` in equal
  per-frame steps, maintaining a fixed orientation. It crosses chunk
  boundaries at `x = 256`, `512`, and `768`. The path depends on frame number,
  not elapsed time, so slower hardware sees the same positions and work.
- CPU frame time spans the example loop from just before `BeginCompute` to
  `EndDrawing`. It includes event processing, waiting for a frame slot and
  swapchain image, sample collection, command recording, submission and
  presentation calls. `CPU begin/wait` is the `BeginCompute` interval, not
  fence time alone. The update, cull-recording, and draw/submit intervals are
  CPU wall times, not GPU execution times. The intervals do not account for
  every operation in the loop.
- GPU generation+meshing spans the update's recorded GPU work, including
  clears and barriers; generation and meshing are interleaved per chunk and
  cannot be separated by these markers. Culling and render have their own
  timestamp intervals. The timestamps may include waits and overlap with
  other work; they are **not isolated shader costs** and should be checked
  against a platform GPU capture. The render interval is inside the dynamic
  rendering pass and is not complete GPU frame or presentation time.
- Results are read only after the producing frame slot's fence completes (or
  after device idle at shutdown). A compute-to-host barrier makes indirect
  command counts visible to the CPU. CSV rows match the producing frame's
  generated and active chunks, visible indirect commands, instance counts,
  and timings. Visible counts are the culling output, not a measurement of
  pixels actually drawn.
- Devices may not support the required timestamps, and some drivers may
  return identical endpoints for timestamps inside a compute encoder. Zero or
  identical endpoints are conservatively reported as **unavailable**, not as
  a measured zero. On the tested M1 Pro with Vulkan SDK 1.4.370.0
  KosmicKrisp, render timestamps were available but generation and culling
  timestamps collapsed to identical values. A GPU capture or a driver with
  working per-stage timestamps is needed to evaluate those stages there.

The summary uses the nearest-rank 50th and 95th percentiles and reports the
maximum and the number of available samples. Missing timestamps and counts
remain blank in CSV and are omitted from their summary statistics. A single
run, including a high p95, does not establish a bottleneck or a performance
regression.
