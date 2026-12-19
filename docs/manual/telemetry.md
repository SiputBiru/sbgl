# Performance Telemetry

The public `sbgl_Telemetry` structure exposes CPU frame duration, CPU sort/bake duration, a GPU timestamp interval, and draw and instance counters. These values are snapshots; they do not constitute a complete CPU/GPU frame profile.

## Available fields

```c
typedef struct {
  float cpu_frame_time;    /**< CPU frame interval (ms). */
  float cpu_sort_time;     /**< Render-queue sorting and baking (ms). */
  float gpu_render_time;   /**< Timestamp interval (ms); not complete GPU frame time. */
  uint32_t draw_calls;     /**< Core batcher draw-call counter. */
  uint32_t instance_count; /**< Core batcher instance counter. */
} sbgl_Telemetry;
```

- `cpu_frame_time` is measured from frame start through `sbgl_EndDrawing`. It can include CPU work and waits in that interval; it is not CPU execution time alone.
- `cpu_sort_time` accumulates time in render-queue sorting and baking. It does not measure voxel generation, meshing, or voxel culling.
- `gpu_render_time` is retrieved from timestamp queries associated with a reused frame slot after its fence wait. The query markers surround the rendering section. This interval does not provide separate compute-stage timings and cannot be assumed to isolate graphics execution from earlier GPU work and dependencies.
- `draw_calls` and `instance_count` reflect the current frame's core batcher counters. They do not count the separate voxel indirect submission as a batcher draw.

The GPU value is delayed by frame-slot reuse and is skipped while the query pipeline is warming up. Applications that display it should treat it as delayed telemetry and avoid pairing it with unrelated current-frame counters.

## Reading telemetry

```c
sbgl_Telemetry stats = sbgl_GetTelemetry(ctx);
printf("CPU frame: %.2f ms | GPU interval: %.2f ms | Batches: %u\n",
       stats.cpu_frame_time,
       stats.gpu_render_time,
       stats.draw_calls);
```

The sample is a completed snapshot from the most recently archived frame. It is not guaranteed to describe work recorded earlier in the current application loop, especially when frames are skipped or swapchain acquisition fails.

## Interpretation limits

| Observation | What it may indicate | What it does not establish |
| :--- | :--- | :--- |
| Large `cpu_frame_time` | CPU work or blocking inside the measured frame interval | Whether the cause is application logic, a fence, image acquisition, submission, or presentation |
| Large `cpu_sort_time` | Render-queue sorting/baking cost | Voxel pool lookup, generation scheduling, or GPU execution cost |
| Large `gpu_render_time` | Work between the timestamp markers took time or waited on dependencies | Fragment shading as the sole cause, or complete GPU frame duration |
| Small `gpu_render_time` | A short measured interval | Low total GPU work; compute and presentation are not fully represented |

The interactive voxel example's printed visible-instance counts are read from a slot whose previous use has completed and should not be paired with the current frame. For frame-attributed measurements, the opt-in [3D voxel benchmark](voxel_benchmark.md) records its own per-slot counters and timestamp intervals; availability and interpretation limits apply.

## Profiling beyond the public fields

The voxel benchmark adds CPU wall-time intervals and GPU ranges for combined generation/meshing, culling, and rendering. It does not separate fence waits from acquisition or submission from presentation. More detailed profiling should separate those operations and, if possible, generation from meshing.

Use platform GPU tools to verify the internal measurements. Validation and capture runs should be separated from representative timing runs because instrumentation can alter execution. On macOS through an Apple Vulkan implementation, verify actual query behavior and correlate Vulkan markers with the Metal timeline available in the installed Xcode toolchain.
