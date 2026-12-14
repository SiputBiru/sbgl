# Compute Shaders in SBgl

Compute shaders provide a mechanism for performing general-purpose calculations on the GPU, outside the traditional graphics pipeline. This capability is essential for data-parallel tasks that do not directly map to vertex or fragment processing, such as physics simulations, advanced culling, and post-processing.

## Differences Between Compute and Graphics Shaders

The graphics pipeline is a fixed-function sequence (with programmable stages like vertex and fragment) designed for transforming geometry into pixels. Compute shaders, however, operate on a more flexible execution model:

* **No Fixed Input/Output:** Unlike vertex shaders (which receive attributes) or fragment shaders (which output colors), compute shaders read from and write to arbitrary memory buffers (SSBOs) or images.
* **Workgroup Execution:** Compute work is organized into "workgroups." Each workgroup contains multiple "local invocations" (threads). This hierarchy allows for efficient data sharing and synchronization within a group.
* **Explicit Dispatch:** The application must explicitly define the number of workgroups to execute in three dimensions (X, Y, Z), rather than relying on geometry or screen resolution.

## Using the Compute API

SBgl exposes compute-pipeline creation, dispatch, and explicit memory-barrier calls.

### Creating a Compute Pipeline

A compute pipeline is created from a single shader stage. The shader must be loaded with the `SBGL_SHADER_STAGE_COMPUTE` stage.

```c
sbgl_Shader computeShader = sbgl_LoadShaderFromFile(ctx, SBGL_SHADER_STAGE_COMPUTE, "shaders/compute_task.spv");
sbgl_ComputePipeline pipeline = sbgl_CreateComputePipeline(ctx, computeShader);
```

### Dispatching Work

Execution is triggered using `sbgl_DispatchCompute`. The parameters specify the number of workgroups to launch.

Compute commands must be recorded inside an active frame command stream. Start the frame before binding pipelines, and finish it through the graphics lifecycle so the command buffer is submitted and presented:

```c
sbgl_BeginCompute(ctx);

sbgl_BindComputePipeline(ctx, pipeline);
sbgl_DispatchCompute(ctx, 64, 64, 1);

sbgl_EndCompute(ctx);

sbgl_BeginDrawing(ctx);
/* Graphics work, if any. */
sbgl_EndDrawing(ctx);
```

`sbgl_BeginCompute` starts the frame when one is not already active; `sbgl_EndCompute` does not submit the command buffer. `sbgl_EndDrawing` performs submission and presentation. A compute-only application must still record a drawing phase so the swapchain image receives the presentation layout transition; presenting after compute without that phase is invalid in the current backend.

### Memory Synchronization

Because the GPU may execute commands asynchronously, synchronization is required when one operation depends on the results of another. `sbgl_MemoryBarrier` ensures that memory writes are visible to subsequent operations.

```c
// Ensure compute writes are complete before the graphics pipeline reads them
sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_GRAPHICS);

// Ensure graphics writes (e.g., to an SSBO) are visible to compute
sbgl_MemoryBarrier(ctx, SBGL_BARRIER_GRAPHICS_TO_COMPUTE);
```

## GPU-Driven Frustum Culling

The voxel example performs chunk visibility testing on the GPU. The CPU iterates over required chunk coordinates, while a compute shader tests stored bounds and writes indirect draw commands.

* **Visibility Testing:** A compute shader tests each chunk or object against the camera's view frustum.
* **Indirect Draw Generation:** The compute shader writes one `VkDrawIndexedIndirectCommand` entry per configured slot. Invisible or empty entries have zero draw counts.
* **Fixed-Count Submission:** The CPU issues one `vkCmdDrawIndexedIndirect` call with the configured slot capacity. The current path does not compact visible entries or submit an indirect GPU-generated draw count.

This approach avoids CPU-side visibility readback, but indirect-command processing still scales with slot capacity. The `voxel3D` culling shader currently uses a hardcoded bound of 512; capacities above that are truncated and some smaller nonmultiples of the 64-invocation workgroup size can access beyond allocated arrays. Treat other capacities as unsupported until the bound is derived from the actual allocation and the final workgroup is guarded.

## Other Applications

Compute dispatch can also be used for other GPU data-parallel work, provided the required buffer access and synchronization barriers are recorded:

* Particle integration and collision queries.
* Image filters and post-processing, once image storage and layout transitions are available in the application path.
* Procedural terrain or voxel occupancy generation, as demonstrated by the 3D voxel example.
* Physics or constraint iterations that operate on storage buffers.
