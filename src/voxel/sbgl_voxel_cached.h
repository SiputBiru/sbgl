#ifndef SBGL_VOXEL_CACHED_H
#define SBGL_VOXEL_CACHED_H

#include "sbgl.h"
#include "sbgl_pool.h"

#define SBGL_VOXEL_MASK_STRIDE 65536u
#define SBGL_VOXEL_COLUMN_BYTES (64u * 64u * sizeof(uint32_t))
#define SBGL_VOXEL_OCCUPANCY_BYTES (64u * 64u * sizeof(uint64_t))
#define SBGL_VOXEL_MESH_CAPACITY 65536u
/* Four sides with 64 columns and at most 32 exposed runs per column. */
#define SBGL_VOXEL_BORDER_CAPACITY (4u * 64u * 32u)
#define SBGL_VOXEL_CACHED_STRIDE (SBGL_VOXEL_MESH_CAPACITY + SBGL_VOXEL_BORDER_CAPACITY)

typedef struct {
  uint64_t addresses[6];
} sbgl_VoxelNeighbors;

typedef struct {
  uint64_t mask, instances, counts, offsets;
} sbgl_VoxelMeshAddresses;

typedef struct {
  sbgl_Mat4 viewProj;
  uint64_t aabbAddress;
  uint64_t commandAddress;
  uint64_t countsAddress;
  float _pad[2];
  sbgl_Vec4 cameraPos;
  float maxDistance;
  uint32_t meshesPerSlot;
  uint32_t slotCount;
  uint32_t instanceStride;
} sbgl_VoxelCullConstants;

bool sbgl_voxel_chunk_can_have_solid(sbgl_ivec3 pos);

/* stagedIndex is nonnegative for newly assigned slots. Only active slots with
 * a nonzero occupancy address participate. Call after writing their masks. */
void sbgl_voxel_mesh_cached(sbgl_Context* ctx, sbgl_ComputePipeline pipeline,
                            const VoxelPool* pool, const int32_t* stagedIndex,
                            const uint64_t* occupancy, sbgl_VoxelNeighbors* previous,
                            uint8_t* dirty, sbgl_VoxelMeshAddresses addresses, bool exposedSpans);

#endif
