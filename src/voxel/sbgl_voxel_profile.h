#ifndef SBGL_VOXEL_PROFILE_H
#define SBGL_VOXEL_PROFILE_H

/* Private instrumentation for the voxel example, not part of the public API. */
#include "sbgl_voxel.h"

#define SBGL_VOXEL_PROFILE_SLOTS 2

typedef struct {
  uint64_t frame;
  uint32_t generated_chunks;
  uint32_t active_chunks;
  uint32_t visible_chunks;
  uint64_t instances;
  bool counts_valid;
  bool generation_valid;
  bool cull_valid;
  bool render_valid;
  double generation_ms; /* Generation, clears, barriers, and meshing together. */
  double cull_ms;
  double render_ms;
} sbgl_VoxelProfileSample;

void sbgl_voxel_profile_enable(sbgl_VoxelSystem* sys);
void sbgl_voxel_set_generation_view(sbgl_VoxelSystem* sys, sbgl_Mat4 view_proj);

/* Call after BeginCompute. An older sample, if present, has completed its fence. */
bool sbgl_voxel_profile_begin(sbgl_VoxelSystem* sys, uint64_t frame,
                              sbgl_VoxelProfileSample* completed, bool* has_completed);

/* Call only after a successful EndDrawing. */
void sbgl_voxel_profile_submitted(sbgl_VoxelSystem* sys);

/* Call after DeviceWaitIdle to collect remaining submitted frame slots. */
uint32_t sbgl_voxel_profile_drain(sbgl_VoxelSystem* sys,
                                  sbgl_VoxelProfileSample completed[SBGL_VOXEL_PROFILE_SLOTS]);

#endif
