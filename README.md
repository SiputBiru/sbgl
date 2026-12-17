# SBgl (SiputBiru Graphics Library)

<p align="left">
  <a href="https://en.wikipedia.org/wiki/C99"><img src="https://img.shields.io/badge/C-99-blue.svg" alt="C99"></a>
  <a href="https://www.vulkan.org/"><img src="https://img.shields.io/badge/Vulkan-1.3-red.svg" alt="Vulkan 1.3"></a>
  <img src="https://img.shields.io/badge/Platform-Wayland%20%7C%20macOS-blue.svg" alt="Platform status">
  <a href="https://github.com/SiputBiru/sbgl/blob/main/LICENSE"><img src="https://img.shields.io/badge/License-zlib-lightgrey.svg" alt="License"></a>
  <img src="https://img.shields.io/badge/build-not%20verified-lightgrey.svg" alt="Build status not verified">
</p>

SBgl is an experimental C99 graphics library using Vulkan 1.3, an explicit context API, integer resource handles, and CPU-side render-queue batching. A Cocoa platform implementation and Vulkan Metal surface path are present for macOS. Initial macOS validation has been performed on an Apple M1 Pro using the KosmicKrisp driver. X11 and Win32 source files are present but do not currently match the platform HAL interface. Command recording uses one primary command stream per context.

> [!WARNING]
> **API Instability Notice**: SBgl is currently in an experimental phase of development. The API is considered unstable and is subject to significant changes or complete removal at any given moment without prior notice. Use in production environments is not recommended.

## Dependencies

| Dependency | Version | Purpose | Integration |
| :--- | :--- | :--- | :--- |
| **[volk](https://github.com/zeux/volk)** | 1.4.350 | Vulkan Meta-loader for device-specific function dispatching. | CMake FetchContent (Automatic) |
| **Wayland** | Native | Primary windowing system for Linux development. | System Package (External) |
| **X11** | Native | Window system used by the X11 source path; this path currently requires HAL-signature correction. | System Package (External) |
| **stb_perlin** | 0.5 | Single-file noise generator for procedural voxel terrain. | Source-embedded (Internal) |
| **glslc** | SDK | SPIR-V shader compiler (Khronos/Google). | Vulkan SDK (External) |
| **xxd** | OS | Utility for embedding binary assets into C source code. | System Package (External) |

## Quick Start

### Integrating SBgl

The simplest way to integrate SBgl into a C/C++ project is using CMake's `FetchContent`:

```cmake
include(FetchContent)
FetchContent_Declare(
    sbgl
    GIT_REPOSITORY https://github.com/SiputBiru/sbgl.git
    GIT_TAG main
)
FetchContent_MakeAvailable(sbgl)

# Link target against SBgl
target_link_libraries(application PRIVATE sbgl)
```

`GIT_TAG main` follows a moving branch. Pin a tested commit or release tag for reproducible builds.

### Basic example

```c
#include "sbgl.h"
#include <stdio.h>

int main() {
    // Initialize the engine and create a window
    sbgl_InitResult res = sbgl_Init(800, 600, "SBgl Example");
    if (res.error != SBGL_SUCCESS) {
        fprintf(stderr, "Failed to initialize SBgl\n");
        return 1;
    }
    
    sbgl_Context* ctx = res.ctx;

    // Main Execution Loop
    while (!sbgl_WindowShouldClose(ctx)) {
        // The clear colour applies to the frame started by BeginDrawing (RGBA).
        sbgl_SetClearColor(ctx, 0.1f, 0.1f, 0.1f, 1.0f);

        // Prepare for drawing
        sbgl_BeginDrawing(ctx);

        // --- Custom Drawing Logic Goes Here ---

        // Present to screen
        sbgl_EndDrawing(ctx);
    }

    // Graceful Shutdown
    sbgl_DeviceWaitIdle(ctx);
    sbgl_Shutdown(ctx);
    return 0;
}
```

### Custom Resource Limits

For applications requiring more resources, use `sbgl_InitWithConfig()`:

```c
sbgl_InitConfig config = {
    .windowWidth = 1920,
    .windowHeight = 1080,
    .windowTitle = "High-Resource Application",
    .limits = {
        .maxBuffers = 4096,      // Default: 1024
        .maxShaders = 512,       // Default: 256
        .maxPipelines = 1024     // Default: 256
    },
    .enableValidation = true
};

sbgl_InitResult res = sbgl_InitWithConfig(&config);
```

Alternatively, start from defaults and override specific fields:

```c
sbgl_InitConfig config = sbgl_DefaultInitConfig;
config.windowWidth = 1920;
config.windowHeight = 1080;
config.limits.maxBuffers = 4096;

sbgl_InitResult res = sbgl_InitWithConfig(&config);
```

### Building from scratch

```bash
git clone https://github.com/SiputBiru/sbgl.git
cd sbgl

# Release build (default)
cmake -B build -DSBGL_BUILD_EXAMPLES=ON
cmake --build build

# Debug build (with symbols, no optimization)
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DSBGL_BUILD_EXAMPLES=ON
cmake --build build

./build/examples/hello_window
```

Full installation details are available in the [Getting Started: Installation](https://siputbiru.github.io/sbgl/md_docs_2getting__started_2installation.html) guide.

## Documentation

Comprehensive documentation organized by the development lifecycle is available in the [Documentation Index](docs/INDEX.md) or [Documentation website](https://siputbiru.github.io/sbgl).

### Chapters

* **Foundations**: Initialization, Windowing, and Input.
* **Graphics HAL**: Shaders, Buffers, and Pipelines.
* **Data-Oriented Pipeline**: Render Queues, Sorting, and Batching.
* **Advanced Techniques**: BDA, MDI, and Arena Management.

## Features

* Bare-metal C99 architecture.
* Explicit Context-based API for graphics and platform state.
* Vulkan 1.3 backend.
* General-purpose compute shader dispatch and GPU-side chunk culling in the voxel example.
* Contiguous packet and instance arrays for batched submission.
* Arena-based CPU allocation and preallocated Vulkan memory heaps.
* Aligned vector and matrix types; instruction selection remains compiler-dependent.
* Platform source is present for Wayland, Cocoa, X11, and Win32; the platform configurations are not all build-verified.

## Limitations

As a "bare-metal" framework in active development, SBgl has several known technical constraints:

* **Single Command Stream**: Command recording uses one primary command buffer per context. Secondary command buffers and worker scheduling are not implemented.
* **Platform status**: The Wayland and Cocoa window-creation implementations match the current HAL. Initial macOS testing covers an M1 Pro with KosmicKrisp; Intel Macs, MoltenVK, and other Apple hardware remain unverified. X11 and Win32 have known source-interface mismatches and require correction and compilation before they can be claimed as supported.
* **Vulkan validation**: On the tested macOS configuration, the voxel visibility path reports SPIR-V memory-model validation errors, and the voxel compute test reports a presentation image-layout error. A zero process exit code does not establish a validation-clean run.
* **Resource Limits**: Buffer, shader, and pipeline capacities are configurable at initialization and remain fixed for the context lifetime. Creating a resource scans the active-handle array for a free slot.

## Rendering Techniques

The implementation uses Vulkan buffer addressing, indexed indirect commands, and compute dispatch. Performance effects depend on workload and hardware and have not been established by the source descriptions alone.

| Technique | Implementation Detail | Effect |
| :--- | :--- | :--- |
| **GPU-Driven Culling** | The voxel example tests chunk bounds and writes one indirect command per configured slot. | Avoids CPU visibility readback; the current path does not compact visible commands. |
| **Indexed Indirect Drawing** | Render-queue commands are submitted through `vkCmdDrawIndexedIndirect`. | Batches command execution; does not reduce geometry generation or hidden surfaces. |
| **Buffer Device Address (BDA)** | Voxel and example shaders use `GL_EXT_buffer_reference` with 64-bit addresses in push constants. | Provides pointer-style buffer access and requires device feature and allocation support. |
| **Data-Oriented Layouts** | Render packets and instance data use contiguous arrays and packed fields. | Describes data layout; cache or throughput effects require measurement. |
| **Radix Sort** | The batcher sorts packet keys before generating indexed indirect commands. | Groups packet keys; packed material fields do not themselves bind distinct pipeline state. |
| **Memory Arenas** | `SblArena` backs context and transient CPU allocations; Vulkan heaps are separately suballocated. | Reuses frame-local storage. Arena growth and Vulkan resource operations can still allocate or fail. |

## Internal Development Notes

* Transition from global includes/definitions to target-scoped properties (`target_include_directories`, `target_compile_definitions`) for better encapsulation.
* Move tool discovery (`glslc`, `xxd`) to top-level CMake to avoid redundant lookups.
* Modernize Wayland protocol discovery using `pkg_get_variable`.
* Enable missing engine tests (batcher, sort, heightmap, voxel_logic) in `tests/CMakeLists.txt` with a dedicated `add_engine_test` macro.
* Update `Doxyfile` to include all manual/getting_started documentation and correctly map the image asset path.
* Standardize on `PROJECT_BINARY_DIR` for generated assets to ensure compatibility when integrated as a subproject.
* Implemented a default Release build configuration. Use -DCMAKE_BUILD_TYPE=Debug to enable symbols and strict warnings for development.
* Enforced 16-byte alignment in `SblArena` to support SIMD-optimized types in Release builds.
* Standardized vertex position `w` component to `1.0` in examples to ensure correct perspective projection in shaders.
* Increased default `transientArena` size to 16MB to support high-frequency batching of up to 100,000 instances.
* Transitioned the voxel engine to a 3D chunked SSBO structure with GPU-driven frustum culling.
* Implemented the General Purpose Compute API for pipeline dispatching and memory synchronization.

## License

SBgl is licensed under the [zlib License](https://github.com/SiputBiru/sbgl/blob/main/LICENSE).
