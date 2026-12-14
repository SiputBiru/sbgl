# SBgl Rendering Pipeline

SBgl records graphics work with Vulkan dynamic rendering, using integer handles for buffers, shaders, and pipelines. This page describes the public rendering path and its current constraints.

## Key Concepts

### Handle-Based Resource Management

Buffers, shaders, and pipelines are referenced through 32-bit integer handles. Handles map to entries in backend arrays; lookups validate the index before use. Handles contain no generation field, so a handle retained after its resource slot is reused can refer to a different resource.

### Configurable Resource Limits

The maximum number of resources (buffers, shaders, pipelines) is configurable at context initialization via `sbgl_InitWithConfig()`. See [Window Setup](../getting_started/window_setup.md) for details on initialization options.

### Explicit Pipeline State Objects (PSO)

SBgl requires explicit creation of graphics pipelines. A pipeline records the vertex and fragment shader stages, the vertex input layout, and fixed-function state used by the backend.

### Vertex Input Layout

The `sbgl_VertexLayout` structure defines how vertex data in a buffer is mapped to shader input locations.

*   **Stride:** Total size in bytes of a single vertex.
*   **Attributes:** Array of `sbgl_VertexAttribute` defining the location and offset of each component.

## Shader Loading Strategies

SBgl supports two primary ways to load SPIR-V shaders: dynamic file loading and hardcoded byte arrays.

### Dynamic File Loading

Ideal for development and modding, allowing shaders to be recompiled without rebuilding the application.

```c
size_t size;
uint32_t* bytecode = read_spirv_file("examples/shaders/example_shader.vert.spv", &size);
sbgl_Shader shader = sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_VERTEX, bytecode, size);
// ... handle cleanup of bytecode if necessary ...
```

### Embedded Loading

An embedded byte array keeps shader data in the executable and avoids runtime file-path lookup.

The `xxd` tool converts a compiled `.spv` file into a C header:
`xxd -i examples/shaders/example_shader.vert.spv > example_shader_vert.h`

```c
#include "example_shader_vert.h"
// xxd generates an array named 'example_shader_vert_spv' and 'example_shader_vert_spv_len'
sbgl_Shader shader = sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_VERTEX, 
                                     (uint32_t*)example_shader_vert_spv, 
                                     example_shader_vert_spv_len);
```

## Vertex Layout Use Case

Defining a standard vertex with Position and Color attributes using the library-provided `sbgl_Vertex` structure:

```c
// sbgl_Vertex is defined as:
// typedef struct {
//     int16_t position[4];  // SNORM homogeneous position [x,y,z,w] (8 bytes)
//     uint32_t color;       // Packed RGBA8 color (4 bytes)
//     uint32_t _padding;    // 16-byte alignment (4 bytes)
// } sbgl_Vertex;

sbgl_VertexAttribute attributes[] = {
    { .location = 0, .offset = offsetof(sbgl_Vertex, position), .format = SBGL_FORMAT_R16G16B16A16_SNORM },
    { .location = 1, .offset = offsetof(sbgl_Vertex, color), .format = SBGL_FORMAT_R8G8B8A8_UNORM }
};

sbgl_VertexLayout layout = {
    .stride = sizeof(sbgl_Vertex),
    .attributeCount = 2,
    .attributes = attributes
};
```

## Complete Drawing Example

```c
// The clear colour applies to the frame started by the next BeginDrawing.
sbgl_SetClearColor(ctx, 0.0f, 0.0f, 0.0f, 1.0f);

sbgl_BeginDrawing(ctx);

sbgl_BindPipeline(ctx, example_pipeline);
sbgl_BindBuffer(ctx, example_vbo, SBGL_BUFFER_USAGE_VERTEX);

float time = get_current_time();
sbgl_PushConstants(ctx, sizeof(float), &time);

sbgl_Draw(ctx, 3, 0, 1);  // 3 vertices, first vertex 0, one instance

sbgl_EndDrawing(ctx);

// Teardown occurs after all in-flight work has completed.
sbgl_DeviceWaitIdle(ctx);
sbgl_DestroyPipeline(ctx, example_pipeline);
sbgl_DestroyBuffer(ctx, example_vbo);
```

## Depth Buffering & 3D Sorting

A depth attachment is created with the swapchain and resized with it.

*   **Creation:** The backend allocates a depth image and image view matching the swapchain extent.
*   **Pipelines:** Pipelines created through `sbgl_CreatePipeline` enable depth testing and depth writes.
*   **Clearing:** The depth attachment is cleared to `1.0` at the start of the rendering pass. The colour clear value is set with `sbgl_SetClearColor` (also aliased as `sbgl_Clear`) and applies to the next frame started by `sbgl_BeginDrawing`.

## Synchronization & Frames in Flight

SBgl uses a two-frame-slot model for command buffers and synchronization.

*   **Double Buffering:** The engine uses 2 sets of command buffers and synchronization primitives (semaphores, fences).
*   **Overlapping Execution:** This allows the CPU to begin recording the *next* frame while the GPU is still processing the *previous* one.
*   **Safe Teardown:** Before destroying resources that can still be referenced by in-flight work, call `sbgl_DeviceWaitIdle(ctx)` and wait for completion. This is a device-wide stall and is intended for teardown or major state changes.

## Render-Queue Batching

The render queue collects draw requests, sorts packet keys, and generates indexed indirect commands for one submission. The current mesh identifier field selects ranges in an index buffer supplied by the application, and the packed material and flag fields group packets but do not bind separate pipeline state.

### Render Queues

A `sbgl_RenderQueue` is initialized with an `SblArena`, which provides the packet array storage. The arena must remain valid for the queue lifetime.

```c
SblArena arena;
sbl_arena_init(&arena, 16 * 1024 * 1024); // Packet storage arena
sbgl_RenderQueue* queue = sbgl_CreateRenderQueue(ctx, &arena);
```

### Submitting Draws

Instead of immediate execution, draw calls are submitted to a queue. The system stores the vertex count, first vertex, and instance count for each draw.

```c
// Queue up 10,000 instances of a single triangle
for (int i = 0; i < 10000; i++) {
    sbgl_InstanceData data;
    data.transform = sbgl_Mat4Translate(sbgl_Vec3Set((float)i * 0.1f, 0.0f, 0.0f));
    data.color = sbgl_Vec4Set(1.0f, 1.0f, 1.0f, 1.0f);
    
    // meshId=0, materialId=0, blend=0, sided=0, tags=0, sortKey=0
    sbgl_SubmitDraw(queue, 0, 0, 0, 0, 0, 0, &data);
}
```

### Executing the Queue

`sbgl_RenderQueues` processes one or more queues. It sorts packet keys, merges compatible packets, and bakes the result into an indexed indirect command buffer submitted with one draw call.

```c
sbgl_BeginDrawing(ctx);
sbgl_BindPipeline(ctx, pipeline);
sbgl_BindBuffer(ctx, vbo, SBGL_BUFFER_USAGE_VERTEX);

// Process and execute all queued draws
sbgl_Mat4 vp = sbgl_Mat4Identity();
sbgl_RenderQueues(ctx, &queue, 1, &vp);

sbgl_EndDrawing(ctx);
```

## Optimized Batch Submission

The batcher uses an internal **Transient Allocation** system for per-frame data.

### Persistent Mapping
Dynamic data required for each frame, such as per-instance transformation matrices and indirect draw commands, is written into persistently mapped transient buffers.
- Transient allocation advances an offset within a preallocated frame slice.
- Sequential writes provide a contiguous layout for the GPU to read.
- Exhausting the frame slice reports overflow to stderr and returns an empty allocation; callers must not assume success.

### Indexed Indirect Submission
The batcher writes sorted draw packets into `sbgl_IndirectCommand` structures and submits them with `vkCmdDrawIndexedIndirect` using the configured command count.

## Batch Rendering & DOD Alignment

The handle system supports array-oriented submission. A bound index and vertex buffer are shared by the queued draws, while the batcher supplies per-instance metadata and indirect command parameters.

### Dynamic Vertex Updates

Vertex and index buffers are allocated from the static heap, which is linear and does not reclaim ranges when a buffer is destroyed. Creating a new vertex buffer every frame therefore consumes permanent heap space until initialization fails or the context is shut down. A device-wide wait before each destruction also prevents CPU/GPU overlap.

Prefer stable buffers for static geometry and express per-frame variation through instance data submitted to a render queue. The batcher writes per-frame instance and indirect data into transient GPU storage that is recycled with the frame slots.

If an application must create or destroy buffers dynamically, use larger reusable geometry where possible, call `sbgl_DeviceWaitIdle(ctx)` only at safe teardown or major state changes, and treat repeated per-frame creation as unsupported by the current static-heap policy.

### Multiple Render Queues

Separate render queues allow logical separation of draw requests (for example opaque, transparent, or UI work). `sbgl_RenderQueues` processes several queues; the backend still uses the currently bound pipeline, so queue grouping does not by itself change pipeline state.

```c
sbgl_RenderQueue* opaque_queue;
sbgl_RenderQueue* ui_queue;

// ... populate queues ...

sbgl_RenderQueue* queues[] = { opaque_queue, ui_queue };
sbgl_Mat4 vp = get_view_proj();

// Process all queues, performing cross-queue sorting for state optimization
sbgl_RenderQueues(ctx, queues, 2, &vp);
```

## Multithreading Considerations

The current implementation records commands into a single primary command buffer per context. To support multithreading:

*   The backend will be extended to support Secondary Command Buffers.
*   Each worker thread will record commands into its own buffer.
*   The main thread will execute all recorded buffers in a single submission.
