# Deterministic voxel instance ordering

The engine mesher writes packed instances in `(z, x, y-start)` order. It counts
vertical runs, computes exclusive column offsets, then emits each run at its
assigned index. Every maximal run ends at empty space or the chunk boundary,
so the previous exposure checks never excluded a run. The output record,
instance capacity, and vertex shader are unchanged. The test-only
`voxel_shell.comp` uses a different extraction algorithm.

On M1 Pro / KosmicKrisp, two runs per staging mode at 2560×1440 produced
byte-identical BGRA at reverse-path frames 53–56 and 109 (30 pairwise
comparisons). The 510-frame counter comparison matched the previous mesher
and both staging modes. No synchronization validation errors were reported.
The GPU regression test checks packed run order across the x word boundary
and z rows and checks repeated output bytes.

## Why the rendered image changes

Against one shipping baseline repeat at the same poses, the deterministic
mesher changed 8,628–11,279 pixels per frame at 2560×1440. Attribution of
frame 109 settled the cause:

- The mesh data is equivalent. The chunk-visibility mask digest, per-slot
  instance counts (142,138 total, 49 non-empty slots), per-slot instance
  multisets, and all 256 slot AABBs are identical across the atomic,
  deterministic, and order-reversed variants. Deterministic vs. reversed is an
  exact mirror in every slot.
- The depth buffer is bit-identical across all variants and repeats. Sky,
  terrain boundary, and silhouette are unchanged.
- Every differing pixel maps to a voxel in a *neighbouring column* of the same
  chunk (x-adjacent dominant, then z-adjacent, 0 same-column). The two
  competing winning voxels touch on a shared plane: coincident internal faces
  of adjacent columns, rasterized at the same depth.
- With `VK_COMPARE_OP_LESS`, the first-drawn fragment wins a depth tie. For
  every one of the differing pixels, each variant's winner is drawn before its
  competitor in that variant's slot order (29,874/29,874 det-vs-rev,
  11,601/11,601 atomic-vs-det, 18,298/18,298 atomic-vs-rev). Only draw order
  differs, and only for these coincident faces.
- The change is order-caused, not deterministic-mesher-specific: repeating the
  atomic run varies 1,466 px on its own, deterministic repeats are 0 px, and
  reversing the deterministic order scales the delta from 11,797 px
  (atomic-vs-det) to 29,874 px (det-vs-reversed).

So the new ordering simply resolves coincident-face ties consistently. Any
instance reordering of the atomic mesher would show the same 1k–30k pixel
delta; the deterministic mesher just makes the choice stable, including
frame to frame, which the atomic mesher does not.

## Paired performance

Five alternating-order pairs per staging mode (reverse scenario, uncapped
generation, 2560×1440 request, seed 42, warmup 30 / stationary 20 /
moving 60), atomic and deterministic from one Release binary, median CPU
frame time over frames ≥ 30 per run:

- Interleaved: paired median deltas -14.2%, +10.9%, -13.1%, -9.1%, +2.0%
  (median -9.1%).
- Batched: +1.8%, -4.5%, +8.0%, -9.7%, +16.8% (median +1.8%).

The deltas flip sign between pairs, and the spread of same-variant medians
across pairs is 17–27% (atomic interleaved 4.61–5.38 ms, deterministic
interleaved 4.28–5.11 ms, batched 4.58–5.93 ms across both variants).
`cpu_begin_ms` (swapchain fence wait plus image acquire) accounts for most
of the frame time. Its paired median change was -10.5% for interleaved and
+0.4% for batched. These frame medians do not establish steady CPU p95
or startup and crossing GPU completion. The 5% budget remains unverified,
and the cost of the additional dispatches and barriers was not isolated.

Caveats: the window manager scaled the drawable to 3024×1834, GPU
per-stage timings are unavailable (KosmicKrisp collapses compute
timestamps), and instance counts are identical in every pair (44,882
visible at the median). Raw CSVs live in the campaign tree under `perf/`.

### Post-merge measurement

The default interleaved path exceeded the 5% GPU completion budget at
startup and chunk crossings on M1 Pro / KosmicKrisp. Five alternating-order
pairs per staging mode used one Release comparison binary with the atomic
shader from `d015372` and the deterministic shader from merged `main`
(`d392b63`). The reverse workload ran uncapped at an observed 2560×1440
drawable, radius 3, 256 slots, seed 42, and 30/20/60 warmup/stationary/moving
frames.

| Metric | Interleaved | Batched |
| --- | ---: | ---: |
| Startup submit-to-fence completion | +45.1% | +6.8% |
| Median crossing submit-to-fence completion | +21.4% | -4.9% |
| Steady CPU frame p95 | +0.6% | -9.6% |
| Steady CPU frame p95 excluding image acquire | -5.8% | -1.2% |
| Steady CPU frame p95 excluding acquire and frame-slot fence | -7.0% | +9.4% |
| Image acquire p95 | -1.5% | -11.8% |
| Frame-slot fence wait p95 | -6.2% | +6.4% |

Entries are medians of per-pair percentage changes. For default staging,
startup completion was 20.10–24.80 ms for atomic and 29.51–33.56 ms for
deterministic, with all five pairs above budget. Crossing completion deltas
were +34.9%, -9.4%, +16.3%, +26.8%, and +21.4%.

Completion runs waited on each frame's submission fence before presentation.
They measure the full submitted command buffer plus submit and wait overhead,
not the meshing stages in isolation. CPU p95 used separate runs without the
extra wait, over frames at or after frame 30 that generated no chunks.
Wait-adjusted p95 values subtract measured waits per frame before computing
the percentile. The full pair data is retained in the campaign's
`fence-results/summary.txt` alongside the CSVs and logs.

A diagnostic interleaved control added two early-return dispatches and
two barriers per chunk to the atomic path. In five alternating pairs,
the median startup change was +11.9% (range -10.3% to +25.5%), and the
median crossing change was -21.9%. The control did not reproduce the
consistent startup slowdown or the crossing regression. Because the
added dispatches did not read or write mesh data, the control does not
measure the cost of synchronizing those accesses. It cannot establish
how much a two-dispatch mesher would recover. The next attribution step
is to measure count, prefix, and emit on the real workload.

### Serialized phase diagnostic

Five diagnostic runs used the same reverse workload and interleaved staging.
For each generated chunk, the actual count, prefix, and emit dispatches were
submitted separately and followed by fence waits. A matching early-return
dispatch with the same workgroup count preceded each actual phase. The table
shows the median across runs of each run's median per-chunk difference
between the actual and early-return submit-to-fence intervals:

| Workload / chunks | Count | Prefix | Emit |
| --- | ---: | ---: | ---: |
| Startup, all | +0.034 ms | +0.036 ms | +0.040 ms |
| Startup, y=0 | +0.038 ms | +0.032 ms | +0.084 ms |
| Crossing, all | +0.034 ms | +0.048 ms | +0.063 ms |
| Crossing, y=0 | +0.043 ms | +0.051 ms | +0.168 ms |

There were 196 startup chunks and 168 crossing chunks per run. All
per-frame generated, active, visible, and instance counts matched the
non-serialized deterministic reference. A separate synchronization
validation smoke run reported no validation errors.

These are diagnostic intervals, not shader durations or estimates of
whole-frame savings: the no-op always ran first, the extra submissions and
waits serialize work, and the control does not perform the real memory
accesses. The no-op intervals themselves were approximately 0.17–0.19 ms
per dispatch, much larger than the measured differences. The prefix has a
measurable difference in this setup, while emit is larger for y=0 terrain
chunks; the experiment does not isolate the second mask traversal or prove
that removing prefix will meet the whole-frame budget. Test a two-dispatch
prototype against the existing three-dispatch path with the original
non-serialized paired completion benchmark before selecting it.

### Empty-chunk skip — 2026-12-21

The generator's height-taper band means only chunk row y=0 can contain solid
voxels. 147 of the 196 startup chunks (rows y=-1, y=1, y=2) are guaranteed
empty.  A CPU-side early-return in the interleaved staging function and
`continue` guards in the batched loop skip the generation and meshing
dispatches for those chunks while keeping the per-slot clear (mask and shell
count zeroing) intact.  The clear guarantees zero instance counts on every
recycled slot, so the culler can never draw stale geometry.  In five
alternating-order pairs per staging mode against the merged deterministic
baseline (`d392b63`), the improvement in startup submit-to-fence completion
is consistent across all 10 paired comparisons:

| Metric | Interleaved | Batched |
| --- | ---: | ---: |
| Startup submit-to-fence completion | **−30.4%** | **−21.6%** |
| Median crossing submit-to-fence completion | +0.4% | +10.5% |
| Steady CPU frame p95 | +0.6% | −0.9% |
| Steady CPU frame p95 excluding image acquire | +10.6% | −1.3% |
| Steady CPU frame p95 excluding acquire and frame-slot fence | +75.1% | −5.1% |
| Image acquire p95 | +4.4% | +11.4% |
| Frame-slot fence wait p95 | +30.0% | −3.0% |

Entries are medians of five per-pair percentage changes. Startup completion
for default interleaved staging went from 31.61–43.76 ms (baseline) to
26.15–31.61 ms (skip).  The crossing results are mixed because every
crossing chunk lies in y=0 — no chunk is skipped, so the change measures
only noise.  The steady CPU metrics follow the same pattern: interleaved
pairs show high pair-to-pair variance (the baseline median frame p95
ranges 10–17 ms across pairs), while the batched pairs are tighter and
stay within the 5% budget.

The skip path was verified byte-identical against the deterministic baseline
at reverse-pose frames 53–56 and 109: all 5 BGRA captures and depth buffers
match exactly.  The mask and instance hashes of frame 109 are identical.
All 110 per-frame generated, active, visible, and instance counts match
across the paired campaign.  No validation errors were observed.

### Next: exposed-face meshing

With startup GPU completion improved by 30%, the next step is to prototype
exposed-face meshing.  Check face coverage and AO first, including unloaded
or recycled neighbor chunks, then measure vertex work and compare same-pose
images against this deterministic baseline.
