#include "sbgl_voxel_cached.h"
#include "test_check.h"
#include "voxel_cached_mesh.h"
#include "voxel_cull.h"
#include <string.h>

enum { SLOTS = 4 };

typedef struct {
  sbgl_Context* ctx;
  VoxelPool* pool;
  sbgl_ComputePipeline mesh, cull;
  sbgl_Buffer masks, instances, counts, offsets, columns, bounds, commands;
  sbgl_VoxelMeshAddresses addresses;
  uint64_t occupancy[SLOTS];
  sbgl_VoxelNeighbors previous[SLOTS];
  int32_t staged[SLOTS];
  uint8_t dirty[SLOTS];
  bool exposedSpans;
} Fixture;

static sbgl_Buffer buffer(sbgl_Context* ctx, uint32_t usage, size_t size, const void* data) {
  sbgl_Buffer result = sbgl_CreateBuffer(ctx, usage, size, data);
  TEST_CHECK(result != SBGL_INVALID_HANDLE);
  return result;
}

static sbgl_ComputePipeline pipeline(sbgl_Context* ctx, const unsigned char* bytes, size_t size) {
  sbgl_Shader shader = sbgl_LoadShader(ctx, SBGL_SHADER_STAGE_COMPUTE, (const uint32_t*)bytes, size);
  TEST_CHECK(shader != SBGL_INVALID_HANDLE);
  sbgl_ComputePipeline result = sbgl_CreateComputePipeline(ctx, shader);
  TEST_CHECK(result != SBGL_INVALID_HANDLE);
  sbgl_DestroyShader(ctx, shader);
  return result;
}

static void put_column(Fixture* f, int slot, int x, int z, uint64_t bits) {
  uint32_t* masks = sbgl_MapBuffer(f->ctx, f->masks);
  TEST_CHECK(masks != NULL);
  uint32_t* mask = masks + slot * SBGL_VOXEL_MASK_STRIDE / sizeof(*mask);
  memset(mask, 0, SBGL_VOXEL_MASK_STRIDE);
  for (int y = 0; y < 64; ++y) {
    unsigned index = (unsigned)((z << 12) | (y << 6) | x);
    if ((bits >> y) & 1) mask[index / 32] |= 1u << (index % 32);
  }
  sbgl_UnmapBuffer(f->ctx, f->masks);
  f->staged[slot] = slot;
  f->occupancy[slot] = sbgl_GetBufferDeviceAddress(f->ctx, f->columns) +
                       slot * SBGL_VOXEL_OCCUPANCY_BYTES;
}

static void unload(Fixture* f, int slot) {
  f->pool->active[slot] = 0;
  uint32_t* counts = sbgl_MapBuffer(f->ctx, f->counts);
  TEST_CHECK(counts != NULL);
  counts[slot * 2] = counts[slot * 2 + 1] = 0;
  sbgl_UnmapBuffer(f->ctx, f->counts);
}

static void update(Fixture* f) {
  sbgl_BeginCompute(f->ctx);
  sbgl_MemoryBarrier(f->ctx, SBGL_BARRIER_HOST_TO_COMPUTE);
  sbgl_voxel_mesh_cached(f->ctx, f->mesh, f->pool, f->staged, f->occupancy,
                          f->previous, f->dirty, f->addresses, f->exposedSpans);
  sbgl_MemoryBarrier(f->ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
  sbgl_VoxelCullConstants push = {
    .viewProj = sbgl_Mat4Identity(),
    .aabbAddress = sbgl_GetBufferDeviceAddress(f->ctx, f->bounds),
    .commandAddress = sbgl_GetBufferDeviceAddress(f->ctx, f->commands),
    .countsAddress = f->addresses.counts,
    .maxDistance = 10000.0f,
    .meshesPerSlot = 2,
    .slotCount = SLOTS,
    .instanceStride = SBGL_VOXEL_CACHED_STRIDE,
  };
  sbgl_BindComputePipeline(f->ctx, f->cull);
  sbgl_PushConstants(f->ctx, sizeof(push), &push);
  sbgl_DispatchCompute(f->ctx, 1, 1, 1);
  sbgl_EndCompute(f->ctx);
  sbgl_BeginDrawing(f->ctx);
  sbgl_EndDrawing(f->ctx);
  TEST_CHECK(sbgl_GetResult(f->ctx) == SBGL_SUCCESS);
  sbgl_DeviceWaitIdle(f->ctx);
  for (int i = 0; i < SLOTS; ++i) f->staged[i] = -1;
}

static void verify(Fixture* f, unsigned slot, unsigned interior, unsigned border) {
  const sbgl_IndirectCommand* draws = sbgl_MapBuffer(f->ctx, f->commands);
  TEST_CHECK(draws != NULL);
  unsigned expected[] = {interior, border};
  for (unsigned part = 0; part < 2; ++part) {
    sbgl_IndirectCommand cmd = draws[slot * 2 + part];
    TEST_CHECK(cmd.instanceCount == expected[part]);
    TEST_CHECK(cmd.indexCount == (expected[part] ? 6 : 0));
    if (expected[part])
      TEST_CHECK(cmd.firstInstance == slot * SBGL_VOXEL_CACHED_STRIDE + part * SBGL_VOXEL_MESH_CAPACITY);
  }
  sbgl_UnmapBuffer(f->ctx, f->commands);
}

static uint32_t face_record(Fixture* f, unsigned slot, unsigned part, unsigned count,
                            unsigned face, unsigned y) {
  const uint32_t* records = sbgl_MapBuffer(f->ctx, f->instances);
  TEST_CHECK(records != NULL);
  size_t start = slot * SBGL_VOXEL_CACHED_STRIDE + part * SBGL_VOXEL_MESH_CAPACITY;
  uint32_t found = 0;
  for (unsigned i = 0; i < count; ++i) {
    uint32_t id = records[(start + i) * 2];
    TEST_CHECK((records[(start + i) * 2 + 1] & UINT32_C(0x80000000)) != 0);
    if (((id >> 18) & 7) == face && ((id >> 6) & 63) == y) found = id;
  }
  sbgl_UnmapBuffer(f->ctx, f->instances);
  return found;
}

static void run_sequence(Fixture* f) {
  bool fresh;
  uint64_t bits = UINT64_C(7) | (UINT64_C(1) << 63);
  TEST_CHECK(VoxelPool_AcquireSlot(f->pool, (sbgl_ivec3){0,0,0}, &fresh) == 0 && fresh);
  put_column(f, 0, 63, 15, bits);
  update(f);
  verify(f, 0, 10, 2);
  uint32_t original = face_record(f, 0, 1, 2, 5, 0);
  TEST_CHECK(((original >> 21) & 127) == 3);

  TEST_CHECK(VoxelPool_AcquireSlot(f->pool, (sbgl_ivec3){1,0,0}, &fresh) == 1 && fresh);
  put_column(f, 1, 0, 15, bits);
  update(f);
  verify(f, 0, 10, 0);
  verify(f, 1, 10, 0);
  TEST_CHECK(f->dirty[0] == 2);

  put_column(f, 1, 0, 15, UINT64_C(2) | (UINT64_C(1) << 63));
  update(f);
  if (f->exposedSpans) {
    verify(f, 0, 10, 2);
    TEST_CHECK(((face_record(f, 0, 1, 2, 5, 0) >> 21) & 127) == 1);
    TEST_CHECK(!face_record(f, 0, 1, 2, 5, 1));
    TEST_CHECK(((face_record(f, 0, 1, 2, 5, 2) >> 21) & 127) == 1);
  } else {
    verify(f, 0, 10, 1);
    TEST_CHECK(face_record(f, 0, 1, 1, 5, 0) == original);
  }

  unload(f, 1);
  update(f);
  verify(f, 0, 10, 2);
  verify(f, 1, 0, 0);
  TEST_CHECK(VoxelPool_AcquireSlot(f->pool, (sbgl_ivec3){5,0,0}, &fresh) == 1 && fresh);
  put_column(f, 1, 0, 15, bits);
  update(f);
  verify(f, 0, 10, 2);
  TEST_CHECK(f->dirty[0] == 0);

  TEST_CHECK(VoxelPool_AcquireSlot(f->pool, (sbgl_ivec3){0,-1,0}, &fresh) == 2 && fresh);
  TEST_CHECK(VoxelPool_AcquireSlot(f->pool, (sbgl_ivec3){0,1,0}, &fresh) == 3 && fresh);
  put_column(f, 2, 63, 15, UINT64_C(1) << 63);
  put_column(f, 3, 63, 15, 1);
  update(f);
  TEST_CHECK(f->dirty[0] == 1);
  verify(f, 0, 8, 2);
  verify(f, 2, 4, 1);
  verify(f, 3, 4, 1);
  TEST_CHECK(!face_record(f, 0, 0, 8, 2, 0));
  TEST_CHECK(!face_record(f, 0, 0, 8, 3, 63));
  TEST_CHECK(!face_record(f, 2, 0, 4, 3, 63));
  TEST_CHECK(!face_record(f, 3, 0, 4, 2, 0));

  unload(f, 3);
  update(f);
  verify(f, 0, 9, 2);
  TEST_CHECK(face_record(f, 0, 0, 9, 3, 63));
  unload(f, 2);
  update(f);
  verify(f, 0, 10, 2);
  TEST_CHECK(face_record(f, 0, 0, 10, 2, 0));
}

int main(void) {
  sbgl_InitResult init = sbgl_Init(100, 100, "Cached voxel mesh test");
  TEST_CHECK(init.error == SBGL_SUCCESS);
  Fixture f = {.ctx = init.ctx};
  SblArena arena;
  sbl_arena_init(&arena, 4096);
  f.pool = VoxelPool_Init(&arena, SLOTS);
  TEST_CHECK(f.pool != NULL);
  f.mesh = pipeline(f.ctx, voxel_cached_mesh_comp_spv, voxel_cached_mesh_comp_spv_len);
  f.cull = pipeline(f.ctx, voxel_cull_comp_spv, voxel_cull_comp_spv_len);
  unsigned storage = SBGL_BUFFER_USAGE_STORAGE;
  uint32_t counts[SLOTS * 2] = {0};
  sbgl_Vec4 bounds[SLOTS * 2] = {0};
  f.masks = buffer(f.ctx, storage, SLOTS * SBGL_VOXEL_MASK_STRIDE, NULL);
  f.instances = buffer(f.ctx, storage, SLOTS * SBGL_VOXEL_CACHED_STRIDE * 8, NULL);
  f.counts = buffer(f.ctx, storage, sizeof(counts), counts);
  f.offsets = buffer(f.ctx, storage, SLOTS * SBGL_VOXEL_COLUMN_BYTES, NULL);
  f.columns = buffer(f.ctx, storage, SLOTS * SBGL_VOXEL_OCCUPANCY_BYTES, NULL);
  f.bounds = buffer(f.ctx, storage, sizeof(bounds), bounds);
  f.commands = buffer(f.ctx, storage | SBGL_BUFFER_USAGE_INDIRECT,
                     SLOTS * 2 * sizeof(sbgl_IndirectCommand), NULL);
  f.addresses = (sbgl_VoxelMeshAddresses){
    sbgl_GetBufferDeviceAddress(f.ctx, f.masks), sbgl_GetBufferDeviceAddress(f.ctx, f.instances),
    sbgl_GetBufferDeviceAddress(f.ctx, f.counts), sbgl_GetBufferDeviceAddress(f.ctx, f.offsets),
  };
  uint32_t reference[24];
  for (int run = 0; run < 4; ++run) {
    f.exposedSpans = run >= 2;
    for (int slot = 0; slot < SLOTS; ++slot) {
      unload(&f, slot);
      f.staged[slot] = -1;
    }
    run_sequence(&f);
    const uint32_t* records = sbgl_MapBuffer(f.ctx, f.instances);
    TEST_CHECK(records != NULL);
    uint32_t actual[24];
    memcpy(actual, records, 20 * sizeof(uint32_t));
    memcpy(actual + 20, records + SBGL_VOXEL_MESH_CAPACITY * 2, 4 * sizeof(uint32_t));
    if (run == 0) memcpy(reference, actual, sizeof(actual));
    else TEST_CHECK(memcmp(reference, actual, sizeof(actual)) == 0);
    sbgl_UnmapBuffer(f.ctx, f.instances);
  }
  sbgl_Shutdown(f.ctx);
  sbl_arena_free(&arena);
  return 0;
}
