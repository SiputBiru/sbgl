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

Next: prototype exposed-face meshing as a separate change. Check face coverage
and AO first, including unloaded or recycled neighbor chunks, then measure
vertex work and compare same-pose images against this deterministic baseline.
