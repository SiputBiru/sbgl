#ifndef VOXEL_BENCHMARK_H
#define VOXEL_BENCHMARK_H

#include "voxel/sbgl_voxel_profile.h"

typedef enum { VOXEL_ORIGINAL, VOXEL_FORWARD, VOXEL_REVERSE } VoxelScenario;

typedef enum { VOXEL_STAGING_INTERLEAVED, VOXEL_STAGING_BATCHED } VoxelStaging;
typedef enum { VOXEL_MESH_CUBES, VOXEL_MESH_CACHED_COLUMNS, VOXEL_MESH_CACHED_SPANS } VoxelMeshing;

typedef struct {
  bool enabled;
  bool validation;
  bool view_first;
  VoxelMeshing meshing;
  VoxelScenario scenario;
  VoxelStaging staging;
  uint32_t warmup;
  uint32_t stationary;
  uint32_t moving;
  const char* csv_path;
} VoxelBenchmarkOptions;

typedef struct {
  bool cpu_valid;
  bool profile_received;
  double frame_ms;
  double begin_ms;
  double update_ms;
  double cull_ms;
  double draw_ms;
  float camera_x;
  int width;
  int height;
  sbgl_VoxelProfileSample profile;
} VoxelBenchmarkFrame;

typedef struct {
  VoxelBenchmarkOptions options;
  uint32_t count;
  VoxelBenchmarkFrame* frames;
} VoxelBenchmark;

/* Returns false for an invalid command line; the caller prints usage. */
bool voxel_benchmark_parse(int argc, char** argv, VoxelBenchmarkOptions* options);
bool voxel_benchmark_init(VoxelBenchmark* benchmark, const VoxelBenchmarkOptions* options);
void voxel_benchmark_destroy(VoxelBenchmark* benchmark);
float voxel_benchmark_camera_x(const VoxelBenchmarkOptions* options, uint32_t frame);
const char* voxel_benchmark_phase(const VoxelBenchmarkOptions* options, uint32_t frame);
bool voxel_benchmark_complete(VoxelBenchmark* benchmark, const sbgl_VoxelProfileSample* sample);
bool voxel_benchmark_report(const VoxelBenchmark* benchmark, double init_ms, double setup_ms);

/* Nearest-rank quantile. Sorts the caller's scratch array in place. */
double voxel_benchmark_percentile(double* values, uint32_t count, unsigned percentile);

#endif
