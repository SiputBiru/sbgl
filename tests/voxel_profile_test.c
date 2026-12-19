#include "test_check.h"
#include "sbgl.h"
#include "sbgl_math.h"
#include "sbgl_voxel.h"
#include "voxel/sbgl_voxel_profile.h"
#include <math.h>

static void accept_sample(sbgl_VoxelProfileSample sample, bool seen[4]) {
  TEST_CHECK(sample.frame < 4 && !seen[sample.frame]);
  seen[sample.frame] = true;
  TEST_CHECK(sample.generated_chunks == (sample.frame == 0 || sample.frame == 2 ? 4u : 0u));
  TEST_CHECK(sample.active_chunks == 4);
  TEST_CHECK(sample.counts_valid && sample.visible_chunks <= 64);
  if (sample.generation_valid) TEST_CHECK(isfinite(sample.generation_ms) && sample.generation_ms > 0);
  if (sample.cull_valid) TEST_CHECK(isfinite(sample.cull_ms) && sample.cull_ms > 0);
  if (sample.render_valid) TEST_CHECK(isfinite(sample.render_ms) && sample.render_ms > 0);
}

int main(void) {
  sbgl_InitResult init = sbgl_Init(128, 128, "Voxel profile test");
  TEST_CHECK(init.error == SBGL_SUCCESS);
  sbgl_Context* ctx = init.ctx;
  sbgl_VoxelConfig config = { .max_slots = 64, .chunk_radius = 0, .enable_telemetry = false };
  sbgl_VoxelSystem* sys = sbgl_Voxel_Create(ctx, &config);
  TEST_CHECK(sys);
  sbgl_voxel_profile_enable(sys);
  bool seen[4] = { false };

  for (uint32_t frame = 0; frame < 4; frame++) {
    sbgl_BeginCompute(ctx);
    sbgl_VoxelProfileSample previous;
    bool hasPrevious = false;
    TEST_CHECK(sbgl_voxel_profile_begin(sys, frame, &previous, &hasPrevious));
    if (hasPrevious) accept_sample(previous, seen);
    sbgl_Voxel_Update(sys, sbgl_Vec3Set(frame < 2 ? 0.0f : 256.0f, 0, 0));
    sbgl_Voxel_Cull(sys, sbgl_Mat4Identity());
    sbgl_BeginDrawing(ctx);
    sbgl_EndDrawing(ctx);
    TEST_CHECK(sbgl_GetResult(ctx) == SBGL_SUCCESS);
    sbgl_voxel_profile_submitted(sys);
  }

  sbgl_DeviceWaitIdle(ctx);
  sbgl_VoxelProfileSample remaining[SBGL_VOXEL_PROFILE_SLOTS];
  uint32_t count = sbgl_voxel_profile_drain(sys, remaining);
  for (uint32_t i = 0; i < count; i++) accept_sample(remaining[i], seen);
  for (uint32_t i = 0; i < 4; i++) TEST_CHECK(seen[i]);
  TEST_CHECK(sbgl_voxel_profile_drain(sys, remaining) == 0);
  sbgl_Voxel_Destroy(sys);
  sbgl_Shutdown(ctx);
  return 0;
}
