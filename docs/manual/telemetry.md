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

The voxel example's printed visible-instance counts are read from a slot whose previous use has completed. They should be tagged with the producing frame if used for analysis. The timestamps and counters do not currently provide stage-level voxel profiling.

## Profiling beyond the public fields

For bottleneck analysis, record CPU timings for chunk management, command recording, queue submission, fence waits, image acquisition, and presentation. Add timestamp ranges for generation, meshing, culling, and graphics, and associate all queries and counters with a frame serial. Read results only after their associated work completes and honor Vulkan timestamp support and visibility requirements.

Use platform GPU tools to verify the internal measurements. Validation and capture runs should be separated from representative timing runs because instrumentation can alter execution. On macOS through an Apple Vulkan implementation, verify actual query behavior and correlate Vulkan markers with the Metal timeline available in the installed Xcode toolchain.
