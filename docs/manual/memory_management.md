# Memory Management Architecture

SBgl uses chained arenas for context and frame-local CPU storage, together with preallocated Vulkan memory heaps for buffer ranges. The arena provides bulk lifetime management rather than individual frees.

---

## Memory Visualization

The following diagrams illustrate the core hierarchy and ownership.

### Core Hierarchy and Ownership

The public context shell encapsulates the internal state and the physical memory controller.
<img src="ownership_flow.svg" width="600" alt="SBgl Ownership Flow" />

* **Persistent Arena (4 MiB initial block)**: Holds the context, platform state, and backend state. The arena can grow by adding blocks.
* **Transient Arena (16 MiB initial block)**: Holds frame-local data such as sort keys and merged packets.

### Memory Block Layout

The diagram shows the linear allocation pattern and the mark/rewind mechanism. Rewind is only valid when every allocation after the mark can be discarded.
<img src="memory_block_layout.svg" width="600" alt="SBgl Memory Block Layout" />

## Allocation Properties

The arena returns 16-byte-aligned addresses, which satisfies the alignment of `sbgl_Mat4` and `sbgl_Vec4`. Vulkan device-memory alignment is a separate requirement and is not covered by the arena guarantee.

Each `SblArenaBlock` header occupies 32 bytes, so the payload begins at a 16-byte boundary.

Allocation aligns the current offset, checks the remaining block capacity, and advances the offset. A request that does not fit may move to another block or trigger a new allocation. The common path requires no free-list search, but growth can allocate memory and failure must be handled.

---

## The Arena Allocator (SblArena)

The allocator in `src/core/sbl_arena.h` uses chained blocks and a current allocation offset. Allocations align the returned address to 16 bytes and advance the selected block offset. Requests that do not fit can reuse a following block or allocate a larger block.

* **Complexity**: Allocations that fit in the current block take constant-time offset arithmetic. Block changes can traverse or free a chain and may call `malloc`; reset traverses the block chain. These operations are not all constant-time.
* **Alignment**: Returned addresses are aligned to 16 bytes. This is an allocator guarantee; Vulkan buffer and device-memory requirements still need to be handled separately.
* **Lifetime**: Individual allocations are not freed. `sbl_arena_reset` resets offsets for reuse, while `sbl_arena_free` releases the block chain.
* **Growth**: When a new block is needed, the implementation can free the remainder of the existing chain and allocate a larger block. Allocation and growth failure must be handled by callers.

### Block Header Architecture

The `SblArenaBlock` header is padded to 32 bytes. Each block payload therefore begins at an offset suitable for 16-byte alignment, and per-allocation alignment is still applied by the allocator.

## Context-Encapsulated Lifecycles

The `sbgl_Context` holds the primary `SblArena` for the entire engine instance. When `sbgl_Init` is called, the arena is initialized first, and then the context shell and all internal platform structures (like the window state) are allocated directly from it.

### The Transient Arena

The context initializes a 16 MiB transient arena for frame-local CPU allocations. Sorting and batching code can use this scratch storage. Its size does not establish support for a particular number of draw packets; capacity depends on packet and workspace sizes.

### Arena Hierarchy (ASCII)

```text
[ Context Memory Block ]
|
|-- [ Persistent Pool ] (Allocated once at Init)
|   |-- Window State
|   |-- Graphics Backend State
|   |-- Render Queues (Fixed Capacity)
|
|-- [ Transient Pool ] (Reset every frame)
|   |-- Merged Draw Packets
|   |-- Radix Sort Key/Index Buffers
|   |-- Temporary Transformation Workspace
```

## Vulkan Buffer Memory

The Vulkan backend preallocates static, dynamic, and managed `VkDeviceMemory` heaps, each persistently mapped and created with host-visible, host-coherent memory. Each public buffer request still creates a separate `VkBuffer`, then suballocates a range from a selected heap and binds the buffer to that memory.

### The Three GPU Heaps

The backend partitions memory into three heaps with different reuse policies:

* **Static Heap (Linear)**: Vertex and index buffers are assigned from a linear offset that is not reclaimed individually.
* **Dynamic Heap (Double-buffered slices)**: The heap is split between two frame slots and offsets reset when the corresponding frame slot is reused.
* **Managed Heap (Tracked ranges)**: Other buffers use first-fit range tracking; managed allocations can be returned and adjacent free ranges merged.

### Memory Properties and Requirements

* **Sub-allocation**: Multiple `VkBuffer` objects can bind to ranges in the preallocated heap allocations.
* **Memory properties**: Heap memory is host-visible and host-coherent; this is not a device-local-only policy.
* **Requirements**: The current heap allocator does not select each heap memory type from the buffer's `memoryTypeBits`, and its fixed 256-byte range alignment is not derived from every buffer's `VkMemoryRequirements`. Binding results are also not checked. This is a correctness and portability limitation, not merely a performance tradeoff.

### Allocation Strategies

Each heap uses a different allocation strategy:

* **Linear Strategy**: A monotonically increasing offset for the Static Heap.
* **Frame-slice Strategy**: Separate sequential offsets for the two Dynamic Heap frame slices.
* **Range Strategy**: First-fit variable-size ranges in the Managed Heap, tracked in a fixed-capacity array.

### Ownership Transfer

The `sbgl_InternalContext` owns the context arena. `sbgl_Shutdown` releases backend resources and frees the arena blocks. Correct teardown still depends on GPU work having completed and on resource-specific cleanup paths succeeding.

## Dynamic Resource Management (Mark/Rewind)

`SblArenaMark` stores a block pointer and offset, and `sbl_arena_rewind` restores that position. Rewind is safe only when every allocation after the mark is disposable. The swapchain currently stores its arrays in the shared context arena; later context allocations can follow those arrays. Rewinding the swapchain mark can therefore invalidate unrelated live objects. Swapchain storage needs separate ownership before this pattern can be described as safe for resize.

---

## Technical Summary

| Feature | Implementation | Benefit |
| :--- | :--- | :--- |
| **Primary Allocator** | Chained arena (`SblArena`) | Offset allocation with 16-byte alignment and block growth. |
| **GPU Memory** | Three mapped Vulkan heaps | Per-buffer objects bind to suballocated ranges. |
| **Safety Pattern** | Mark/Rewind | Valid only when later allocations are all disposable. |
| **Initialization** | Zeroed arena allocation where requested | Allocated bytes are cleared by `sbl_arena_alloc_zero`. |
| **Cleanup** | Context arena and backend resource teardown | Resource owners must be destroyed in a valid order. |
