#include "test_check.h"
#include "voxel_benchmark.h"
#include <math.h>
#include <string.h>

static void test_options(void) {
  VoxelBenchmarkOptions options;
  char* interactive[] = { "voxel3D_main" };
  TEST_CHECK(voxel_benchmark_parse(1, interactive, &options) && !options.enabled);

  char* args[] = { "voxel3D_main", "--benchmark", "--warmup", "2", "--stationary", "3",
                   "--moving", "4", "--csv", "out.csv", "--validation" };
  TEST_CHECK(voxel_benchmark_parse(11, args, &options));
  TEST_CHECK(options.enabled && options.validation && options.warmup == 2 &&
             options.stationary == 3 && options.moving == 4 && !strcmp(options.csv_path, "out.csv"));
  TEST_CHECK(!strcmp(voxel_benchmark_phase(&options, 0), "startup"));
  TEST_CHECK(!strcmp(voxel_benchmark_phase(&options, 1), "warmup"));
  TEST_CHECK(!strcmp(voxel_benchmark_phase(&options, 2), "stationary"));
  TEST_CHECK(!strcmp(voxel_benchmark_phase(&options, 5), "moving"));
  TEST_CHECK(voxel_benchmark_camera_x(&options, 4) == 0.0f);
  TEST_CHECK(voxel_benchmark_camera_x(&options, 5) == 192.0f);
  TEST_CHECK(voxel_benchmark_camera_x(&options, 8) == 768.0f);
  TEST_CHECK(!options.view_first && options.scenario == VOXEL_ORIGINAL);
  TEST_CHECK(options.staging == VOXEL_STAGING_INTERLEAVED);

  char* batched[] = { "voxel3D_main", "--benchmark", "--voxel-staging", "batched" };
  TEST_CHECK(voxel_benchmark_parse(4, batched, &options));
  TEST_CHECK(options.staging == VOXEL_STAGING_BATCHED);
  char* interleaved[] = { "voxel3D_main", "--benchmark", "--voxel-staging", "interleaved",
                           "--generation-mode", "uncapped" };
  TEST_CHECK(voxel_benchmark_parse(6, interleaved, &options));
  TEST_CHECK(options.staging == VOXEL_STAGING_INTERLEAVED && !options.view_first);
  char* bad_staging[] = { "voxel3D_main", "--benchmark", "--voxel-staging", "batched-stages" };
  TEST_CHECK(!voxel_benchmark_parse(4, bad_staging, &options));
  char* missing_staging[] = { "voxel3D_main", "--benchmark", "--voxel-staging" };
  TEST_CHECK(!voxel_benchmark_parse(3, missing_staging, &options));

  char* reverse[] = { "voxel3D_main", "--benchmark", "--scenario", "reverse",
                      "--generation-mode", "view-first-16" };
  TEST_CHECK(voxel_benchmark_parse(6, reverse, &options));
  TEST_CHECK(options.view_first && options.scenario == VOXEL_REVERSE);
  uint32_t start = options.warmup + options.stationary;
  TEST_CHECK(voxel_benchmark_camera_x(&options, start) == 256.0f);
  TEST_CHECK(voxel_benchmark_camera_x(&options, start + 2) == 768.0f);
  TEST_CHECK(voxel_benchmark_camera_x(&options, start + 3) == 512.0f);
  TEST_CHECK(voxel_benchmark_camera_x(&options, start + 6) == 0.0f);
  char* forward[] = { "voxel3D_main", "--benchmark", "--scenario", "forward", "--moving", "60" };
  TEST_CHECK(voxel_benchmark_parse(6, forward, &options));
  start = options.warmup + options.stationary;
  TEST_CHECK(voxel_benchmark_camera_x(&options, start + 15) == 256.0f);
  TEST_CHECK(voxel_benchmark_camera_x(&options, start + 47) == 768.0f);
  TEST_CHECK(voxel_benchmark_camera_x(&options, start + 59) == 768.0f);

  char* bad_zero[] = { "voxel3D_main", "--benchmark", "--warmup", "0" };
  char* bad_negative[] = { "voxel3D_main", "--benchmark", "--moving", "-1" };
  char* bad_text[] = { "voxel3D_main", "--benchmark", "--moving", "9xyz" };
  char* too_few_moves[] = { "voxel3D_main", "--benchmark", "--moving", "2" };
  char* too_many[] = { "voxel3D_main", "--benchmark", "--warmup", "1000000" };
  char* unknown[] = { "voxel3D_main", "--nope" };
  TEST_CHECK(!voxel_benchmark_parse(4, bad_zero, &options));
  TEST_CHECK(!voxel_benchmark_parse(4, bad_negative, &options));
  TEST_CHECK(!voxel_benchmark_parse(4, bad_text, &options));
  TEST_CHECK(!voxel_benchmark_parse(4, too_few_moves, &options));
  TEST_CHECK(!voxel_benchmark_parse(4, too_many, &options));
  TEST_CHECK(!voxel_benchmark_parse(2, unknown, &options));
}

static void test_statistics_and_attribution(void) {
  double values[] = { 9, 1, 5, 2, 7, 3, 8, 4, 6, 10 };
  TEST_CHECK(voxel_benchmark_percentile(values, 10, 50) == 5);
  TEST_CHECK(voxel_benchmark_percentile(values, 10, 95) == 10);
  TEST_CHECK(isnan(voxel_benchmark_percentile(values, 0, 95)));
  TEST_CHECK(isnan(voxel_benchmark_percentile(values, 10, 0)));

  VoxelBenchmarkOptions options = { .enabled = true, .warmup = 1, .stationary = 2, .moving = 3 };
  VoxelBenchmark benchmark;
  TEST_CHECK(voxel_benchmark_init(&benchmark, &options));
  sbgl_VoxelProfileSample late = { .frame = 3, .generated_chunks = 12, .cull_valid = true,
                                  .cull_ms = 3.5 };
  sbgl_VoxelProfileSample early = { .frame = 1, .generated_chunks = 2 };
  TEST_CHECK(voxel_benchmark_complete(&benchmark, &late));
  TEST_CHECK(voxel_benchmark_complete(&benchmark, &early));
  TEST_CHECK(benchmark.frames[3].profile.cull_ms == 3.5);
  TEST_CHECK(benchmark.frames[1].profile.generated_chunks == 2);
  TEST_CHECK(!voxel_benchmark_complete(&benchmark, &late));
  late.frame = 6;
  TEST_CHECK(!voxel_benchmark_complete(&benchmark, &late));
  voxel_benchmark_destroy(&benchmark);
}

int main(void) {
  test_options();
  test_statistics_and_attribution();
  return 0;
}
