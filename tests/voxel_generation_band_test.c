#include <sbgl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "voxel_gen.h"

/**
 * @brief Push constants for the voxel generation compute shader.
 *
 * The layout mirrors `sbgl_GenPushConstants` of the voxel subsystem and the
 * push constant block of `voxel_gen.comp`.
 */
typedef struct {
  uint64_t maskAddress;
  uint64_t _pad;
  float offset[4];
  float seed;
  uint32_t _pad2[3];
} GenPushConstants;

#define CHUNK_DIM 64
#define CHUNK_VOXELS (CHUNK_DIM * CHUNK_DIM * CHUNK_DIM)
#define MASK_BYTES (CHUNK_VOXELS / 8)

/**
 * @brief CPU mirror of the noise functions of `voxel_gen.comp`.
 *
 * The values are only used to check how many voxels the density test keeps,
 * so a small difference against the GPU is acceptable. The functions follow
 * the GLSL definitions, including the exact `mix` and `fract` behaviour.
 *
 * When the noise of the shader changes, the reference has to change with it.
 * The test then fails, because the GPU and the reference no longer agree on
 * how many voxels the density test keeps.
 */
static float ref_fract(float x) { return x - floorf(x); }

static float ref_mix(float a, float b, float t) { return a * (1.0f - t) + b * t; }

static float ref_hash(float px, float py, float pz) {
  px = ref_fract(px * 0.3183099f + 0.1f);
  py = ref_fract(py * 0.3183099f + 0.1f);
  pz = ref_fract(pz * 0.3183099f + 0.1f);
  px *= 17.0f;
  py *= 17.0f;
  pz *= 17.0f;
  return ref_fract(px * py * pz * (px + py + pz));
}

static float ref_noise(float px, float py, float pz) {
  float ix = floorf(px), iy = floorf(py), iz = floorf(pz);
  float fx = ref_fract(px), fy = ref_fract(py), fz = ref_fract(pz);
  fx = fx * fx * (3.0f - 2.0f * fx);
  fy = fy * fy * (3.0f - 2.0f * fy);
  fz = fz * fz * (3.0f - 2.0f * fz);

  float c000 = ref_hash(ix, iy, iz);
  float c100 = ref_hash(ix + 1.0f, iy, iz);
  float c010 = ref_hash(ix, iy + 1.0f, iz);
  float c110 = ref_hash(ix + 1.0f, iy + 1.0f, iz);
  float c001 = ref_hash(ix, iy, iz + 1.0f);
  float c101 = ref_hash(ix + 1.0f, iy, iz + 1.0f);
  float c011 = ref_hash(ix, iy + 1.0f, iz + 1.0f);
  float c111 = ref_hash(ix + 1.0f, iy + 1.0f, iz + 1.0f);

  float x00 = ref_mix(c000, c100, fx);
  float x10 = ref_mix(c010, c110, fx);
  float x01 = ref_mix(c001, c101, fx);
  float x11 = ref_mix(c011, c111, fx);
  return ref_mix(ref_mix(x00, x10, fy), ref_mix(x01, x11, fy), fz);
}

static float ref_fbm(float px, float py, float pz) {
  float v = 0.0f;
  float a = 0.5f;
  for (int i = 0; i < 3; i++) {
    v += a * ref_noise(px, py, pz);
    px *= 2.1f;
    py *= 2.1f;
    pz *= 2.1f;
    a *= 0.5f;
  }
  return v;
}

static float ref_smoothstep(float edge0, float edge1, float x) {
  float t = (x - edge0) / (edge1 - edge0);
  if (t < 0.0f) t = 0.0f;
  if (t > 1.0f) t = 1.0f;
  return t * t * (3.0f - 2.0f * t);
}

/**
 * @brief Height taper of `voxel_gen.comp`.
 */
static float ref_taper(float worldY) {
  return ref_smoothstep(-64.0f, 64.0f, worldY) *
         (1.0f - ref_smoothstep(192.0f, 320.0f, worldY));
}

/**
 * @brief CPU mirror of the mesher's empty-chunk probe.
 *
 * Mirrors `chunk_can_have_solid` in sbgl_voxel.c: a chunk whose entire
 * world-height range lies where the taper product cannot exceed the density
 * threshold is guaranteed empty, so the mesher skips its generation and
 * meshing dispatches. Keep this in sync with `chunk_can_have_solid` and
 * `voxel_gen.comp`.
 */
static int ref_chunk_can_have_solid(float minWorldY, float maxWorldY) {
  const float maxFbm = 0.8751f;
  const float threshold = 0.45f;
  float peak;
  if (maxWorldY < 64.0f)
    peak = ref_smoothstep(-64.0f, 64.0f, maxWorldY);
  else if (minWorldY > 192.0f)
    peak = 1.0f - ref_smoothstep(192.0f, 320.0f, minWorldY);
  else
    return 1;
  return peak * maxFbm > threshold;
}

/**
 * @brief Returns nonzero when a mask contains no solid voxel.
 */
static int mask_is_empty(const uint8_t* mask) {
  for (int i = 0; i < MASK_BYTES; i++) {
    if (mask[i]) {
      return 0;
    }
  }
  return 1;
}

/**
 * @brief Generates two chunks in one frame and returns their masks.
 *
 * The first chunk starts at the given height, the second one 256 m above it.
 * Both are generated in the same command buffer, so the test does not depend
 * on the frame lifecycle of the engine.
 */
static void run_generation(sbgl_Context* ctx, sbgl_ComputePipeline pipeline,
                            float originY, float seed,
                            uint8_t* maskLow, uint8_t* maskHigh) {
  sbgl_Buffer lowBuffer = sbgl_CreateBuffer(ctx,
    SBGL_BUFFER_USAGE_STORAGE | SBGL_BUFFER_USAGE_TRANSFER_DST, MASK_BYTES, NULL);
  sbgl_Buffer highBuffer = sbgl_CreateBuffer(ctx,
    SBGL_BUFFER_USAGE_STORAGE | SBGL_BUFFER_USAGE_TRANSFER_DST, MASK_BYTES, NULL);

  GenPushConstants push = { 0 };
  push.seed = seed;

  sbgl_BeginCompute(ctx);
  sbgl_FillBuffer(ctx, lowBuffer, 0, MASK_BYTES, 0);
  sbgl_FillBuffer(ctx, highBuffer, 0, MASK_BYTES, 0);
  sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);

  sbgl_BindComputePipeline(ctx, pipeline);

  push.maskAddress = sbgl_GetBufferDeviceAddress(ctx, lowBuffer);
  push.offset[0] = 0.0f;
  push.offset[1] = originY;
  push.offset[2] = 0.0f;
  push.offset[3] = 0.0f;
  sbgl_PushConstants(ctx, sizeof(push), &push);
  sbgl_DispatchCompute(ctx, CHUNK_VOXELS / 64, 1, 1);
  sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);

  push.maskAddress = sbgl_GetBufferDeviceAddress(ctx, highBuffer);
  push.offset[1] = originY + 256.0f;
  sbgl_PushConstants(ctx, sizeof(push), &push);
  sbgl_DispatchCompute(ctx, CHUNK_VOXELS / 64, 1, 1);
  sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);

  sbgl_EndCompute(ctx);
  sbgl_EndDrawing(ctx);
  sbgl_DeviceWaitIdle(ctx);

  const uint8_t* low = (const uint8_t*)sbgl_MapBuffer(ctx, lowBuffer);
  memcpy(maskLow, low, MASK_BYTES);
  sbgl_UnmapBuffer(ctx, lowBuffer);
  const uint8_t* high = (const uint8_t*)sbgl_MapBuffer(ctx, highBuffer);
  memcpy(maskHigh, high, MASK_BYTES);
  sbgl_UnmapBuffer(ctx, highBuffer);

  sbgl_DestroyBuffer(ctx, lowBuffer);
  sbgl_DestroyBuffer(ctx, highBuffer);
}

/**
 * @brief Counts the solid voxels of a mask and checks the band invariant.
 *
 * A voxel can only be solid when `noise * taper > 0.45`. The noise is
 * bounded by 0.875, so the taper has to exceed 0.5143, which only happens
 * between world height 0 and 256.
 */
static int check_band_invariant(const uint8_t* mask, float originY, int* violations) {
  int solid = 0;
  *violations = 0;
  for (int z = 0; z < CHUNK_DIM; z++) {
    for (int y = 0; y < CHUNK_DIM; y++) {
      for (int x = 0; x < CHUNK_DIM; x++) {
        uint32_t index = (uint32_t)(x + y * CHUNK_DIM + z * CHUNK_DIM * CHUNK_DIM);
        if ((mask[index >> 3] & (1u << (index & 7u))) == 0) {
          continue;
        }
        solid++;
        float worldY = (float)y * 4.0f + originY;
        /* A margin absorbs the rounding differences of the taper. */
        if (ref_taper(worldY) * 0.875f <= 0.45f - 0.001f) {
          (*violations)++;
        }
      }
    }
  }
  if (*violations > 0) {
    fprintf(stderr, "Error: %d solid voxels outside the terrain band.\n", *violations);
  }
  return solid;
}

/**
 * @brief Counts the solid voxels that the density test keeps.
 */
static int count_reference_solid(float originY, float seed) {
  int solid = 0;
  for (int z = 0; z < CHUNK_DIM; z++) {
    for (int y = 0; y < CHUNK_DIM; y++) {
      for (int x = 0; x < CHUNK_DIM; x++) {
        float wx = (float)x * 4.0f;
        float wy = (float)y * 4.0f + originY;
        float wz = (float)z * 4.0f;
        float taper = ref_taper(wy);
        if (taper <= 0.0f) {
          continue;
        }
        float nx = (wx + 12345.0f + seed) * 0.005f;
        float ny = (wy + 6789.0f + seed) * 0.005f;
        float nz = (wz + 54321.0f + seed) * 0.005f;
        if (ref_fbm(nx, ny, nz) * taper > 0.45f) {
          solid++;
        }
      }
    }
  }
  return solid;
}

/**
 * Verifies that the generation shader only fills the terrain band.
 *
 * The shader skips the noise evaluation for voxels whose taper cannot reach
 * the density threshold. This test checks that the skip does not change which
 * voxels are solid: the mask of the GPU is compared against a CPU
 * implementation of the density test, and every solid voxel has to lie inside
 * the band that the taper allows.
 */
static void test_voxel_generation_band(void) {
  printf("Starting voxel generation band test...\n");

  sbgl_InitResult res = sbgl_Init(100, 100, "Voxel Generation Band Test");
  if (res.error != SBGL_SUCCESS) {
    fprintf(stderr, "Failed to initialize SBgl\n");
    exit(1);
  }
  sbgl_Context* ctx = res.ctx;

  sbgl_Shader shader = sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_COMPUTE,
                                        (const uint32_t*)voxel_gen_comp_spv, voxel_gen_comp_spv_len);
  if (shader == SBGL_INVALID_HANDLE) {
    fprintf(stderr, "Failed to load voxel_gen_comp_spv\n");
    sbgl_Shutdown(ctx);
    exit(1);
  }
  sbgl_ComputePipeline pipeline = sbgl_CreateComputePipeline(ctx, shader);
  if (pipeline == SBGL_INVALID_HANDLE) {
    fprintf(stderr, "Failed to create compute pipeline\n");
    sbgl_Shutdown(ctx);
    exit(1);
  }

  uint8_t* mask = (uint8_t*)malloc(MASK_BYTES);
  uint8_t* maskHigh = (uint8_t*)malloc(MASK_BYTES);
  if (!mask || !maskHigh) {
    fprintf(stderr, "Out of memory\n");
    exit(1);
  }

  const float seed = 42.0f;
  int failures = 0;

  run_generation(ctx, pipeline, 0.0f, seed, mask, maskHigh);

  /* A chunk inside the band has to produce solid voxels. */
  int violations = 0;
  int solid = check_band_invariant(mask, 0.0f, &violations);
  int reference = count_reference_solid(0.0f, seed);
  printf("Chunk at height 0: %d solid voxels on the GPU, %d in the reference.\n", solid, reference);
  if (solid <= 0) {
    fprintf(stderr, "Error: the chunk inside the band is empty.\n");
    failures++;
  }
  int tolerance = reference / 50; /* two percent */
  if (tolerance < 4) {
    tolerance = 4;
  }
  if (abs(solid - reference) > tolerance) {
    fprintf(stderr, "Error: %d solid voxels on the GPU, %d in the reference (tolerance %d).\n",
            solid, reference, tolerance);
    failures++;
  }

  /* A chunk above the band cannot contain a solid voxel. */
  int aboveViolations = 0;
  check_band_invariant(maskHigh, 256.0f, &aboveViolations);
  int aboveSolid = 0;
  for (int i = 0; i < (int)MASK_BYTES; i++) {
    if (maskHigh[i]) {
      aboveSolid++;
    }
  }
  printf("Chunk at height 256: %d non-empty mask bytes.\n", aboveSolid);
  if (aboveSolid != 0) {
    fprintf(stderr, "Error: the chunk above the terrain band is not empty.\n");
    failures++;
  }
  failures += violations + aboveViolations;

  /* The mesher skips chunks whose whole height range lies outside the terrain
     band (chunk rows y=-1, 1 and 2 for the startup radius). Verify against the
     real generator that those rows are empty on the GPU, matching the
     conservative CPU probe. */
  run_generation(ctx, pipeline, -256.0f, seed, mask, maskHigh); /* rows -1 and 0 */
  int belowEmpty = mask_is_empty(mask);
  printf("Chunk at height -256: %s.\n", belowEmpty ? "empty" : "non-empty");
  if (!belowEmpty && !ref_chunk_can_have_solid(-256.0f, 0.0f)) {
    fprintf(stderr, "Error: the chunk below the terrain band is not empty.\n");
    failures++;
  }
  run_generation(ctx, pipeline, 256.0f, seed, mask, maskHigh); /* rows 1 and 2 */
  int twoEmpty = mask_is_empty(maskHigh);
  printf("Chunk at height 512: %s.\n", twoEmpty ? "empty" : "non-empty");
  if (!twoEmpty) {
    fprintf(stderr, "Error: the chunk above the terrain band is not empty.\n");
    failures++;
  }
  if (!ref_chunk_can_have_solid(0.0f, 256.0f)) {
    fprintf(stderr, "Error: the CPU probe rejects the live terrain row.\n");
    failures++;
  }

  free(mask);
  free(maskHigh);
  sbgl_DestroyComputePipeline(ctx, pipeline);
  sbgl_DestroyShader(ctx, shader);
  sbgl_Shutdown(ctx);

  if (failures > 0) {
    fprintf(stderr, "Voxel generation band verification failed.\n");
    exit(1);
  }
  printf("Voxel generation band verification successful.\n");
}

int main(void) {
  test_voxel_generation_band();
  return 0;
}
