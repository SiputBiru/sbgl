# SBgl Vulkan Backend Architecture

This document explains the Vulkan 1.3 implementation used in SBgl. The goal is to use the API directly with separation between the OS and the GPU.

---

## Instance Initialization

Everything starts with the `VkInstance`. This is the application's connection to the Vulkan runtime.

*   **Version:** **Vulkan 1.3** is required. This allows the use of features like *Dynamic Rendering* without needing abstractions like "Render Passes" or "Framebuffers."
*   **Extensions:** `VK_KHR_surface` and a platform-specific extension are enabled:
    *   **Wayland:** `VK_KHR_wayland_surface`
    *   **X11:** `VK_KHR_xlib_surface`
    *   **Windows:** `VK_KHR_win32_surface`

## Surface Integration

Vulkan is platform-agnostic; it does not know what a "window" is. The `VkSurfaceKHR` acts as the bridge.

*   Raw handles are retrieved from the **Platform HAL** (`sbgl_os_GetNativeWindowHandle`).
*   On Wayland, the `wl_display` and `wl_surface` are passed.
*   This tells the GPU driver which window should receive the rendered pixels.

## Physical Device Selection

The `select_physical_device()` function identifies the most suitable hardware:

*   **Enumeration:** All available GPUs (NVIDIA, AMD, Intel) are queried.
*   **Preference:** The first discrete GPU is selected if present; otherwise the first enumerated GPU is selected. Device suitability and required-feature support are not comprehensively checked before device creation.
*   **Queue Support:** A graphics queue family supporting presentation to the created surface is required.

## Logical Device and Queue Management

Once a GPU is chosen, a `VkDevice` is created.

*   **Enabled features:** Dynamic rendering, Buffer Device Address, shader 64-bit integers, shader draw parameters, multi-draw indirect, and host query reset are requested. Several are enabled without a prior support query, so devices lacking them may fail device creation.
*   **Queues:** A single Graphics Queue is requested. This is the "lane" where drawing instructions are sent to the hardware.

## Debugging & Validation

To ensure API correctness, SBgl provides configurable Vulkan validation through the `enableValidation` flag in `sbgl_InitConfig`:

*   **Condition:** When `enableValidation` is true, the backend requests the `"VK_LAYER_KHRONOS_validation"` layer and sets up a debug messenger.
*   **Debug Messenger:** When validation is enabled, the backend attempts to create a debug messenger and routes messages through SBgl logging. The source does not currently add `VK_EXT_debug_utils` to the requested instance-extension list; availability and messenger creation need to be verified.
*   **Reporting:** Validation errors and warnings are printed to `stderr` with category tagging (e.g., `[GFX]`) for filtering.
*   **Performance:** Set `enableValidation = false` in production to eliminate real-time API checking overhead.

```c
// Debug build with full validation
sbgl_InitConfig config = sbgl_DefaultInitConfig;
config.enableValidation = true;
sbgl_InitResult res = sbgl_InitWithConfig(&config);

// Release build with validation disabled
config.enableValidation = false;
```

### Error Inspection

The backend tracks Vulkan results for debugging. Use `sbgl_GetErrorDetail()` to inspect both core error codes and raw VkResult values:

```c
sbgl_ErrorDetail detail = sbgl_GetErrorDetail(ctx);
printf("Core error: %s\n", sbgl_ResultToString(detail.coreResult));
printf("Vulkan error: %s\n", sbgl_VkResultToString(detail.vkResult));
```

## Swapchain Infrastructure

To prevent flickering, drawing is never done directly to the screen. A **Swapchain** is used—a queue of images (usually 3 or 4).

*   **Acquisition:** The Swapchain is asked for an available image index.
*   **Synchronization:** `VkSemaphore` (GPU-to-GPU sync) and `VkFence` (CPU-to-GPU sync) are used to ensure the CPU does not start drawing before the GPU is finished with the previous frame.

## Frame Execution Pipeline

### Frame Initiation

*   **CPU Wait:** The `inFlightFence` is waited upon to ensure the previous frame is fully processed by the GPU.
*   **Image Grab:** The next image index is acquired from the swapchain.
*   **Command Recording:** The `VkCommandBuffer` is reset and a new list of operations is started.
*   **Layout Transition:** A `VkImageMemoryBarrier` is used to signal that the image is no longer for the OS and pixels will now be written to it.

### Dynamic Clearing

* `vkCmdBeginRendering` is used.
* A `clearValue` (RGBA) is provided.
* The GPU hardware clears the memory area of that specific swapchain image to the requested color.

### Frame Presentation

*   **Layout Transition:** The image is transitioned back to `VK_IMAGE_LAYOUT_PRESENT_SRC_KHR`. This signals that drawing is finished and the image can be returned to the OS.
*   **Submission:** The command buffer is closed and submitted to the Graphics Queue.
*   **Presentation:** `vkQueuePresentKHR` is called. This is the final step where the pixels are sent to the compositor to be displayed.

---

## Memory Management & Lifecycle

The backend uses arenas and preallocated Vulkan memory heaps for several allocation paths. It also creates individual `VkBuffer` objects, and arena growth uses standard heap allocation. This section describes the current implementation rather than a no-allocation runtime guarantee.

### Hybrid GPU Memory Manager

The backend implements a Hybrid GPU Memory Manager that handles all buffer allocations through sub-allocation from pre-allocated physical memory pools.

* **Sub-allocation via `sbgl_gfx_CreateBuffer`**: A `VkBuffer` is created per resource and its memory is bound to a range in one of the preallocated heaps. Heap selection is based on broad usage categories.
* **Reduced Driver Pressure**: By managing memory internally, the system reduces the number of memory-map operations and descriptor updates required per frame.

### Managed Heap Range Tracking

For resources with non-linear lifecycles, the Managed Heap utilizes an internal array-based tracker to maintain visibility of active and free ranges.

* **Metadata Storage**: Range metadata is stored in a fixed array of 1024 entries and searched linearly.
* **Fragmentation Control**: The managed allocator uses first-fit ranges and attempts to merge adjacent free ranges. Its fixed 1024-entry range table can limit allocation patterns.

### Dynamic Swapchain Recreation (Mark/Rewind)

When a window is resized, the Vulkan swapchain and its associated image views must be destroyed and recreated. To manage this without `free()`:

*   **The Mark**: Before creating the swapchain arrays, the backend creates an `SblArenaMark` (a bookmark of the current arena offset).
*   **The Rewind**: During the `cleanup_swapchain` phase, the backend calls `sbl_arena_rewind()` to reset the arena to that bookmark.
*   **The Recreation**: The new, appropriately sized arrays are then pushed back onto the arena at the same location.

This is the current implementation strategy, but the swapchain arrays share the context's persistent arena with unrelated long-lived allocations. Rewinding the shared arena can invalidate later allocations, so this strategy is not safe until swapchain storage has independent ownership.

---

## Context-Based Backend (Multi-Context Support)

The backend stores Vulkan device dispatch and state in `sbgl_GfxContext`. Platform and Vulkan code paths remain compile-time selected. This storage layout does not by itself establish concurrent multi-context correctness.

- **Initialization:** `sbgl_gfx_Init` accepts a `sbgl_Window*` and an `SblArena*` for backend state allocations.
- **Context state:** Vulkan dispatch and backend fields are stored in `sbgl_GfxContext`. Independent concurrent contexts and windows have not been established by runtime testing.

### Configurable Resource Limits

Resource limits for buffers, shaders, and pipelines are configurable at context initialization time via `sbgl_InitWithConfig()`:

```c
sbgl_InitConfig config = {
    .windowWidth = 1920,
    .windowHeight = 1080,
    .windowTitle = "Application",
    .limits = {
        .maxBuffers = 4096,      // Maximum GPU buffer handles
        .maxShaders = 512,       // Maximum shader module handles
        .maxPipelines = 1024     // Maximum pipeline state objects
    },
    .enableValidation = true
};

sbgl_InitResult res = sbgl_InitWithConfig(&config);
```

Alternatively, use `sbgl_DefaultInitConfig` to start with defaults and override specific fields:

```c
sbgl_InitConfig config = sbgl_DefaultInitConfig;
config.limits.maxBuffers = 4096;
config.limits.maxPipelines = 1024;

sbgl_InitResult res = sbgl_InitWithConfig(&config);
```

**Default Limits:**

| Resource | Default | Minimum | Memory Impact |
|----------|---------|---------|---------------|
| Buffers | 1024 | 64 | ~32KB per 1024 entries |
| Shaders | 256 | 16 | ~4KB per 256 entries |
| Pipelines | 256 | 16 | ~8KB per 256 entries |

Limits below the minimum are automatically clamped. Resource arrays are allocated during initialization and remain fixed for the context lifetime. Handle lookup is direct by index after validation; allocation of a free handle currently scans the active array.

---

## GPU Synchronization & Teardown

> [!WARNING]
> **GPU Synchronization is Mandatory:** In Vulkan, the CPU and GPU operate asynchronously. It is illegal to destroy a resource (Pipeline, Buffer, Shader) that is currently being used by the GPU or is referenced by a command buffer that has been submitted but not yet finished execution.

### Safe Teardown Pattern

Before destroying resources that may still be referenced by submitted GPU work, the CPU must ensure that work has completed. `sbgl_DeviceWaitIdle()` provides a coarse device-wide wait for teardown; per-resource safe destruction without a device-wide stall is not currently documented as available.

```c
// Correct shutdown sequence
while (!sbgl_WindowShouldClose(ctx)) {
    // ... main loop ...
}

// Wait for GPU to finish all work
sbgl_DeviceWaitIdle(ctx);

// Safely destroy resources
sbgl_DestroyPipeline(ctx, pipeline);
sbgl_DestroyBuffer(ctx, vbo);

// Shutdown engine
sbgl_Shutdown(ctx);
```

### Validation Errors

Failure to call `sbgl_DeviceWaitIdle()` before destruction will trigger Vulkan Validation Errors such as:

- `VUID-vkDestroyPipeline-pipeline-00765`: Pipeline currently in use.
- `VUID-vkDestroyBuffer-buffer-00922`: Buffer currently in use.

SBgl maintains this synchronization as explicit. This prevents unnecessary stalls during execution while ensuring full API correctness during cleanup.

## Buffer Device Address (BDA)

SBgl requests Vulkan 1.3 and the `VK_KHR_buffer_device_address` device extension/feature path to access buffers through 64-bit device addresses.

- **Pointer-Like Access:** BDA allows the GPU to access buffer memory via 64-bit GPU virtual addresses rather than traditional descriptor sets.
- **Binding Model:** The current voxel and batch shaders use buffer device addresses passed through push constants; alternative descriptor-based paths are not currently implemented for these shaders.
- **Addressing:** Device addresses allow shaders to index buffer-backed structures through 64-bit addresses. Correct allocation flags, memory binding, feature support, and address alignment remain required.

## Indirect Drawing

To maximize the "Where there is one, there are many" mandate, SBgl employs Indirect Drawing for its automated batching system.

- **CPU Submission:** The CPU can record one `vkCmdDrawIndexedIndirect` command for an array of indexed indirect commands.
- **GPU Execution:** The actual draw parameters (vertex count, instance count, first vertex, etc.) are read by the GPU from a buffer at execution time.
- **Batch Processing:** The current command records the configured number of entries in the indirect buffer. It does not use an indirect-count command to submit only visible entries.

## Function Loading (volk)

The backend utilizes **volk** as its Vulkan meta-loader to eliminate static linking and provide device-level function dispatching.

- **Boilerplate Reduction:** `volk` automates the retrieval of function pointers, replacing manual `vkGetInstanceProcAddr` and `vkGetDeviceProcAddr` calls.
- **Context-Based Dispatching:** The system employs `VolkDeviceTable` to load device-specific function pointers. This enables multiple graphics contexts to operate with minimal overhead by avoiding the Vulkan loader's internal dispatching logic for high-frequency commands.

---

## Technical Summary

| Feature | Implementation | Benefit |
| :--- | :--- | :--- |
| **Vulkan API** | 1.3 Core | Access to simplified pipelines. |
| **Meta-loader** | volk (v1.4.350) | Device-level function dispatching via device tables. |
| **Rendering** | Dynamic Rendering | Uses `vkCmdBeginRendering` and rendering attachments. |
| **Sync** | Fences & Semaphores | Frame-slot reuse and swapchain submission synchronization. |
| **GPU Memory** | Three preallocated, host-visible coherent heaps with per-buffer Vulkan objects | Buffers are suballocated by broad usage categories; Vulkan memory compatibility and buffer-specific alignment remain limitations. |
| **Arch** | Context-local graphics state | Multiple independent windows/contexts have not been validated by runtime tests. |

---

## References & Further Reading

For detailed technical specifications of the Vulkan API and its implementations, refer to the following official documentation:

- **Vulkan 1.3 Specification:** [The Khronos Group - Vulkan Spec](https://registry.khronos.org/vulkan/specs/1.3-extensions/html/vkspec.html)
- **Vulkan Guide:** [Khronos Vulkan Guide](https://github.com/KhronosGroup/Vulkan-Guide)
- **Dynamic Rendering:** [Vulkan Spec - Dynamic Rendering](https://registry.khronos.org/vulkan/specs/1.3-extensions/html/vkspec.html#renderpass-and-framebuffer)
- **Synchronization Examples:** [Khronos - Synchronization Examples](https://github.com/KhronosGroup/Vulkan-Docs/wiki/Synchronization-Examples)
