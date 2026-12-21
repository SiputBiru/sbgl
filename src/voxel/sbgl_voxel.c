/**
 * @file sbgl_voxel.c
 * @brief Internal implementation of the voxel rendering system.
 */

#include "sbgl_voxel.h"
#include "sbgl_pool.h"
#include "sbgl_voxel_cached.h"
#include "core/sbl_arena.h"
#include "core/sbgl_context_internal.h"
#include "backend/sbgl_graphics_hal.h"
#include "voxel/sbgl_voxel_profile.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "voxel_gen.h"
#include "voxel_mesh.h"
#include "voxel_cached_mesh.h"
#include "voxel_cull.h"

/** @brief World-space size of a single voxel chunk in meters. */
#define SBGL_VOXEL_CHUNK_SIZE 256.0f

/**
 * @brief Axis-Aligned Bounding Box for frustum culling.
 */
typedef struct {
  sbgl_Vec4 min;
  sbgl_Vec4 max;
} sbgl_AABB;

/**
 * @brief Push constants for the voxel generation compute shader.
 */
typedef struct {
  uint64_t maskAddress;
  uint64_t _pad;
  sbgl_Vec4 offset;
  float seed;
  uint32_t _pad2[3];
} sbgl_GenPushConstants;

/**
 * @brief Push constants for the shell extraction compute shader.
 */
typedef struct {
  uint64_t maskAddress;
  uint64_t instanceAddress;
  uint64_t counterAddress;
  uint64_t columnAddress;
  sbgl_Vec4 offset;
  uint32_t phase;
} sbgl_ShellPushConstants;

/**
 * @brief Internal state for the voxel system.
 * This structure adheres to Data-Oriented Design principles by maintaining
 * contiguous arrays and minimizing pointer indirection.
 */
struct sbgl_VoxelSystem {
  /** @brief Pointer to the active engine context. */
  sbgl_Context* ctx;

  /** @brief Arena for the CPU-side management pool for chunk slots. */
  SblArena poolArena;

  /** @brief Pointer to the CPU-side management pool for chunk slots. */
  VoxelPool* pool;

  /** @brief Radius (in chunks) for visibility and generation logic. */
  uint32_t chunk_radius;

  /** @brief Enables console output for performance metrics. */
  bool enable_telemetry;

  /** @brief Compute pipeline for initial chunk generation. */
  sbgl_ComputePipeline genPipe;

  /** @brief Compute pipeline for shell/boundary processing. */
  sbgl_ComputePipeline shellPipe;

  /** @brief Compute pipeline for frustum culling and indirect command generation. */
  sbgl_ComputePipeline cullPipe;

  /** @brief GPU buffer storing the presence mask for all active chunks. */
  sbgl_Buffer maskBuf;

  /** @brief GPU buffer containing per-instance data for visible chunks. */
  sbgl_Buffer instBuf;
  sbgl_Buffer columnBuf;
  sbgl_Buffer occupancyBuf;

  /** @brief GPU buffer storing the material palette attributes. */
  sbgl_Buffer materialPaletteBuf;

  /** @brief GPU buffer storing Axis-Aligned Bounding Boxes for culling. Double-buffered. */
  sbgl_Buffer aabbBuf[2];

  /** @brief CPU-side mirror of AABB data to avoid mapping the previous frame's GPU buffer. */
  sbgl_AABB* cpuAABB;

  /** 
   * @brief Double-buffered GPU storage for indirect draw commands. 
   * Double buffering prevents CPU-GPU synchronization stalls during command recording.
   */
  sbgl_Buffer indirectCmdBuf[2];

  /** 
   * @brief GPU storage for shell/active instance counts. 
   */
  sbgl_Buffer shellCountsBuf;

  /** @brief World-space chunk coordinates of the camera in the previous frame. */
  sbgl_ivec3 last_cam_chunk;
  bool generation_pending;
  bool prioritize_view;
  sbgl_Vec4 view_planes[6];

  /**
   * @brief Stages chunk generation work in per-frame phases.
   * When disabled (the default) every chunk is cleared, generated, and meshed
   * before the next chunk starts. When enabled, all clears are recorded first,
   * all generation dispatches follow, and all meshing dispatches come last,
   * which removes the per-chunk barrier serialization.
   */
  bool batched_staging;
  bool cached_column_meshing;
  bool cached_exposed_spans;
  uint32_t meshesPerSlot;
  uint64_t* occupancy;
  sbgl_VoxelNeighbors* meshedNeighbors;
  uint8_t* dirtyMeshes;

  /** @brief Chunk positions staged for the current frame. */
  sbgl_ivec3* stagedPos;

  /** @brief Pool slots staged for the current frame. */
  int32_t* stagedSlot;

  /** @brief Reverse lookup from pool slot to staged index, or -1 when unstaged. */
  int32_t* stagedIndex;

  /** @brief Number of chunks staged for the current frame. */
  uint32_t stagedCount;

  /** @brief Current world-space position of the camera. */
  sbgl_Vec3 camera_pos;

  /** @brief Monotonically increasing index for double-buffer rotation. */
  uint32_t frame_idx;

  /** @brief Total number of frames processed for LRU tracking. */
  uint64_t total_frames;

  /** @brief Timer for periodic telemetry reporting. */
  float telemetry_timer;

  /** @brief Frame counter for FPS calculation. */
  uint32_t fps_frames;

  /** @brief Time of the previous update for delta calculation. */
  double last_update_time;

  bool profiling;
  bool profile_recording;
  struct {
    bool pending;
    sbgl_VoxelProfileSample sample;
  } profile[SBGL_VOXEL_PROFILE_SLOTS];
};

static sbgl_VoxelProfileSample profile_collect(sbgl_VoxelSystem* sys, uint32_t frame) {
  sbgl_VoxelProfileSample sample = sys->profile[frame].sample;
  sbgl_GfxProfileTimings timings;
  if (sbgl_gfx_ProfileRead(sbgl_GetGraphicsContext(sys->ctx), frame, &timings)) {
    sample.generation_valid = timings.generation_valid;
    sample.cull_valid = timings.cull_valid;
    sample.render_valid = timings.render_valid;
    sample.generation_ms = timings.generation_ms;
    sample.cull_ms = timings.cull_ms;
    sample.render_ms = timings.render_ms;
  }
  sbgl_IndirectCommand* commands = (sbgl_IndirectCommand*)sbgl_MapBuffer(sys->ctx, sys->indirectCmdBuf[frame]);
  if (commands) {
    sample.counts_valid = true;
    for (uint32_t i = 0; i < sys->pool->capacity; i++) {
      uint32_t first = i * sys->meshesPerSlot;
      uint32_t count = commands[first].instanceCount;
      if (sys->meshesPerSlot == 2) count += commands[first + 1].instanceCount;
      if (count) {
        sample.visible_chunks++;
        sample.instances += count;
      }
    }
    sbgl_UnmapBuffer(sys->ctx, sys->indirectCmdBuf[frame]);
  }
  sys->profile[frame].pending = false;
  return sample;
}

void sbgl_voxel_profile_enable(sbgl_VoxelSystem* sys) {
  if (sys) sys->profiling = true;
}

void sbgl_voxel_set_generation_view(sbgl_VoxelSystem* sys, sbgl_Mat4 view_proj) {
  sys->prioritize_view = true;
  /* Match voxel_cull.comp's clip-space planes, including Vulkan's near plane. */
  for (unsigned column = 0; column < 4; column++) {
    sys->view_planes[0].v[column] = view_proj.m[column][3] + view_proj.m[column][0];
    sys->view_planes[1].v[column] = view_proj.m[column][3] - view_proj.m[column][0];
    sys->view_planes[2].v[column] = view_proj.m[column][3] + view_proj.m[column][1];
    sys->view_planes[3].v[column] = view_proj.m[column][3] - view_proj.m[column][1];
    sys->view_planes[4].v[column] = view_proj.m[column][2];
    sys->view_planes[5].v[column] = view_proj.m[column][3] - view_proj.m[column][2];
  }
  for (unsigned i = 0; i < 6; i++) {
    sbgl_Vec4 plane = sys->view_planes[i];
    float length = sqrtf(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z);
    if (length > 0.0001f) {
      for (unsigned j = 0; j < 4; j++)
        sys->view_planes[i].v[j] /= length;
    }
  }
}

static bool chunk_in_view(const sbgl_VoxelSystem* sys, sbgl_ivec3 chunk) {
  const float size = SBGL_VOXEL_CHUNK_SIZE;
  const float radius = 0.5f * sqrtf(3.0f) * size;
  sbgl_Vec3 center = sbgl_Vec3Set((chunk.x + 0.5f) * size, (chunk.y + 0.5f) * size,
                                 (chunk.z + 0.5f) * size);
  float max_distance = (sys->chunk_radius + 1) * size * 1.5f + radius;
  sbgl_Vec3 delta = sbgl_Vec3Sub(center, sys->camera_pos);
  if (sbgl_Vec3Dot(delta, delta) > max_distance * max_distance)
    return false;
  for (unsigned i = 0; i < 6; i++) {
    sbgl_Vec4 plane = sys->view_planes[i];
    if (plane.x * center.x + plane.y * center.y + plane.z * center.z + plane.w < -radius)
      return false;
  }
  return true;
}

bool sbgl_voxel_profile_begin(sbgl_VoxelSystem* sys, uint64_t frame,
                              sbgl_VoxelProfileSample* completed, bool* has_completed) {
  if (!sys || !sys->profiling || !completed || !has_completed ||
      !sbgl_GetActiveGraphicsContext(sys->ctx))
    return false;
  uint32_t slot = sbgl_GetFrameIndex(sys->ctx);
  if (slot >= SBGL_VOXEL_PROFILE_SLOTS)
    return false;
  *has_completed = sys->profile[slot].pending;
  if (*has_completed)
    *completed = profile_collect(sys, slot);
  sys->profile[slot].sample = (sbgl_VoxelProfileSample){ .frame = frame };
  sys->frame_idx = slot;
  sys->profile_recording = true;
  return true;
}

void sbgl_voxel_profile_submitted(sbgl_VoxelSystem* sys) {
  if (sys && sys->profile_recording) {
    sys->profile[sys->frame_idx].pending = true;
    sys->profile_recording = false;
  }
}

uint32_t sbgl_voxel_profile_drain(sbgl_VoxelSystem* sys,
                                  sbgl_VoxelProfileSample completed[SBGL_VOXEL_PROFILE_SLOTS]) {
  if (!sys || !completed) return 0;
  uint32_t count = 0;
  for (uint32_t i = 0; i < SBGL_VOXEL_PROFILE_SLOTS; i++)
    if (sys->profile[i].pending)
      completed[count++] = profile_collect(sys, i);
  return count;
}

sbgl_VoxelSystem* sbgl_Voxel_Create(sbgl_Context* ctx, const sbgl_VoxelConfig* config) {
  /*
   * The voxel system is allocated from the context's persistent arena
   * to remain consistent with the library's memory model.
   */
  SblArena* ctxArena = sbgl_GetContextArena(ctx);
  if (!ctxArena)
    return NULL;

  sbgl_VoxelSystem* sys = SBL_ARENA_PUSH_STRUCT_ZERO(ctxArena, sbgl_VoxelSystem);
  if (!sys)
    return NULL;

  sys->ctx = ctx;
  sys->chunk_radius = config->chunk_radius;
  sys->enable_telemetry = config->enable_telemetry;
  sys->batched_staging = config->batched_staging;
  sys->cached_column_meshing = config->cached_column_meshing;
  sys->cached_exposed_spans = config->cached_exposed_spans;
  sys->meshesPerSlot = sys->cached_column_meshing ? 2 : 1;
  sys->last_update_time = sbgl_GetTime(ctx);

  /* 
   * Initialize the voxel pool with the requested capacity.
   * We utilize a dedicated internal arena for the CPU-side pool management metadata.
   */
  sbl_arena_init(&sys->poolArena, 1 * 1024 * 1024);
  sys->pool = VoxelPool_Init(&sys->poolArena, config->max_slots);

  if (!sys->pool) {
    sbl_arena_free(&sys->poolArena);
    return NULL;
  }

  /*
   * Allocate a CPU-side mirror of the AABB data. This avoids the read-write
   * hazard that occurs when mapping the previous frame's GPU buffer while
   * the GPU may still be consuming it.
   */
  sys->cpuAABB = SBL_ARENA_PUSH_ARRAY_ZERO(&sys->poolArena, sbgl_AABB, config->max_slots);
  if (!sys->cpuAABB) {
    sbl_arena_free(&sys->poolArena);
    return NULL;
  }

  /*
   * Allocate the scratch storage used by the batched staging path. The staging
   * lists hold at most one entry per pool slot.
   */
  sys->stagedPos = SBL_ARENA_PUSH_ARRAY_ZERO(&sys->poolArena, sbgl_ivec3, config->max_slots);
  sys->stagedSlot = SBL_ARENA_PUSH_ARRAY_ZERO(&sys->poolArena, int32_t, config->max_slots);
  sys->stagedIndex = SBL_ARENA_PUSH_ARRAY_ZERO(&sys->poolArena, int32_t, config->max_slots);
  if (!sys->stagedPos || !sys->stagedSlot || !sys->stagedIndex) {
    sbl_arena_free(&sys->poolArena);
    return NULL;
  }
  memset(sys->stagedIndex, 0xff, config->max_slots * sizeof(int32_t));
  if (sys->cached_column_meshing) {
    sys->occupancy = SBL_ARENA_PUSH_ARRAY_ZERO(&sys->poolArena, uint64_t, config->max_slots);
    sys->meshedNeighbors = SBL_ARENA_PUSH_ARRAY_ZERO(&sys->poolArena, sbgl_VoxelNeighbors, config->max_slots);
    sys->dirtyMeshes = SBL_ARENA_PUSH_ARRAY_ZERO(&sys->poolArena, uint8_t, config->max_slots);
    if (!sys->occupancy || !sys->meshedNeighbors || !sys->dirtyMeshes) {
      sbl_arena_free(&sys->poolArena);
      return NULL;
    }
  }

  /*
   * Initialize the camera tracking state to force an initial update.
   */
  sys->last_cam_chunk = (sbgl_ivec3){ -1000000, -1000000, -1000000 };

  /* 
   * Load the compute shaders required for the voxel processing pipeline.
   * These shaders handle generation, shell extraction, and frustum culling.
   */
  sbgl_Shader genShader = sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_COMPUTE, (const uint32_t*)voxel_gen_comp_spv, voxel_gen_comp_spv_len);
  sbgl_Shader shellShader = sys->cached_column_meshing
    ? sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_COMPUTE, (const uint32_t*)voxel_cached_mesh_comp_spv, voxel_cached_mesh_comp_spv_len)
    : sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_COMPUTE, (const uint32_t*)voxel_mesh_comp_spv, voxel_mesh_comp_spv_len);
  sbgl_Shader cullShader = sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_COMPUTE, (const uint32_t*)voxel_cull_comp_spv, voxel_cull_comp_spv_len);

  if (genShader == SBGL_INVALID_HANDLE || shellShader == SBGL_INVALID_HANDLE || cullShader == SBGL_INVALID_HANDLE) {
    if (genShader != SBGL_INVALID_HANDLE) sbgl_DestroyShader(ctx, genShader);
    if (shellShader != SBGL_INVALID_HANDLE) sbgl_DestroyShader(ctx, shellShader);
    if (cullShader != SBGL_INVALID_HANDLE) sbgl_DestroyShader(ctx, cullShader);
    sbl_arena_free(&sys->poolArena);
    return NULL;
  }

  /*
   * Create the compute pipelines. Once created, the shader modules can be released.
   */
  sys->genPipe = sbgl_CreateComputePipeline(ctx, genShader);
  sys->shellPipe = sbgl_CreateComputePipeline(ctx, shellShader);
  sys->cullPipe = sbgl_CreateComputePipeline(ctx, cullShader);

  sbgl_DestroyShader(ctx, genShader);
  sbgl_DestroyShader(ctx, shellShader);
  sbgl_DestroyShader(ctx, cullShader);
  if (!sys->genPipe || !sys->shellPipe || !sys->cullPipe) {
    sbgl_Voxel_Destroy(sys);
    return NULL;
  }

  /* 
   * Allocate the GPU-side buffers. The mask and instance buffers store the voxel
   * data, while the AABB buffer is used for GPU-driven culling.
   */
  sys->maskBuf = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE | SBGL_BUFFER_USAGE_TRANSFER_DST, config->max_slots * 65536, NULL);
  sys->instBuf = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE,
                                   (size_t)config->max_slots * sbgl_Voxel_GetInstanceStride(sys) * 8, NULL);
  sys->columnBuf = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE,
                                    config->max_slots * SBGL_VOXEL_COLUMN_BYTES, NULL);
  if (sys->cached_column_meshing)
    sys->occupancyBuf = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE,
                                         config->max_slots * SBGL_VOXEL_OCCUPANCY_BYTES, NULL);
  if (!sys->maskBuf || !sys->instBuf || !sys->columnBuf ||
      (sys->cached_column_meshing && !sys->occupancyBuf)) {
    sbgl_Voxel_Destroy(sys);
    return NULL;
  }
  for (int i = 0; i < 2; ++i) {
    sys->aabbBuf[i] = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE, config->max_slots * sizeof(sbgl_AABB), NULL);
    void* mappedAABB = sbgl_MapBuffer(ctx, sys->aabbBuf[i]);
    if (mappedAABB) {
      memset(mappedAABB, 0, config->max_slots * sizeof(sbgl_AABB));
      sbgl_UnmapBuffer(ctx, sys->aabbBuf[i]);
    }
  }

  /*
   * Initialize the material palette with default terrain attributes.
   * This provides a consistent base for procedural generation and shading.
   */
  sys->materialPaletteBuf = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE, 64 * sizeof(sbgl_Material), NULL);
  sbgl_Material* palette = (sbgl_Material*)sbgl_MapBuffer(ctx, sys->materialPaletteBuf);
  if (palette) {
    memset(palette, 0, 64 * sizeof(sbgl_Material));
    
    /* Index 0: Grass (Greenish) */
    palette[0].color = sbgl_Vec4Set(0.3f, 0.6f, 0.2f, 1.0f);
    palette[0].roughness = 0.8f;
    palette[0].metalness = 0.0f;

    /* Index 1: Dirt (Brownish) */
    palette[1].color = sbgl_Vec4Set(0.4f, 0.3f, 0.2f, 1.0f);
    palette[1].roughness = 0.9f;
    palette[1].metalness = 0.0f;

    /* Index 2: Stone (Grey) */
    palette[2].color = sbgl_Vec4Set(0.5f, 0.5f, 0.5f, 1.0f);
    palette[2].roughness = 0.6f;
    palette[2].metalness = 0.0f;

    /* Index 3: Sand (Yellowish) */
    palette[3].color = sbgl_Vec4Set(0.8f, 0.7f, 0.4f, 1.0f);
    palette[3].roughness = 0.7f;
    palette[3].metalness = 0.0f;

    sbgl_UnmapBuffer(ctx, sys->materialPaletteBuf);
  }

  /*
   * Initialize control buffers.
   */
  size_t commandCount = (size_t)config->max_slots * sys->meshesPerSlot;
  sys->shellCountsBuf = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE | SBGL_BUFFER_USAGE_TRANSFER_DST,
                                          commandCount * sizeof(uint32_t), NULL);
  if (!sys->shellCountsBuf) {
    sbgl_Voxel_Destroy(sys);
    return NULL;
  }
  void* mappedShell = sbgl_MapBuffer(ctx, sys->shellCountsBuf);
  if (mappedShell) {
    memset(mappedShell, 0, commandCount * sizeof(uint32_t));
    sbgl_UnmapBuffer(ctx, sys->shellCountsBuf);
  }

  for (int i = 0; i < 2; ++i) {
    sys->indirectCmdBuf[i] = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE | SBGL_BUFFER_USAGE_INDIRECT,
                                              commandCount * sizeof(sbgl_IndirectCommand), NULL);
    if (!sys->indirectCmdBuf[i]) {
      sbgl_Voxel_Destroy(sys);
      return NULL;
    }

    void* mappedCmd = sbgl_MapBuffer(ctx, sys->indirectCmdBuf[i]);
    if (mappedCmd) {
      memset(mappedCmd, 0, commandCount * sizeof(sbgl_IndirectCommand));
      sbgl_UnmapBuffer(ctx, sys->indirectCmdBuf[i]);
    }
  }

  return sys;
}

/**
 * @brief Writes the chunk bounds into the CPU mirror and the mapped GPU buffer.
 */
static void voxel_write_aabb(sbgl_VoxelSystem* sys, int32_t slot, sbgl_ivec3 pos,
                             sbgl_AABB* aabbPtr) {
  sbgl_AABB aabb;
  aabb.min = sbgl_Vec4Set((float)pos.x * SBGL_VOXEL_CHUNK_SIZE, (float)pos.y * SBGL_VOXEL_CHUNK_SIZE,
                          (float)pos.z * SBGL_VOXEL_CHUNK_SIZE, 1.0f);
  aabb.max = sbgl_Vec4Set(aabb.min.x + SBGL_VOXEL_CHUNK_SIZE, aabb.min.y + SBGL_VOXEL_CHUNK_SIZE,
                          aabb.min.z + SBGL_VOXEL_CHUNK_SIZE, 1.0f);
  if (aabbPtr) memcpy(aabbPtr + slot, &aabb, sizeof(sbgl_AABB));
  sys->cpuAABB[slot] = aabb;
}

enum { VOXEL_MESH_COUNT, VOXEL_MESH_PREFIX, VOXEL_MESH_EMIT };

static void voxel_dispatch_mesh(sbgl_Context* ctx, sbgl_ShellPushConstants* constants,
                                uint32_t phase) {
  constants->phase = phase;
  sbgl_PushConstants(ctx, sizeof(*constants), constants);
  sbgl_DispatchCompute(ctx, 1, phase == VOXEL_MESH_PREFIX ? 1 : 64, 1);
}

/**
 * @brief Conservative probe for whether a chunk can contain solid voxels.
 *
 * Mirrors the generator's early-out in voxel_gen.comp: the height taper
 * product times the maximum fractal noise value can only exceed the density
 * threshold inside a narrow world-height window. A chunk whose entire
 * world-height range lies outside the window is guaranteed empty, so its
 * generation and meshing dispatches can be skipped. Keep this in sync with
 * the taper band, noise bound, and density threshold of voxel_gen.comp.
 */
static float voxel_band_smoothstep(float edge0, float edge1, float x) {
  float t = (x - edge0) / (edge1 - edge0);
  t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
  return t * t * (3.0f - 2.0f * t);
}

bool sbgl_voxel_chunk_can_have_solid(sbgl_ivec3 pos) {
  float minY = (float)pos.y * SBGL_VOXEL_CHUNK_SIZE;
  float maxY = minY + SBGL_VOXEL_CHUNK_SIZE;
  float peak;
  if (maxY < 64.0f)
    peak = voxel_band_smoothstep(-64.0f, 64.0f, maxY);
  else if (minY > 192.0f)
    peak = 1.0f - voxel_band_smoothstep(192.0f, 320.0f, minY);
  else
    return true;
  return peak * 0.8751f > 0.45f;
}

/**
 * @brief Records the clear, generation, and meshing work for a single chunk.
 * This is the default interleaved staging path.
 */
static void voxel_stage_interleaved(sbgl_VoxelSystem* sys, int32_t slot, sbgl_ivec3 pos,
                                     uint64_t maskBaseAddr, uint64_t instBaseAddr,
                                     uint64_t shellCountsBaseAddr, uint64_t columnBaseAddr) {
  uint64_t maskAddr = maskBaseAddr + ((uint64_t)slot * 65536);
  uint64_t instAddr = instBaseAddr + ((uint64_t)slot * 65536 * 8);
  uint64_t countAddr = shellCountsBaseAddr + ((uint64_t)slot * 4);

  /* Clear the presence mask and instance counts using GPU-side commands
     to avoid expensive host-to-device synchronization. */
  sbgl_FillBuffer(sys->ctx, sys->maskBuf, (size_t)slot * 65536, 65536, 0);
  sbgl_FillBuffer(sys->ctx, sys->shellCountsBuf, (size_t)slot * 4, 4, 0);

  /* Ensure the GPU-side clears are visible before the compute shaders start.
     SBGL_BARRIER_COMPUTE_TO_COMPUTE now includes TRANSFER synchronization. */
  sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);

  /* Skip the generation and meshing dispatches for chunks that the terrain
     band proves empty. The clears above still run, so a recycled slot keeps
     a zero instance count and the culler can never draw stale geometry. */
  if (!sbgl_voxel_chunk_can_have_solid(pos)) return;

  sbgl_BindComputePipeline(sys->ctx, sys->genPipe);
  sbgl_GenPushConstants gpc = {
    .maskAddress = maskAddr,
    .offset = sbgl_Vec4Set((float)pos.x * SBGL_VOXEL_CHUNK_SIZE, (float)pos.y * SBGL_VOXEL_CHUNK_SIZE,
                           (float)pos.z * SBGL_VOXEL_CHUNK_SIZE, 0.0f),
    .seed = 42.0f
  };
  sbgl_PushConstants(sys->ctx, sizeof(gpc), &gpc);
  sbgl_DispatchCompute(sys->ctx, 4096, 1, 1);

  sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);

  sbgl_BindComputePipeline(sys->ctx, sys->shellPipe);
  sbgl_ShellPushConstants spc = {
    .maskAddress = maskAddr,
    .instanceAddress = instAddr,
    .counterAddress = countAddr,
    .columnAddress = columnBaseAddr + slot * SBGL_VOXEL_COLUMN_BYTES,
    .offset = gpc.offset
  };
  voxel_dispatch_mesh(sys->ctx, &spc, VOXEL_MESH_COUNT);
  sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
  voxel_dispatch_mesh(sys->ctx, &spc, VOXEL_MESH_PREFIX);
  sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
  voxel_dispatch_mesh(sys->ctx, &spc, VOXEL_MESH_EMIT);
}

/**
 * @brief Records a newly created chunk for the batched staging path.
 * If the pool hands out the same slot twice within one frame, the later chunk
 * replaces the earlier one. That matches the interleaved path, where the later
 * clear overwrites the earlier chunk's mask and instance count.
 */
static void voxel_stage_record(sbgl_VoxelSystem* sys, int32_t slot, sbgl_ivec3 pos) {
  if (slot < 0 || (uint32_t)slot >= sys->pool->capacity) return;
  int32_t existing = sys->stagedIndex[slot];
  if (existing >= 0) {
    sys->stagedPos[existing] = pos;
    return;
  }
  if (sys->stagedCount >= sys->pool->capacity) return;
  uint32_t index = sys->stagedCount++;
  sys->stagedPos[index] = pos;
  sys->stagedSlot[index] = slot;
  sys->stagedIndex[slot] = (int32_t)index;
}

typedef struct {
  uint64_t mask, instances, count, offsets, occupancy;
  sbgl_VoxelNeighbors neighbors;
  float worldY;
  uint32_t phase, border, exposedSpans;
} sbgl_CachedMeshConstants;

typedef char sbgl_CachedMeshLayoutCheck[sizeof(sbgl_CachedMeshConstants) == 104 ? 1 : -1];

void sbgl_voxel_mesh_cached(sbgl_Context* ctx, sbgl_ComputePipeline pipeline,
                            const VoxelPool* pool, const int32_t* stagedIndex,
                            const uint64_t* occupancy, sbgl_VoxelNeighbors* previous,
                            uint8_t* dirty, sbgl_VoxelMeshAddresses addresses, bool exposedSpans) {
  static const sbgl_ivec3 steps[6] = {
    {0, 0, -1}, {0, 0, 1}, {0, -1, 0}, {0, 1, 0}, {-1, 0, 0}, {1, 0, 0}
  };
  enum { INTERIOR = 1, BORDER = 2, CACHE_COLUMNS = 3 };
  bool buildCache = false;
  uint8_t changedParts = 0;
  sbgl_BindComputePipeline(ctx, pipeline);
  for (uint32_t slot = 0; slot < pool->capacity; ++slot) {
    dirty[slot] = 0;
    if (!pool->active[slot] || !occupancy[slot]) continue;
    if (stagedIndex[slot] >= 0) {
      sbgl_CachedMeshConstants constants = {
        .mask = addresses.mask + (size_t)slot * SBGL_VOXEL_MASK_STRIDE,
        .occupancy = occupancy[slot],
        .phase = CACHE_COLUMNS,
      };
      sbgl_PushConstants(ctx, sizeof(constants), &constants);
      sbgl_DispatchCompute(ctx, 1, 64, 1);
      buildCache = true;
      dirty[slot] = INTERIOR | BORDER;
    }

    sbgl_ivec3 pos = pool->positions[slot];
    for (unsigned face = 0; face < 6; ++face) {
      sbgl_ivec3 adjacent = {pos.x + steps[face].x, pos.y + steps[face].y, pos.z + steps[face].z};
      int32_t neighbor = VoxelPool_FindSlot(pool, adjacent);
      uint64_t address = neighbor >= 0 ? occupancy[neighbor] : 0;
      /* A freshly assigned slot can hold new occupancy at an unchanged address. */
      if (previous[slot].addresses[face] != address ||
          (address && stagedIndex[neighbor] >= 0))
        dirty[slot] |= face == 2 || face == 3 ? INTERIOR : BORDER;
      previous[slot].addresses[face] = address;
    }
    changedParts |= dirty[slot];
  }
  if (buildCache) sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);

  for (uint32_t part = 0; part < 2; ++part) {
    if (!(changedParts & (1u << part))) continue;
    for (uint32_t phase = VOXEL_MESH_COUNT; phase <= VOXEL_MESH_EMIT; ++phase) {
      for (uint32_t slot = 0; slot < pool->capacity; ++slot) {
        if (!(dirty[slot] & (1u << part))) continue;
        sbgl_CachedMeshConstants constants = {
          .mask = addresses.mask + (size_t)slot * SBGL_VOXEL_MASK_STRIDE,
          .instances = addresses.instances + ((size_t)slot * SBGL_VOXEL_CACHED_STRIDE +
                       part * SBGL_VOXEL_MESH_CAPACITY) * 8,
          .count = addresses.counts + ((size_t)slot * 2 + part) * sizeof(uint32_t),
          .offsets = addresses.offsets + (size_t)slot * SBGL_VOXEL_COLUMN_BYTES,
          .occupancy = occupancy[slot],
          .neighbors = previous[slot],
          .worldY = (float)pool->positions[slot].y * SBGL_VOXEL_CHUNK_SIZE,
          .phase = phase,
          .border = part,
          .exposedSpans = exposedSpans,
        };
        sbgl_PushConstants(ctx, sizeof(constants), &constants);
        sbgl_DispatchCompute(ctx, 1, phase == VOXEL_MESH_PREFIX ? 1 : part ? 4 : 64, 1);
      }
      if (phase != VOXEL_MESH_EMIT || (part == 0 && (changedParts & BORDER)))
        sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
    }
  }
}

/**
 * @brief Records the staged chunks as three per-frame phases.
 * Phase one clears every new chunk, phase two generates every new chunk, and
 * phase three meshes new chunks and refreshes any affected resident meshes.
 */
static void voxel_stage_batched(sbgl_VoxelSystem* sys, uint64_t maskBaseAddr, uint64_t instBaseAddr,
                                uint64_t shellCountsBaseAddr, uint64_t columnBaseAddr,
                                sbgl_AABB* aabbPtr) {
  /* Phase one: clear the presence mask and instance counts of every new chunk. */
  size_t countBytes = sys->meshesPerSlot * sizeof(uint32_t);
  uint64_t occupancyBase = sys->cached_column_meshing
    ? sbgl_GetBufferDeviceAddress(sys->ctx, sys->occupancyBuf) : 0;
  for (uint32_t i = 0; i < sys->stagedCount; i++) {
    int32_t slot = sys->stagedSlot[i];
    if (!sys->pool->active[slot]) continue;
    sbgl_FillBuffer(sys->ctx, sys->maskBuf, (size_t)slot * 65536, 65536, 0);
    sbgl_FillBuffer(sys->ctx, sys->shellCountsBuf, (size_t)slot * countBytes, countBytes, 0);
    if (sys->cached_column_meshing) {
      sys->occupancy[slot] = 0;
      voxel_write_aabb(sys, slot, sys->stagedPos[i], aabbPtr);
    }
  }

  /* Make the clears visible to the generation kernel. */
  sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);

  /* Phase two: generate every new chunk with a single pipeline bind. */
  sbgl_BindComputePipeline(sys->ctx, sys->genPipe);
  for (uint32_t i = 0; i < sys->stagedCount; i++) {
    int32_t slot = sys->stagedSlot[i];
    sbgl_ivec3 pos = sys->stagedPos[i];
    if (!sys->pool->active[slot] || !sbgl_voxel_chunk_can_have_solid(pos)) continue;
    sbgl_GenPushConstants gpc = {
      .maskAddress = maskBaseAddr + ((uint64_t)slot * 65536),
      .offset = sbgl_Vec4Set((float)pos.x * SBGL_VOXEL_CHUNK_SIZE, (float)pos.y * SBGL_VOXEL_CHUNK_SIZE,
                             (float)pos.z * SBGL_VOXEL_CHUNK_SIZE, 0.0f),
      .seed = 42.0f
    };
    sbgl_PushConstants(sys->ctx, sizeof(gpc), &gpc);
    sbgl_DispatchCompute(sys->ctx, 4096, 1, 1);
    if (sys->cached_column_meshing)
      sys->occupancy[slot] = occupancyBase + (size_t)slot * SBGL_VOXEL_OCCUPANCY_BYTES;
  }

  /* Make the generated masks visible to the meshing kernel. */
  sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
  if (sys->cached_column_meshing) {
    sbgl_VoxelMeshAddresses addresses = {maskBaseAddr, instBaseAddr, shellCountsBaseAddr, columnBaseAddr};
    sbgl_voxel_mesh_cached(sys->ctx, sys->shellPipe, sys->pool, sys->stagedIndex,
                           sys->occupancy, sys->meshedNeighbors, sys->dirtyMeshes, addresses,
                           sys->cached_exposed_spans);
    return;
  }

  /* Phase three: mesh every new chunk with a single pipeline bind. */
  sbgl_BindComputePipeline(sys->ctx, sys->shellPipe);
  for (uint32_t phase = VOXEL_MESH_COUNT; phase <= VOXEL_MESH_EMIT; ++phase) {
    for (uint32_t i = 0; i < sys->stagedCount; i++) {
      int32_t slot = sys->stagedSlot[i];
      sbgl_ivec3 pos = sys->stagedPos[i];
      if (!sbgl_voxel_chunk_can_have_solid(pos)) continue;
      sbgl_ShellPushConstants spc = {
        .maskAddress = maskBaseAddr + ((uint64_t)slot * 65536),
        .instanceAddress = instBaseAddr + ((uint64_t)slot * 65536 * 8),
        .counterAddress = shellCountsBaseAddr + ((uint64_t)slot * 4),
        .columnAddress = columnBaseAddr + slot * SBGL_VOXEL_COLUMN_BYTES,
        .offset = sbgl_Vec4Set((float)pos.x * SBGL_VOXEL_CHUNK_SIZE, (float)pos.y * SBGL_VOXEL_CHUNK_SIZE,
                              (float)pos.z * SBGL_VOXEL_CHUNK_SIZE, 0.0f)
      };
      voxel_dispatch_mesh(sys->ctx, &spc, phase);
      if (phase == VOXEL_MESH_EMIT) voxel_write_aabb(sys, slot, pos, aabbPtr);
    }
    if (phase != VOXEL_MESH_EMIT)
      sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
  }
}

void sbgl_Voxel_Update(sbgl_VoxelSystem* sys, sbgl_Vec3 camera_pos) {
  if (sys->prioritize_view) {
    sbgl_BeginCompute(sys->ctx);
    if (!sbgl_GetActiveGraphicsContext(sys->ctx))
      return;
  }
  /*
   * The update phase performs camera-relative chunk management.
   * It identifies chunks that have entered the visibility radius and 
   * schedules them for generation in the compute pipelines.
   * The frame index is synchronized with the engine backend to ensure
   * correct double-buffering.
   */
  sys->frame_idx = sbgl_GetFrameIndex(sys->ctx);
  sbgl_GfxContext* profileGfx = sys->profile_recording
    ? sbgl_GetActiveGraphicsContext(sys->ctx) : NULL;
  if (profileGfx) sbgl_gfx_ProfileMark(profileGfx, SBGL_GFX_PROFILE_GENERATION_BEGIN);

  double currentTime = sbgl_GetTime(sys->ctx);
  float dt = (float)(currentTime - sys->last_update_time);
  sys->last_update_time = currentTime;

  sys->telemetry_timer += dt;
  sys->fps_frames++;

  sys->camera_pos = camera_pos;
  int camCX = (int)floorf(camera_pos.x / SBGL_VOXEL_CHUNK_SIZE);
  int camCY = (int)floorf(camera_pos.y / SBGL_VOXEL_CHUNK_SIZE);
  int camCZ = (int)floorf(camera_pos.z / SBGL_VOXEL_CHUNK_SIZE);

  int radius = (int)sys->chunk_radius;

  /* Always refresh timestamps for all slots that are within the visibility radius.
     This prevents the LRU pool from prematurely recycling chunks while the camera 
     is moving within a single chunk or stationary. */
  for (uint32_t i = 0; i < sys->pool->capacity; i++) {
    if (sys->pool->active[i]) {
      sbgl_ivec3 p = sys->pool->positions[i];
      if (abs(p.x - camCX) <= radius && abs(p.z - camCZ) <= radius && p.y >= (camCY - 1) && p.y <= (camCY + 2)) {
        sys->pool->last_used_frames[i] = sys->pool->current_frame;
      }
    }
  }

  /* Update logic is triggered only when the camera crosses a chunk boundary
     to minimize unnecessary CPU/GPU overhead. */
  bool changed_chunk = camCX != sys->last_cam_chunk.x ||
                       camCY != sys->last_cam_chunk.y || camCZ != sys->last_cam_chunk.z;
  if (changed_chunk || sys->generation_pending) {
    uint32_t budget = sys->prioritize_view && sys->total_frames != 0 ? 16 : UINT32_MAX;
    sbgl_BeginCompute(sys->ctx);
    sbgl_GfxContext* gfx = sbgl_GetActiveGraphicsContext(sys->ctx);
    if (gfx) sbgl_gfx_VoxelUpdateBarrier(gfx);

    uint64_t maskBaseAddr = sbgl_GetBufferDeviceAddress(sys->ctx, sys->maskBuf);
    uint64_t instBaseAddr = sbgl_GetBufferDeviceAddress(sys->ctx, sys->instBuf);
    uint64_t shellCountsBaseAddr = sbgl_GetBufferDeviceAddress(sys->ctx, sys->shellCountsBuf);
    uint64_t columnBaseAddr = sbgl_GetBufferDeviceAddress(sys->ctx, sys->columnBuf);

    sbgl_AABB* aabbPtr = (sbgl_AABB*)sbgl_MapBuffer(sys->ctx, sys->aabbBuf[sys->frame_idx]);

    /* Copy current persistent state from the CPU-side mirror to the new frame's GPU buffer. */
    if (aabbPtr) {
      memcpy(aabbPtr, sys->cpuAABB, sys->pool->capacity * sizeof(sbgl_AABB));
    }

    /* On the experimental path, spend the budget on frustum candidates first. */
    unsigned passes = sys->prioritize_view && sys->total_frames != 0 ? 2 : 1;

    bool batch = sys->batched_staging || sys->cached_column_meshing;
    if (batch) {
      sys->stagedCount = 0;
      memset(sys->stagedIndex, 0xff, sys->pool->capacity * sizeof(int32_t));
    }

    for (unsigned pass = 0; pass < passes && budget; pass++) {
    for (int dz = -radius; dz <= radius && budget; dz++) {
      for (int dx = -radius; dx <= radius && budget; dx++) {
        for (int dy = -1; dy <= 2 && budget; dy++) {
          sbgl_ivec3 pos = { camCX + dx, camCY + dy, camCZ + dz };
          if (passes == 2 && chunk_in_view(sys, pos) != (pass == 0))
            continue;

          bool is_new = false;
          int32_t slot = VoxelPool_AcquireSlot(sys->pool, pos, &is_new);

          if (is_new) {
            budget--;
            if (profileGfx) sys->profile[sys->frame_idx].sample.generated_chunks++;
            if (batch) {
              /* Defer the GPU work so every chunk can share the frame's barriers. */
              voxel_stage_record(sys, slot, pos);
            } else {
              voxel_stage_interleaved(sys, slot, pos, maskBaseAddr, instBaseAddr,
                                      shellCountsBaseAddr, columnBaseAddr);
              voxel_write_aabb(sys, slot, pos, aabbPtr);
            }
          }
        }
      }
    }
    }

    /* Legacy batched meshing does not depend on neighboring masks. */
    if (!sys->cached_column_meshing && sys->batched_staging && sys->stagedCount) {
      voxel_stage_batched(sys, maskBaseAddr, instBaseAddr, shellCountsBaseAddr,
                          columnBaseAddr, aabbPtr);
    }

    sys->generation_pending = budget == 0;

    /* Second pass: Deactivate slots that have left the visibility radius. 
       This prevents orphaned chunks from flickering or appearing in the wrong location. */
    for (uint32_t i = 0; i < sys->pool->capacity; i++) {
        if (sys->pool->active[i]) {
            sbgl_ivec3 p = sys->pool->positions[i];
            if (abs(p.x - camCX) > radius || abs(p.z - camCZ) > radius || p.y < (camCY - 1) || p.y > (camCY + 2)) {
                sys->pool->active[i] = 0;
                /* Reset the instance count on the GPU to immediately silence the chunk. */
                size_t countBytes = sys->meshesPerSlot * sizeof(uint32_t);
                sbgl_FillBuffer(sys->ctx, sys->shellCountsBuf, i * countBytes, countBytes, 0);
            }
        }
    }

    /* Cached meshes resolve neighbors only after the resident set is final. */
    if (sys->cached_column_meshing)
      voxel_stage_batched(sys, maskBaseAddr, instBaseAddr, shellCountsBaseAddr,
                          columnBaseAddr, aabbPtr);

    if (aabbPtr) sbgl_UnmapBuffer(sys->ctx, sys->aabbBuf[sys->frame_idx]);

    /* Ensure that the host-side updates to the AABB buffer are visible to the GPU
       before the culling and graphics phases begin. */
    sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_HOST_TO_COMPUTE);
    sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_HOST_TO_GRAPHICS);

    /* Ensure that the GPU-side clears from the deactivation pass are visible 
       before the culling phase starts. */
    sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);

    sbgl_EndCompute(sys->ctx);

    sys->last_cam_chunk = (sbgl_ivec3){ camCX, camCY, camCZ };
  } else {
    /* Even if the camera hasn't crossed a chunk boundary, we must still update the
       AABB buffer for the current frame by copying from the CPU-side mirror.
       This ensures that the culling shader always has a valid set of AABBs. */
    sbgl_AABB* aabbPtr = (sbgl_AABB*)sbgl_MapBuffer(sys->ctx, sys->aabbBuf[sys->frame_idx]);
    if (aabbPtr) {
      memcpy(aabbPtr, sys->cpuAABB, sys->pool->capacity * sizeof(sbgl_AABB));
      sbgl_UnmapBuffer(sys->ctx, sys->aabbBuf[sys->frame_idx]);
    }
    sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_HOST_TO_COMPUTE);
    sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_HOST_TO_GRAPHICS);
  }

  VoxelPool_UpdateFrame(sys->pool, sys->total_frames++);
  if (profileGfx) {
    for (uint32_t i = 0; i < sys->pool->capacity; i++)
      sys->profile[sys->frame_idx].sample.active_chunks += sys->pool->active[i] != 0;
    sbgl_gfx_ProfileMark(profileGfx, SBGL_GFX_PROFILE_GENERATION_END);
  }
}


void sbgl_Voxel_Cull(sbgl_VoxelSystem* sys, sbgl_Mat4 view_proj) {
  /*
   * Voxel culling follows a GPU-driven pipeline. A compute shader performs 
   * frustum culling on all managed chunks, populating an indirect draw buffer 
   * with commands for only the visible portions of the world.
   * This is done outside the main render pass to avoid validation errors.
   */
  sbgl_BeginCompute(sys->ctx);
  sbgl_GfxContext* profileGfx = sys->profile_recording
    ? sbgl_GetActiveGraphicsContext(sys->ctx) : NULL;
  if (profileGfx) sbgl_gfx_ProfileMark(profileGfx, SBGL_GFX_PROFILE_CULL_BEGIN);

  /* Ensure any prior host writes to mapped buffers are visible. */
  sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_HOST_TO_COMPUTE);

  /*
   * Retrieve the double-buffered GPU handles for the current frame.
   */
  sbgl_Buffer currCmds = sys->indirectCmdBuf[sys->frame_idx];
  sbgl_Buffer currCounts = sys->shellCountsBuf;

  /*
   * Bind the culling pipeline and upload the camera and frustum metadata via 
   * push constants.
   */
  sbgl_BindComputePipeline(sys->ctx, sys->cullPipe);

  sbgl_VoxelCullConstants cpc = {0};
  cpc.viewProj = view_proj;
  cpc.aabbAddress = sbgl_GetBufferDeviceAddress(sys->ctx, sys->aabbBuf[sys->frame_idx]);
  cpc.commandAddress = sbgl_GetBufferDeviceAddress(sys->ctx, currCmds);
  cpc.countsAddress = sbgl_GetBufferDeviceAddress(sys->ctx, currCounts);
  cpc.cameraPos = sbgl_Vec4Set(sys->camera_pos.x, sys->camera_pos.y, sys->camera_pos.z, 1.0f);
  cpc.maxDistance = (float)(sys->chunk_radius + 1) * SBGL_VOXEL_CHUNK_SIZE * 1.5f;
  cpc.meshesPerSlot = sys->meshesPerSlot;
  cpc.slotCount = sys->pool->capacity;
  cpc.instanceStride = sbgl_Voxel_GetInstanceStride(sys);

  sbgl_PushConstants(sys->ctx, sizeof(cpc), &cpc);

  /*
   * Dispatch the culling kernel. Each workgroup processes a subset of the 
   * total chunk slots available in the pool.
   */
  uint32_t groupCount = (sys->pool->capacity + 63) / 64;
  sbgl_DispatchCompute(sys->ctx, groupCount, 1, 1);

  /*
   * Inject memory barriers to ensure that the indirect command buffer and 
   * graphics pipelines can safely consume the results of the compute culling.
   */
  sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_INDIRECT);
  sbgl_MemoryBarrier(sys->ctx, SBGL_BARRIER_COMPUTE_TO_GRAPHICS);

  if (profileGfx) {
    sbgl_gfx_ProfileMark(profileGfx, SBGL_GFX_PROFILE_CULL_END);
    /* The readback is performed only after this slot's submission fence signals. */
    sbgl_gfx_ProfileHostBarrier(profileGfx);
  }
  sbgl_EndCompute(sys->ctx);
}

void sbgl_Voxel_Render(sbgl_VoxelSystem* sys) {
  /*
   * Issue the multi-draw indirect call. The GPU will execute the array of 
   * commands generated by the culling phase in a single submission.
   * This must be called inside the dynamic rendering pass.
   */
  sbgl_Buffer currCmds = sys->indirectCmdBuf[sys->frame_idx];
  sbgl_DrawIndirect(sys->ctx, currCmds, 0, sys->pool->capacity * sys->meshesPerSlot);

  /*
   * Handle telemetry reporting if enabled.
   */
  if (sys->enable_telemetry && sys->telemetry_timer >= 1.0f) {
    uint32_t visibleCount = 0;
    uint32_t totalInstances = 0;
    sbgl_IndirectCommand* cmds = (sbgl_IndirectCommand*)sbgl_MapBuffer(sys->ctx, currCmds);
    if (cmds) {
      for (uint32_t i = 0; i < sys->pool->capacity; i++) {
        uint32_t first = i * sys->meshesPerSlot;
        uint32_t count = cmds[first].instanceCount;
        if (sys->meshesPerSlot == 2) count += cmds[first + 1].instanceCount;
        if (count) {
          visibleCount++;
          totalInstances += count;
        }
      }
      sbgl_UnmapBuffer(sys->ctx, currCmds);
    }

    printf("FPS: %u | GPU: %.2fms | Visible: %u/%u | Instances: %u\n", 
           sys->fps_frames, 
           sbgl_GetTelemetry(sys->ctx).gpu_render_time, 
           visibleCount, 
           sys->pool->capacity,
           totalInstances);
    
    sys->telemetry_timer = 0.0f;
    sys->fps_frames = 0;
  }
}

void sbgl_Voxel_Destroy(sbgl_VoxelSystem* sys) {
  /*
   * GPU resources are released back to the driver before the context 
   * handle itself is discarded.
   */
  if (!sys) return;

  /*
   * Ensure the GPU is no longer accessing the resources before destruction.
   */
  sbgl_DeviceWaitIdle(sys->ctx);

  if (sys->genPipe) sbgl_DestroyComputePipeline(sys->ctx, sys->genPipe);
  if (sys->shellPipe) sbgl_DestroyComputePipeline(sys->ctx, sys->shellPipe);
  if (sys->cullPipe) sbgl_DestroyComputePipeline(sys->ctx, sys->cullPipe);

  if (sys->maskBuf) sbgl_DestroyBuffer(sys->ctx, sys->maskBuf);
  if (sys->instBuf) sbgl_DestroyBuffer(sys->ctx, sys->instBuf);
  if (sys->columnBuf) sbgl_DestroyBuffer(sys->ctx, sys->columnBuf);
  if (sys->occupancyBuf) sbgl_DestroyBuffer(sys->ctx, sys->occupancyBuf);
  if (sys->materialPaletteBuf) sbgl_DestroyBuffer(sys->ctx, sys->materialPaletteBuf);
  for (int i = 0; i < 2; ++i) {
    if (sys->aabbBuf[i]) sbgl_DestroyBuffer(sys->ctx, sys->aabbBuf[i]);
  }

  if (sys->shellCountsBuf) sbgl_DestroyBuffer(sys->ctx, sys->shellCountsBuf);
  for (int i = 0; i < 2; ++i) {
    if (sys->indirectCmdBuf[i]) sbgl_DestroyBuffer(sys->ctx, sys->indirectCmdBuf[i]);
  }

  sbl_arena_free(&sys->poolArena);
  /* The sys struct itself is allocated from the context arena and is freed
     when the context is shut down. */
}

uint64_t sbgl_Voxel_GetAABBAddress(sbgl_VoxelSystem* sys) {
  if (!sys) return 0;
  return sbgl_GetBufferDeviceAddress(sys->ctx, sys->aabbBuf[sys->frame_idx]);
}

uint32_t sbgl_Voxel_GetInstanceStride(const sbgl_VoxelSystem* sys) {
  return sys->cached_column_meshing ? SBGL_VOXEL_CACHED_STRIDE : SBGL_VOXEL_MESH_CAPACITY;
}

uint64_t sbgl_Voxel_GetInstanceAddress(sbgl_VoxelSystem* sys) {
  if (!sys) return 0;
  return sbgl_GetBufferDeviceAddress(sys->ctx, sys->instBuf);
}

uint64_t sbgl_Voxel_GetPaletteAddress(sbgl_VoxelSystem* sys) {
  if (!sys) return 0;
  return sbgl_GetBufferDeviceAddress(sys->ctx, sys->materialPaletteBuf);
}

