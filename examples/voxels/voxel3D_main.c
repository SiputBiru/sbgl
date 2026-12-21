/**
 * @file voxel3D_main.c
 * @brief Zero-Sync Infinite Voxel Engine Flagship Example (Refactored).
 */

#include "core/sbgl_platform.h"
#include "sbgl.h"
#include "sbgl_camera.h"
#include "sbgl_math.h"
#include "sbgl_voxel.h"
#include "voxel3D_frag.h"
#include "voxel3D_vert.h"
#include "voxel_benchmark.h"
#include <math.h>
#include <stdio.h>

/**
 * @brief Push constants for the graphics pipeline.
 */
typedef struct {
  sbgl_Mat4 viewProj;
  uint64_t aabbAddress;
  uint64_t voxelDataAddress;
  uint64_t paletteAddress;
  uint32_t instanceStride;
} RenderPushConstants;

int main(int argc, char **argv) {
  VoxelBenchmarkOptions benchmarkOptions;
  if (!voxel_benchmark_parse(argc, argv, &benchmarkOptions)) {
    fprintf(stderr,
            "Usage: %s [--benchmark [--warmup N] [--stationary N] "
            "[--moving N] [--csv FILE] [--validation] "
            "[--scenario original|forward|reverse] "
            "[--generation-mode uncapped|view-first-16] "
            "[--voxel-staging interleaved|batched]] "
            "[--voxel-meshing cubes|cached-columns|cached-spans]\n",
            argv[0]);
    return 2;
  }
  /*
   * Initialize the SBgl framework with a standard window configuration.
   */
  sbgl_InitConfig initConfig = sbgl_DefaultInitConfig;
  initConfig.windowWidth = 1280;
  initConfig.windowHeight = 720;
  initConfig.windowTitle = "SBgl Zero-Sync Infinite Voxels";
  if (benchmarkOptions.enabled)
    initConfig.enableValidation = benchmarkOptions.validation;
  /* Platform clocks do not depend on a window, so initialization can be timed
   * too. */
  uint64_t initStart =
      benchmarkOptions.enabled ? sbgl_os_GetPerfCount(NULL) : 0;
  sbgl_InitResult res = sbgl_InitWithConfig(&initConfig);
  uint64_t initEnd = benchmarkOptions.enabled ? sbgl_os_GetPerfCount(NULL) : 0;
  if (res.error != SBGL_SUCCESS) {
    return 1;
  }
  sbgl_Context *ctx = res.ctx;
  double initMs = benchmarkOptions.enabled
                      ? (double)(initEnd - initStart) * 1000.0 /
                            (double)sbgl_os_GetPerfFreq(NULL)
                      : 0.0;
  double setupStart = benchmarkOptions.enabled ? sbgl_GetTime(ctx) : 0.0;

  /*
   * Create the voxel system. This encapsulates all GPU resource management,
   * compute pipelines, and chunk management logic.
   */
  sbgl_VoxelConfig vConfig = {.max_slots = 256,
                              .chunk_radius = 3,
                              .enable_telemetry = !benchmarkOptions.enabled,
                              .cached_column_meshing = benchmarkOptions.meshing != VOXEL_MESH_CUBES,
                              .cached_exposed_spans = benchmarkOptions.meshing == VOXEL_MESH_CACHED_SPANS,
                              .batched_staging = benchmarkOptions.staging ==
                                                 VOXEL_STAGING_BATCHED};
  sbgl_VoxelSystem *voxelSys = sbgl_Voxel_Create(ctx, &vConfig);

  if (!voxelSys) {
    fprintf(stderr, "Failed to initialize VoxelSystem\n");
    sbgl_Shutdown(ctx);
    return 1;
  }

  /*
   * Load the shaders for the final rendering pass.
   * Note: The compute shaders are managed internally by the voxel system.
   */
  sbgl_Shader vertShader =
      sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_VERTEX,
                      (const uint32_t *)voxel3D_vert_spv, voxel3D_vert_spv_len);
  sbgl_Shader fragShader =
      sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_FRAGMENT,
                      (const uint32_t *)voxel3D_frag_spv, voxel3D_frag_spv_len);

  if (vertShader == SBGL_INVALID_HANDLE || fragShader == SBGL_INVALID_HANDLE) {
    fprintf(stderr, "Failed to load graphics shaders\n");
    sbgl_Voxel_Destroy(voxelSys);
    sbgl_Shutdown(ctx);
    return 1;
  }

  /*
   * Configure the graphics pipeline for voxel rendering.
   */
  sbgl_Pipeline renderPipe = sbgl_CreatePipeline(
      ctx, &(sbgl_PipelineConfig){.vertexShader = vertShader,
                                  .fragmentShader = fragShader});

  if (renderPipe == SBGL_INVALID_HANDLE) {
    fprintf(stderr, "Failed to create graphics pipeline\n");
    sbgl_Voxel_Destroy(voxelSys);
    sbgl_Shutdown(ctx);
    return 1;
  }

  /*
   * Create a simple index buffer for the unit cube.
   * This is used as the geometry template for all voxel instances.
   */
  uint32_t idxs[36];
  for (uint32_t i = 0; i < 36; i++)
    idxs[i] = i;
  sbgl_Buffer iBuf =
      sbgl_CreateBuffer(ctx, SBGL_BUFFER_USAGE_INDEX, sizeof(idxs), idxs);
  if (iBuf == SBGL_INVALID_HANDLE) {
    fprintf(stderr, "Failed to create index buffer\n");
    sbgl_Voxel_Destroy(voxelSys);
    sbgl_DestroyPipeline(ctx, renderPipe);
    sbgl_DestroyShader(ctx, vertShader);
    sbgl_DestroyShader(ctx, fragShader);
    sbgl_Shutdown(ctx);
    return 1;
  }

  VoxelBenchmark benchmark = {0};
  double setupMs = benchmarkOptions.enabled
                       ? (sbgl_GetTime(ctx) - setupStart) * 1000.0
                       : 0.0;
  if (benchmarkOptions.enabled) {
    if (!voxel_benchmark_init(&benchmark, &benchmarkOptions)) {
      fprintf(stderr, "Failed to allocate benchmark samples\n");
      sbgl_DeviceWaitIdle(ctx);
      sbgl_Voxel_Destroy(voxelSys);
      sbgl_DestroyPipeline(ctx, renderPipe);
      sbgl_DestroyShader(ctx, vertShader);
      sbgl_DestroyShader(ctx, fragShader);
      sbgl_DestroyBuffer(ctx, iBuf);
      sbgl_Shutdown(ctx);
      return 1;
    }
    sbgl_voxel_profile_enable(voxelSys);
  }

  /*
   * Setup the interactive camera system.
   */
  sbgl_Camera camera =
      sbgl_CameraPerspective(0.8f, 1280.0f / 720.0f, 0.1f, 10000.0f);
  camera.position = sbgl_Vec3Set(0.0f, 400.0f, -800.0f);
  camera.target = sbgl_Vec3Set(0.0f, 128.0f, 0.0f);

  float pitch = -0.4f, yaw = SBGL_PI / 2.0f;
  float targetPitch = pitch, targetYaw = yaw;
  const float mouseLookTimeConstant = 0.012f;
  uint32_t movementStart =
      benchmarkOptions.warmup + benchmarkOptions.stationary;
  bool mouseLocked = false;
  float moveSpeed = 400.0f, sensitivity = 0.005f;
  double lastTime = sbgl_GetTime(ctx);
  double lastLookTime = lastTime;

  if (!benchmarkOptions.enabled) {
    printf("--- Voxel Controls ---\n");
    printf("W/A/S/D: Move\n");
    printf("Q/E: Vertical Move\n");
    printf("TAB: Lock/Unlock Mouse\n");
    printf("ESC: Exit\n");
    printf("----------------------\n");
  }

  uint32_t benchmarkFrame = 0, skippedFrames = 0;
  bool benchmarkOk = true;
  while (!sbgl_WindowShouldClose(ctx) &&
         (!benchmarkOptions.enabled || benchmarkFrame < benchmark.count)) {
    double currentTime = sbgl_GetTime(ctx);
    float dt = (float)(currentTime - lastTime);
    lastTime = currentTime;

    /* Ensure event polling and GPU command buffer start happen before input
     * query */
    sbgl_BeginCompute(ctx);
    double afterBegin = sbgl_GetTime(ctx);

    if (benchmarkOptions.enabled) {
      sbgl_VoxelProfileSample completed;
      bool hasCompleted;
      if (!sbgl_voxel_profile_begin(voxelSys, benchmarkFrame, &completed,
                                    &hasCompleted)) {
        sbgl_Result result = sbgl_GetResult(ctx);
        sbgl_EndDrawing(ctx);
        if (result != SBGL_SUCCESS || ++skippedFrames > 120) {
          fprintf(stderr, "Benchmark could not start a frame (result %d)\n",
                  result);
          benchmarkOk = false;
          break;
        }
        continue;
      }
      if (hasCompleted && !voxel_benchmark_complete(&benchmark, &completed)) {
        fprintf(stderr, "Duplicate or invalid completed benchmark frame\n");
        benchmarkOk = false;
        break;
      }
    }

    const sbgl_InputState *input = sbgl_GetInputState(ctx);
    if (!benchmarkOptions.enabled && input->keysDown[SBGL_KEY_ESCAPE])
      break;

    /* Handle Mouse Locking */
    if (!benchmarkOptions.enabled && input->keysPressed[SBGL_KEY_TAB]) {
      mouseLocked = !mouseLocked;
      sbgl_SetMouseMode(ctx, mouseLocked ? SBGL_MOUSE_MODE_CAPTURED
                                         : SBGL_MOUSE_MODE_NORMAL);
      targetYaw = yaw;
      targetPitch = pitch;
    }

    /* Smooth both axes with the same time-based weight so the camera reaches
     * the accumulated mouse angle independently of the render cadence. */
    if (mouseLocked) {
      targetYaw += (float)input->mouseDeltaX * sensitivity;
      targetPitch -= (float)input->mouseDeltaY * sensitivity;
      targetPitch = fminf(1.5f, fmaxf(-1.5f, targetPitch));

      float lookDt = (float)(afterBegin - lastLookTime);
      float weight = -expm1f(-lookDt / mouseLookTimeConstant);
      yaw += (targetYaw - yaw) * weight;
      pitch += (targetPitch - pitch) * weight;
    }
    lastLookTime = afterBegin;

    if (benchmarkOptions.enabled &&
        benchmarkOptions.scenario != VOXEL_ORIGINAL &&
        benchmarkFrame >= movementStart) {
      uint32_t step = benchmarkFrame - movementStart;
      yaw = benchmarkOptions.scenario == VOXEL_REVERSE && step >= 3 ? SBGL_PI
                                                                    : 0.0f;
    }
    sbgl_Vec3 front = sbgl_Vec3Normalize(sbgl_Vec3Set(
        cosf(yaw) * cosf(pitch), sinf(pitch), sinf(yaw) * cosf(pitch)));
    sbgl_Vec3 right =
        sbgl_Vec3Normalize(sbgl_Vec3Cross(front, sbgl_Vec3Set(0, 1, 0)));
    float velocity = moveSpeed * dt;

    /* Handle Movement */
    if (benchmarkOptions.enabled)
      camera.position.x =
          voxel_benchmark_camera_x(&benchmarkOptions, benchmarkFrame);
    if (!benchmarkOptions.enabled && input->keysDown[SBGL_KEY_W])
      camera.position =
          sbgl_Vec3Add(camera.position, sbgl_Vec3Mul(front, velocity));
    if (!benchmarkOptions.enabled && input->keysDown[SBGL_KEY_S])
      camera.position =
          sbgl_Vec3Sub(camera.position, sbgl_Vec3Mul(front, velocity));
    if (!benchmarkOptions.enabled && input->keysDown[SBGL_KEY_A])
      camera.position =
          sbgl_Vec3Sub(camera.position, sbgl_Vec3Mul(right, velocity));
    if (!benchmarkOptions.enabled && input->keysDown[SBGL_KEY_D])
      camera.position =
          sbgl_Vec3Add(camera.position, sbgl_Vec3Mul(right, velocity));
    if (!benchmarkOptions.enabled && input->keysDown[SBGL_KEY_Q])
      camera.position.y -= velocity;
    if (!benchmarkOptions.enabled && input->keysDown[SBGL_KEY_E])
      camera.position.y += velocity;

    camera.target = sbgl_Vec3Add(camera.position, front);
    camera.up = sbgl_Vec3Normalize(sbgl_Vec3Cross(right, front));

    int width, height;
    sbgl_GetWindowSize(ctx, &width, &height);
    if (benchmarkOptions.enabled && benchmarkFrame > 0 &&
        (width != benchmark.frames[0].width ||
         height != benchmark.frames[0].height)) {
      fprintf(stderr, "Benchmark aborted: drawable size changed\n");
      benchmarkOk = false;
      break;
    }
    camera.aspect = (float)width / (float)height;

    sbgl_Mat4 viewProj = sbgl_Mat4Mul(sbgl_CameraGetProjection(&camera),
                                      sbgl_CameraGetView(&camera));

    /*
     * Perform the voxel system update.
     * This dispatches compute shaders only if the camera crosses a chunk
     * boundary.
     */
    double updateStart = benchmarkOptions.enabled ? sbgl_GetTime(ctx) : 0.0;
    if (benchmarkOptions.view_first)
      sbgl_voxel_set_generation_view(voxelSys, viewProj);
    sbgl_Voxel_Update(voxelSys, camera.position);
    double updateEnd = benchmarkOptions.enabled ? sbgl_GetTime(ctx) : 0.0;

    /*
     * Perform GPU-driven culling before starting the graphics pass.
     */
    sbgl_Voxel_Cull(voxelSys, viewProj);
    double cullEnd = benchmarkOptions.enabled ? sbgl_GetTime(ctx) : 0.0;

    /*
     * Clear the framebuffer and begin the graphics pass.
     */
    sbgl_Clear(ctx, 0.5f, 0.7f, 1.0f, 1.0f);
    sbgl_BeginDrawing(ctx);

    /* Bind the rendering pipeline and geometry */
    sbgl_BindPipeline(ctx, renderPipe);
    sbgl_BindBuffer(ctx, iBuf, SBGL_BUFFER_USAGE_INDEX);

    /* Setup graphics push constants using addresses retrieved from the voxel
     * system */
    RenderPushConstants rpc = {
        .viewProj = viewProj,
        .aabbAddress = sbgl_Voxel_GetAABBAddress(voxelSys),
        .voxelDataAddress = sbgl_Voxel_GetInstanceAddress(voxelSys),
        .paletteAddress = sbgl_Voxel_GetPaletteAddress(voxelSys),
        .instanceStride = sbgl_Voxel_GetInstanceStride(voxelSys)};
    sbgl_PushConstants(ctx, sizeof(rpc), &rpc);

    /* Dispatch the voxel rendering commands (Graphics pass only) */
    sbgl_Voxel_Render(voxelSys);

    sbgl_EndDrawing(ctx);
    double frameEnd = benchmarkOptions.enabled ? sbgl_GetTime(ctx) : 0.0;
    if (benchmarkOptions.enabled) {
      if (sbgl_GetResult(ctx) != SBGL_SUCCESS) {
        fprintf(stderr, "Benchmark frame submission failed (result %d)\n",
                sbgl_GetResult(ctx));
        benchmarkOk = false;
        break;
      }
      sbgl_voxel_profile_submitted(voxelSys);
      VoxelBenchmarkFrame *sample = &benchmark.frames[benchmarkFrame];
      sample->cpu_valid = true;
      sample->camera_x = camera.position.x;
      sample->width = width;
      sample->height = height;
      sample->frame_ms = (frameEnd - currentTime) * 1000.0;
      sample->begin_ms = (afterBegin - currentTime) * 1000.0;
      sample->update_ms = (updateEnd - updateStart) * 1000.0;
      sample->cull_ms = (cullEnd - updateEnd) * 1000.0;
      sample->draw_ms = (frameEnd - cullEnd) * 1000.0;
      benchmarkFrame++;
    }
  }

  /*
   * Gracefully release all resources before shutting down.
   */
  sbgl_DeviceWaitIdle(ctx);
  if (benchmarkOptions.enabled) {
    sbgl_VoxelProfileSample completed[SBGL_VOXEL_PROFILE_SLOTS];
    uint32_t count = sbgl_voxel_profile_drain(voxelSys, completed);
    for (uint32_t i = 0; i < count; i++)
      if (!voxel_benchmark_complete(&benchmark, &completed[i]))
        benchmarkOk = false;
    if (benchmarkFrame != benchmark.count) {
      fprintf(stderr, "Benchmark stopped after %u/%u frames\n", benchmarkFrame,
              benchmark.count);
      benchmarkOk = false;
    }
    if (benchmarkOk && !voxel_benchmark_report(&benchmark, initMs, setupMs))
      benchmarkOk = false;
    voxel_benchmark_destroy(&benchmark);
  }
  sbgl_Voxel_Destroy(voxelSys);
  sbgl_DestroyPipeline(ctx, renderPipe);
  sbgl_DestroyShader(ctx, vertShader);
  sbgl_DestroyShader(ctx, fragShader);
  sbgl_DestroyBuffer(ctx, iBuf);
  sbgl_Shutdown(ctx);

  return benchmarkOk ? 0 : 1;
}
