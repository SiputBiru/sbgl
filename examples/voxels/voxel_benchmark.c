#include "voxel_benchmark.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BENCHMARK_FRAMES 1000000u

static const char* const meshing_names[] = {"cubes", "cached-columns", "cached-spans"};

static bool parse_count(const char* text, uint32_t* value) {
  if (!text || text[0] < '0' || text[0] > '9') return false;
  errno = 0;
  char* end;
  unsigned long count = strtoul(text, &end, 10);
  if (errno || *end || count == 0 || count > MAX_BENCHMARK_FRAMES) return false;
  *value = (uint32_t)count;
  return true;
}

bool voxel_benchmark_parse(int argc, char** argv, VoxelBenchmarkOptions* options) {
  *options = (VoxelBenchmarkOptions){ .warmup = 90, .stationary = 180, .moving = 240,
                                     .staging = VOXEL_STAGING_INTERLEAVED };
  if (argc == 1) return true;
  options->enabled = strcmp(argv[1], "--benchmark") == 0;
  for (int i = options->enabled ? 2 : 1; i < argc; i++) {
    if (strcmp(argv[i], "--voxel-meshing") == 0 && i + 1 < argc) {
      const char* mode = argv[++i];
      if (strcmp(mode, "cached-columns") == 0) options->meshing = VOXEL_MESH_CACHED_COLUMNS;
      else if (strcmp(mode, "cached-spans") == 0) options->meshing = VOXEL_MESH_CACHED_SPANS;
      else if (strcmp(mode, "cubes") == 0) options->meshing = VOXEL_MESH_CUBES;
      else return false;
    } else if (!options->enabled) {
      return false;
    } else if (strcmp(argv[i], "--validation") == 0) {
      options->validation = true;
    } else if (strcmp(argv[i], "--generation-mode") == 0 && i + 1 < argc) {
      const char* mode = argv[++i];
      if (strcmp(mode, "view-first-16") == 0) options->view_first = true;
      else if (strcmp(mode, "uncapped") == 0) options->view_first = false;
      else return false;
    } else if (strcmp(argv[i], "--voxel-staging") == 0 && i + 1 < argc) {
      const char* staging = argv[++i];
      if (strcmp(staging, "interleaved") == 0) options->staging = VOXEL_STAGING_INTERLEAVED;
      else if (strcmp(staging, "batched") == 0) options->staging = VOXEL_STAGING_BATCHED;
      else return false;
    } else if (strcmp(argv[i], "--scenario") == 0 && i + 1 < argc) {
      const char* scenario = argv[++i];
      if (strcmp(scenario, "forward") == 0) options->scenario = VOXEL_FORWARD;
      else if (strcmp(scenario, "reverse") == 0) options->scenario = VOXEL_REVERSE;
      else if (strcmp(scenario, "original") == 0) options->scenario = VOXEL_ORIGINAL;
      else return false;
    } else if (strcmp(argv[i], "--warmup") == 0 && i + 1 < argc) {
      if (!parse_count(argv[++i], &options->warmup)) return false;
    } else if (strcmp(argv[i], "--stationary") == 0 && i + 1 < argc) {
      if (!parse_count(argv[++i], &options->stationary)) return false;
    } else if (strcmp(argv[i], "--moving") == 0 && i + 1 < argc) {
      if (!parse_count(argv[++i], &options->moving)) return false;
    } else if (strcmp(argv[i], "--csv") == 0 && i + 1 < argc && argv[i + 1][0]) {
      options->csv_path = argv[++i];
    } else {
      return false;
    }
  }
  return options->moving >= (options->scenario == VOXEL_ORIGINAL ? 3u : 18u) &&
         (uint64_t)options->warmup + options->stationary + options->moving <= MAX_BENCHMARK_FRAMES;
}

bool voxel_benchmark_init(VoxelBenchmark* benchmark, const VoxelBenchmarkOptions* options) {
  *benchmark = (VoxelBenchmark){ .options = *options };
  uint64_t count = (uint64_t)options->warmup + options->stationary + options->moving;
  if (!options->warmup || !options->stationary || options->moving < 3 ||
      count > MAX_BENCHMARK_FRAMES)
    return false;
  benchmark->count = (uint32_t)count;
  benchmark->frames = calloc(benchmark->count, sizeof(*benchmark->frames));
  return benchmark->frames != NULL;
}

void voxel_benchmark_destroy(VoxelBenchmark* benchmark) {
  free(benchmark->frames);
  benchmark->frames = NULL;
}

float voxel_benchmark_camera_x(const VoxelBenchmarkOptions* options, uint32_t frame) {
  uint32_t start = options->warmup + options->stationary;
  if (frame < start) return 0.0f;
  uint32_t moving_frame = frame - start + 1;
  if (options->scenario == VOXEL_REVERSE) {
    const float positions[] = { 256, 512, 768, 512, 256, 0 };
    return moving_frame <= sizeof(positions) / sizeof(positions[0])
      ? positions[moving_frame - 1] : 0.0f;
  }
  uint32_t travel_frames = options->scenario == VOXEL_FORWARD
    ? options->moving - 12 : options->moving;
  if (moving_frame > travel_frames) moving_frame = travel_frames;
  return 768.0f * (float)moving_frame / (float)travel_frames;
}

const char* voxel_benchmark_phase(const VoxelBenchmarkOptions* options, uint32_t frame) {
  if (frame == 0) return "startup";
  if (frame < options->warmup) return "warmup";
  if (frame < options->warmup + options->stationary) return "stationary";
  return "moving";
}

bool voxel_benchmark_complete(VoxelBenchmark* benchmark, const sbgl_VoxelProfileSample* sample) {
  if (sample->frame >= benchmark->count || benchmark->frames[sample->frame].profile_received)
    return false;
  VoxelBenchmarkFrame* frame = &benchmark->frames[sample->frame];
  frame->profile = *sample;
  frame->profile_received = true;
  return true;
}

static int compare_doubles(const void* a, const void* b) {
  double x = *(const double*)a, y = *(const double*)b;
  return (x > y) - (x < y);
}

double voxel_benchmark_percentile(double* values, uint32_t count, unsigned percentile) {
  if (!count || !percentile || percentile > 100) return NAN;
  qsort(values, count, sizeof(*values), compare_doubles);
  uint32_t rank = (uint32_t)(((uint64_t)percentile * count + 99) / 100);
  return values[rank - 1];
}

typedef enum { CPU_FRAME, CPU_BEGIN, CPU_UPDATE, CPU_CULL, CPU_DRAW,
               GPU_GENERATION, GPU_CULL, GPU_RENDER } Metric;

static double metric_value(const VoxelBenchmarkFrame* frame, Metric metric) {
  switch (metric) {
  case CPU_FRAME: return frame->frame_ms;
  case CPU_BEGIN: return frame->begin_ms;
  case CPU_UPDATE: return frame->update_ms;
  case CPU_CULL: return frame->cull_ms;
  case CPU_DRAW: return frame->draw_ms;
  case GPU_GENERATION: return frame->profile.generation_ms;
  case GPU_CULL: return frame->profile.cull_ms;
  case GPU_RENDER: return frame->profile.render_ms;
  }
  return 0;
}

static void print_metric(const VoxelBenchmark* benchmark, uint32_t start, uint32_t count,
                         Metric metric, const char* label, double* scratch) {
  uint32_t n = 0;
  for (uint32_t i = start; i < start + count; i++) {
    const VoxelBenchmarkFrame* frame = &benchmark->frames[i];
    bool available = metric < GPU_GENERATION ||
      (frame->profile_received && ((metric == GPU_GENERATION && frame->profile.generation_valid) ||
                                   (metric == GPU_CULL && frame->profile.cull_valid) ||
                                   (metric == GPU_RENDER && frame->profile.render_valid)));
    if (frame->cpu_valid && available)
      scratch[n++] = metric_value(frame, metric);
  }
  if (!n) {
    printf("  %-20s unavailable (0/%u samples)\n", label, count);
    return;
  }
  double median = voxel_benchmark_percentile(scratch, n, 50);
  double p95 = voxel_benchmark_percentile(scratch, n, 95);
  printf("  %-20s median %8.3f ms  p95 %8.3f ms  max %8.3f ms  n=%u/%u\n",
         label, median, p95, scratch[n - 1], n, count);
}

static void print_phase(const VoxelBenchmark* benchmark, uint32_t start, uint32_t count,
                        const char* label, double* scratch) {
  printf("%s (%u frames):\n", label, count);
  print_metric(benchmark, start, count, CPU_FRAME, "CPU frame", scratch);
  print_metric(benchmark, start, count, CPU_BEGIN, "CPU begin/wait", scratch);
  print_metric(benchmark, start, count, CPU_UPDATE, "CPU voxel update", scratch);
  print_metric(benchmark, start, count, CPU_CULL, "CPU cull recording", scratch);
  print_metric(benchmark, start, count, CPU_DRAW, "CPU draw/submit", scratch);
  print_metric(benchmark, start, count, GPU_GENERATION, "GPU gen+mesh", scratch);
  print_metric(benchmark, start, count, GPU_CULL, "GPU cull", scratch);
  print_metric(benchmark, start, count, GPU_RENDER, "GPU render", scratch);
  uint64_t generated = 0, active = 0, visible = 0, instances = 0;
  uint32_t n = 0;
  for (uint32_t i = start; i < start + count; i++) {
    const VoxelBenchmarkFrame* f = &benchmark->frames[i];
    if (f->profile_received && f->profile.counts_valid) {
      generated += f->profile.generated_chunks;
      active += f->profile.active_chunks;
      visible += f->profile.visible_chunks;
      instances += f->profile.instances;
      n++;
    }
  }
  if (n)
    printf("  chunks: generated=%llu, mean active=%.1f, visible=%.1f, instances=%.1f (n=%u/%u)\n",
           (unsigned long long)generated, (double)active / n, (double)visible / n,
           (double)instances / n, n, count);
  else
    printf("  chunks: unavailable (0/%u samples)\n", count);
}

static const char* staging_name(VoxelStaging staging) {
  return staging == VOXEL_STAGING_BATCHED ? "batched" : "interleaved";
}

static bool write_csv(const VoxelBenchmark* benchmark, double init_ms, double setup_ms) {
  if (!benchmark->options.csv_path) return true;
  FILE* file = fopen(benchmark->options.csv_path, "w");
  if (!file) {
    perror("Unable to open benchmark CSV");
    return false;
  }
  fprintf(file, "# voxel benchmark v1; warmup=%u; stationary=%u; moving=%u; validation=%s\n",
          benchmark->options.warmup, benchmark->options.stationary, benchmark->options.moving,
          benchmark->options.validation ? "on" : "off");
  const char* scenarios[] = { "original", "forward", "reverse" };
  fprintf(file, "# scenario=%s; generation_mode=%s; staging=%s; meshing=%s\n", scenarios[benchmark->options.scenario],
          benchmark->options.view_first ? "view-first-16" : "uncapped",
          staging_name(benchmark->options.meshing != VOXEL_MESH_CUBES ? VOXEL_STAGING_BATCHED : benchmark->options.staging),
          meshing_names[benchmark->options.meshing]);
  fprintf(file, "# context_init_ms=%.6f; setup_after_context_ms=%.6f; drawable=%dx%d; slots=256; radius=3; seed=42\n",
          init_ms, setup_ms, benchmark->frames[0].width, benchmark->frames[0].height);
  fprintf(file, "frame,phase,camera_x,width,height,cpu_frame_ms,cpu_begin_ms,cpu_update_ms,cpu_cull_ms,"
                "cpu_draw_ms,generated_chunks,active_chunks,visible_chunks,instances,"
                "gpu_generation_mesh_ms,gpu_cull_ms,gpu_render_ms\n");
  for (uint32_t i = 0; i < benchmark->count; i++) {
    const VoxelBenchmarkFrame* f = &benchmark->frames[i];
    const sbgl_VoxelProfileSample* p = &f->profile;
    fprintf(file, "%u,%s,%.3f,%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,",
            i, voxel_benchmark_phase(&benchmark->options, i), f->camera_x,
            f->width, f->height,
            f->frame_ms, f->begin_ms, f->update_ms, f->cull_ms, f->draw_ms);
    if (f->profile_received)
      fprintf(file, "%u,%u,", p->generated_chunks, p->active_chunks);
    else
      fprintf(file, ",,");
    if (f->profile_received && p->counts_valid)
      fprintf(file, "%u,%llu,", p->visible_chunks, (unsigned long long)p->instances);
    else
      fprintf(file, ",,");
    if (f->profile_received && p->generation_valid) fprintf(file, "%.6f", p->generation_ms);
    fprintf(file, ",");
    if (f->profile_received && p->cull_valid) fprintf(file, "%.6f", p->cull_ms);
    fprintf(file, ",");
    if (f->profile_received && p->render_valid) fprintf(file, "%.6f", p->render_ms);
    fprintf(file, "\n");
  }
  if (fclose(file) != 0) {
    perror("Unable to finish benchmark CSV");
    return false;
  }
  printf("CSV: %s\n", benchmark->options.csv_path);
  return true;
}

bool voxel_benchmark_report(const VoxelBenchmark* benchmark, double init_ms, double setup_ms) {
  for (uint32_t i = 0; i < benchmark->count; i++) {
    if (!benchmark->frames[i].cpu_valid || !benchmark->frames[i].profile_received) {
      fprintf(stderr, "Benchmark is missing frame %u\n", i);
      return false;
    }
  }
  double* scratch = malloc((size_t)benchmark->count * sizeof(*scratch));
  if (!scratch) return false;
  printf("\nVoxel benchmark: validation=%s, staging=%s, meshing=%s, drawable=%dx%d, 256 slots, radius 3, seed 42\n",
         benchmark->options.validation ? "on" : "off",
         staging_name(benchmark->options.meshing != VOXEL_MESH_CUBES ? VOXEL_STAGING_BATCHED : benchmark->options.staging),
         meshing_names[benchmark->options.meshing],
         benchmark->frames[0].width, benchmark->frames[0].height);
  printf("Context initialization: %.3f ms; setup after context: %.3f ms\n", init_ms, setup_ms);
  printf("GPU intervals are timestamp ranges, not isolated stage execution times.\n");
  print_phase(benchmark, 0, 1, "Startup (first submitted frame)", scratch);
  print_phase(benchmark, benchmark->options.warmup, benchmark->options.stationary, "Stationary", scratch);
  print_phase(benchmark, benchmark->options.warmup + benchmark->options.stationary,
              benchmark->options.moving, "Moving", scratch);
  free(scratch);
  return write_csv(benchmark, init_ms, setup_ms);
}
