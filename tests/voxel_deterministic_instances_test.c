#include <sbgl.h>
#include <stdio.h>
#include <string.h>
#include "voxel_mesh.h"

typedef struct {
  uint64_t maskAddress, instanceAddress, counterAddress, columnAddress;
  sbgl_Vec4 offset;
  uint32_t phase;
} MeshPushConstants;

int main(void) {
  static uint32_t mask[8192];
  /* Two runs in the first column, then a run across the x-word boundary
     and one in the last z row. The last run ends at the chunk boundary. */
  const uint32_t ids[] = {0, 64, 256, (1u << 12) | 32, (63u << 12) | (63u << 6) | 63};
  for (unsigned i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i)
    mask[ids[i] >> 5] |= 1u << (ids[i] & 31u);

  sbgl_InitResult init = sbgl_Init(100, 100, "Deterministic voxel mesh");
  if (init.error != SBGL_SUCCESS) return 1;
  sbgl_Context* ctx = init.ctx;
  sbgl_Shader shader = sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_COMPUTE,
                                     (const uint32_t*)voxel_mesh_comp_spv, voxel_mesh_comp_spv_len);
  sbgl_ComputePipeline pipeline = shader ? sbgl_CreateComputePipeline(ctx, shader) : 0;
  sbgl_Buffer occupancy = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE, sizeof(mask), mask);
  sbgl_Buffer instances = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE | SBGL_BUFFER_USAGE_TRANSFER_DST,
                                           65536 * 8, NULL);
  sbgl_Buffer counter = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE | SBGL_BUFFER_USAGE_TRANSFER_DST,
                                         sizeof(uint32_t), NULL);
  sbgl_Buffer columns = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE, 4096 * sizeof(uint32_t), NULL);
  /* A second mask for the capacity check: every other y level is solid in all
     4096 columns, so the mesher finds 131072 runs, twice the instance capacity. */
  static uint32_t fullMask[8192];
  for (unsigned w = 0; w < 8192; ++w)
    for (unsigned b = 0; b < 32; ++b)
      if (((w * 32 + b) >> 6) % 2 == 0) fullMask[w] |= 1u << b;
  sbgl_Buffer fullOccupancy = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE,
                                                sizeof(fullMask), fullMask);
  int failed = !pipeline || !occupancy || !instances || !counter || !columns || !fullOccupancy;
  /* An empty scene reuses the same buffers after the populated run, so it also
     proves the counter is reset by the prefix phase rather than accumulated. */
  static uint32_t emptyMask[8192];
  sbgl_Buffer emptyOccupancy = sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_STORAGE,
                                                 sizeof(emptyMask), emptyMask);
  failed = failed || !emptyOccupancy;
  uint32_t first[8];
  const uint32_t expected[] = {
    (2u << 18) | (3u << 26),
    ids[2] | (1u << 18) | (3u << 26),
    ids[3] | (1u << 18) | (3u << 26),
    ids[4] | (1u << 18) | (2u << 26)
  };

  for (unsigned run = 0; run < 2 && !failed; ++run) {
    MeshPushConstants push = {
      .maskAddress = sbgl_GetBufferDeviceAddress(ctx, occupancy),
      .instanceAddress = sbgl_GetBufferDeviceAddress(ctx, instances),
      .counterAddress = sbgl_GetBufferDeviceAddress(ctx, counter),
      .columnAddress = sbgl_GetBufferDeviceAddress(ctx, columns)
    };
    sbgl_BeginCompute(ctx);
    sbgl_FillBuffer(ctx, instances, 0, sizeof(first), UINT32_MAX);
    sbgl_FillBuffer(ctx, counter, 0, sizeof(uint32_t), UINT32_MAX);
    sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
    sbgl_BindComputePipeline(ctx, pipeline);
    for (push.phase = 0; push.phase < 3; ++push.phase) {
      sbgl_PushConstants(ctx, sizeof(push), &push);
      sbgl_DispatchCompute(ctx, 1, push.phase == 1 ? 1 : 64, 1);
      sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
    }
    sbgl_EndCompute(ctx);
    sbgl_EndDrawing(ctx);
    sbgl_DeviceWaitIdle(ctx);

    const uint32_t* count = sbgl_MapBuffer(ctx, counter);
    const uint32_t* data = sbgl_MapBuffer(ctx, instances);
    failed = !count || !data || *count != 4;
    if (!failed) {
      for (unsigned i = 0; i < 4; ++i)
        if (data[i * 2] != expected[i]) failed = 1;
      if (run == 0) memcpy(first, data, sizeof(first));
      else if (memcmp(first, data, sizeof(first)) != 0) failed = 1;
    }
    if (data) sbgl_UnmapBuffer(ctx, instances);
    if (count) sbgl_UnmapBuffer(ctx, counter);
  }

  /* A scene with no solid voxels after the populated run: the count must be
     zero and no instance may be written. */
  for (unsigned phase = 0; phase < 3 && !failed; ++phase) {
    MeshPushConstants push = {
      .maskAddress = sbgl_GetBufferDeviceAddress(ctx, emptyOccupancy),
      .instanceAddress = sbgl_GetBufferDeviceAddress(ctx, instances),
      .counterAddress = sbgl_GetBufferDeviceAddress(ctx, counter),
      .columnAddress = sbgl_GetBufferDeviceAddress(ctx, columns)
    };
    sbgl_BeginCompute(ctx);
    sbgl_FillBuffer(ctx, instances, 0, sizeof(first), UINT32_MAX);
    sbgl_FillBuffer(ctx, counter, 0, sizeof(uint32_t), 0);
    sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
    sbgl_BindComputePipeline(ctx, pipeline);
    push.phase = phase;
    sbgl_PushConstants(ctx, sizeof(push), &push);
    sbgl_DispatchCompute(ctx, 1, phase == 1 ? 1 : 64, 1);
    sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
    sbgl_EndCompute(ctx);
    sbgl_EndDrawing(ctx);
    sbgl_DeviceWaitIdle(ctx);

    const uint32_t* count = sbgl_MapBuffer(ctx, counter);
    const uint32_t* data = sbgl_MapBuffer(ctx, instances);
    failed = !count || !data || *count != 0;
    if (!failed) {
      for (unsigned i = 0; i < 8; ++i)
        if (data[i] != UINT32_MAX) failed = 1;
    }
    if (data) sbgl_UnmapBuffer(ctx, instances);
    if (count) sbgl_UnmapBuffer(ctx, counter);
  }

  /* 131072 runs against a 65536-instance capacity: writes past the capacity
     are clipped, so the first and last writable entries stay valid. */
  {
    MeshPushConstants push = {
      .maskAddress = sbgl_GetBufferDeviceAddress(ctx, fullOccupancy),
      .instanceAddress = sbgl_GetBufferDeviceAddress(ctx, instances),
      .counterAddress = sbgl_GetBufferDeviceAddress(ctx, counter),
      .columnAddress = sbgl_GetBufferDeviceAddress(ctx, columns)
    };
    sbgl_BeginCompute(ctx);
    sbgl_FillBuffer(ctx, counter, 0, sizeof(uint32_t), 0);
    sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
    sbgl_BindComputePipeline(ctx, pipeline);
    for (push.phase = 0; push.phase < 3; ++push.phase) {
      sbgl_PushConstants(ctx, sizeof(push), &push);
      sbgl_DispatchCompute(ctx, 1, push.phase == 1 ? 1 : 64, 1);
      sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
    }
    sbgl_EndCompute(ctx);
    sbgl_EndDrawing(ctx);
    sbgl_DeviceWaitIdle(ctx);

    const uint32_t* count = sbgl_MapBuffer(ctx, counter);
    const uint32_t* data = sbgl_MapBuffer(ctx, instances);
    failed = !count || !data || *count != 131072u;
    if (!failed) {
      /* Every column holds 32 runs, so instance 65534 is run 30 of column
         (z=31, x=63), the y=60 run. Writes past 65535 are clipped. */
      if (data[0] != ((1u << 18) | (3u << 26))) failed = 1;
      /* Run 1 of the first column is its y=2 run; the (z=1, x=0) column
         only starts at instance 32. */
      if (data[2] != ((2u << 6) | (1u << 18) | (3u << 26))) failed = 1;
      /* Runs at y=60 sit above the stone threshold, hence material 2. */
      uint32_t last = (31u << 12) | (60u << 6) | 63u;
      if (data[65534 * 2] != (last | (1u << 18) | (2u << 26))) failed = 1;
    }
    if (data) sbgl_UnmapBuffer(ctx, instances);
    if (count) sbgl_UnmapBuffer(ctx, counter);
  }

  if (pipeline) sbgl_DestroyComputePipeline(ctx, pipeline);
  if (shader) sbgl_DestroyShader(ctx, shader);
  if (emptyOccupancy) sbgl_DestroyBuffer(ctx, emptyOccupancy);
  if (fullOccupancy) sbgl_DestroyBuffer(ctx, fullOccupancy);
  if (columns) sbgl_DestroyBuffer(ctx, columns);
  if (counter) sbgl_DestroyBuffer(ctx, counter);
  if (instances) sbgl_DestroyBuffer(ctx, instances);
  if (occupancy) sbgl_DestroyBuffer(ctx, occupancy);
  sbgl_Shutdown(ctx);
  if (failed) fprintf(stderr, "Voxel mesh count or ordered instance data did not match\n");
  return failed;
}
