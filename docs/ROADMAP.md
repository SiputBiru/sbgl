# SBgl Roadmap

SBgl is a bare-metal graphics framework in C99. This roadmap outlines the development milestones and technical goals.

## HAL & Context Foundation

- [x] Implement explicit Context API (`sbgl_Context`)
- [x] Standardize error handling with result structures (`sbgl_InitResult`)
- [x] Define Internal Platform HAL for OS-agnostic windowing (`sbgl_platform.h`)
- [x] Define Internal Input HAL for decoupled physical input (`sbgl_input.h`)
- [x] Integrate arena allocator for zero-isolated-malloc allocation (`sbl_arena.h`)
- [x] Centralize shared opaque types to prevent C99 redefinition conflicts (`sbgl_types.h`)

## Native Wayland & Vulkan Clear

- [x] Implement native Linux Wayland platform layer using XDG-Shell protocols
- [ ] Reconcile and compile Linux X11 platform implementation against the current HAL
- [ ] Reconcile and compile Win32 platform implementation and scancode mapping against the current API
- [x] Implement Dynamic Vulkan Loading (no build-time link dependency)
- [x] Initialize Vulkan 1.3 with Dynamic Rendering enabled (no RenderPass boilerplate)
- [x] Implement automatic Swapchain recreation and window resizing support
- [x] Stabilization of Arena allocator for self-contained context management
- [x] Implement Data-Oriented Design (DOD) Input API for batch processing

## Core Matrix & Math (simd-ready)

- [x] Implement SIMD-ready Vector math (Vec2, Vec3, Vec4) using SoA-friendly layouts
- [x] Implement Matrix math (Mat4) for 3D transformations
- [x] Implement Quaternion math for rotations
- [x] Implement technical architecture guide (`docs/manual/math_library.md`)

## Camera System & Batch Collision

- [x] Implement Camera system (Orthographic and Perspective)
- [x] Implement Ray-casting and basic collision math optimized for batch testing

## Vertex Buffers & Triangle Rendering

- [x] Implement Vertex Buffer and Index Buffer management with DOD alignment
- [x] Implement Shader loading and SPIR-V integration
- [x] Implement Batch-oriented Geometry rendering (Transformation pipelines)

## Context-Based Backend Refactor (Multi-Context Support)

- [x] Transition graphics backend to use context-local state pointers
- [x] Store graphics and platform state through context-local structures
- [ ] Verify multiple windows and contexts with runtime tests
- [ ] Add multi-threaded command recording and synchronization

## API Standardization & Error Handling

- [x] Implement `sbgl_Result` status tracking in the context
- [x] Standardize naming conventions across the public API surface
- [x] Implement configurable resource limits via `sbgl_InitWithConfig()`
- [x] Implement split error architecture (core `sbgl_Result` + backend VkResult detail)
- [x] Implement `sbgl_GetResult()`, `sbgl_GetErrorDetail()` for error inspection
- [x] Implement categorized logging system with file output and rotation
- [x] Implement platform layer error propagation via `sbgl_platform_Result`
- [x] Implement validation layer integration with debug callback routing

## GPU Optimization & Batching (MDI/Bit-packing)

- [x] Implement Bit-Packing for vertex data (32-bit compressed formats)
- [x] Implement 16-byte Command Packet Header (Mesh/Material/Flag packing)
- [x] Implement Procedural Vertex Generation using `gl_VertexIndex`
- [x] Implement Shader Storage Buffer Objects (SSBOs) for per-instance data
- [x] Implement indexed indirect submission for render-queue batches
- [x] Implement per-frame transient buffer slices
- [x] Implement radix sort with arena-provided key and index scratch storage
- [ ] Implement exposed-face meshing and evaluate greedy merging for the 3D voxel example
- [x] Implement periodic 2D heightmap voxel example with adjustable chunk-grid radius
- [x] Implement experimental 3D chunked occupancy, vertical-run instances, and slot culling example

- [ ] Add frame-attributed per-stage GPU timestamps and workload counters

## Multi-Threaded Architecture

### Thread-Local Memory

- [ ] Implement thread-local `SblArena` per worker thread to eliminate allocator contention
- [ ] Add per-frame ring buffers for transient allocations with thread-safe recycling
- [ ] Implement thread-safe memory allocation interface for shared GPU resources

### Parallel Command Recording

- [ ] Implement `VkCommandBuffer` Secondary Buffers for parallel recording across threads
- [ ] Add lock-free render queue submission with thread-safe packet merging
- [ ] Implement per-thread command recording contexts with automatic synchronization
- [ ] Add synchronization barriers between recording and submission phases

### Job System Foundation

- [ ] Implement data-parallel job dispatch system with work-stealing queues
- [ ] Add dependency graph-based job scheduling (lock-free, no mutex in hot path)
- [ ] Implement frame-to-frame job handoff without global synchronization points
- [ ] Add job profiling and bottleneck analysis tooling

### Multi-Context & Multi-Window

- [ ] Enable true multi-window with independent rendering threads per window
- [ ] Add thread-safe context sharing for cross-window resource management
- [ ] Implement thread-local input state processing with consolidated event dispatch
- [ ] Add GPU fence-based synchronization for cross-thread resource lifetime

### Synchronization Strategy

- [ ] Implement fine-grained locking for shared data structures
- [ ] Add lock-free data structures for high-frequency subsystems (render queues, input)
- [ ] Implement multi-fence GPU synchronization for parallel frame processing
- [ ] Add pipeline stage profiling to identify synchronization bottlenecks

## High-Level rendering (Text/Sprites)

- [ ] Implement 2D Sprite batching system (utilizing MDI)
- [ ] Implement Text rendering using signed-distance fields (SDF)
- [ ] Implement Primitive batching (Circles, Lines, Gradients)
- [ ] Implement Render-to-texture support
- [ ] Implement Post-processing pipeline

## Future Considerations

- Exposed-face and optional greedy chunk meshes with cross-chunk boundary handling
- Budgeted generation and mesh scheduling for the 3D voxel example
- macOS Platform Layer (Cocoa) and an Apple Vulkan surface path based on `VK_EXT_metal_surface`
- Android/NDK Platform support
- WebAssembly (Wasm) backend via WebGPU
- Audio HAL and Backend
