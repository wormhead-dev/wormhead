# Radiance Cascades performance (PR #38 stack head `577bdcc`, archived)

Archived measurements of the GPU radiance cascades global illumination path
at the pre-merge PR #38 stack head `577bdcc`, kept for comparison with the
merged-main [README](README.md) at `e6b900d7`. Fresh same-session rechecks
were added during the merged-main refresh.

- **Commit measured:** `577bdccbf89600d352ad4beae5fccac98634624c`
  (`app-core tests: the zoomed match screen checks the uploaded terrain mask`,
  pre-merge top of `feat/rc-setting` / PR #38).
- **Earlier benchmark archived:** [ce699e25.md](ce699e25.md) for
  `ce699e25c9d14cd50dcc2289cef896e16d5db787`, with its raw files preserved
  under [results/ce699e25/](results/ce699e25/).
- **Original raw evidence (`577bdcc` run, prior session):**
  - [results/577bdcc/d3d12.txt](results/577bdcc/d3d12.txt) (primary D3D12 run)
  - [results/577bdcc/d3d12-replicate.txt](results/577bdcc/d3d12-replicate.txt) (second D3D12 run)
  - [results/577bdcc/vulkan.txt](results/577bdcc/vulkan.txt) (primary Vulkan run)
- **Fresh rechecks during the `e6b900d7` refresh (same session, noisy shared
  GPU):**
  - [results/577bdcc/d3d12-recheck.txt](results/577bdcc/d3d12-recheck.txt)
  - [results/577bdcc/d3d12-recheck2.txt](results/577bdcc/d3d12-recheck2.txt)
  - [results/577bdcc/vulkan-recheck.txt](results/577bdcc/vulkan-recheck.txt)
  - [results/577bdcc/vulkan-recheck2.txt](results/577bdcc/vulkan-recheck2.txt)
- **Harness:** [harness/](harness/README.md). The `577bdcc` hook patch is
  preserved as
  [harness/presenter-bench-hooks-577bdcc.patch](harness/presenter-bench-hooks-577bdcc.patch);
  the benchmark source used at that commit is recoverable from commit
  `ef0a48b`.

## Environment

- Windows x64, MSVC 14.52.37025 (Visual Studio 18 Community), Release build,
  SDL3 3.4.18, Ninja/CMake, ccache.
- NVIDIA GeForce RTX 5070 Ti (driver 32.0.16.2140) was the active GPU;
  `nvidia-smi` showed 96-100% GPU utilization, 2880-2917 MHz graphics clock,
  14001 MHz memory clock and ~6.7 GiB used during the runs. The machine also
  has an AMD Radeon iGPU. SDL's default driver was `direct3d12`; `vulkan`
  was measured explicitly with `RC_BENCH_DRIVER=vulkan`.
- Offscreen `R8G8B8A8_UNORM` target, no swapchain and no vsync.

## Methodology

The measurement approach is unchanged from the `ce699e25` benchmark so the
numbers are comparable:

- **CPU wall clock around real GPU work.** SDL 3.4.18 exposes fences but no
  GPU timestamp query API. Each frame acquires a command buffer, calls
  `Presenter::draw` (`record_ms`), submits with
  `SDL_SubmitGPUCommandBufferAndAcquireFence` and waits with
  `SDL_WaitForGPUFences`; the reported frame time is the wall time from
  before acquire to after the fence wait.
- Batched throughput was also recorded (several frames queued, fence on the
  last). On GPU-bound GI-on frames it matches fence-waited latency within
  1-3%; on cheap GI-off frames the batched number is driver submission
  overhead, so the fence-waited median is primary.
- **Synthetic match-like 2D scene**, pre-drawn once into a `GPURenderer`:
  full-screen background, land ground with hills, three ledges, a pillar and
  an overhang, plus eight object blocks; the same geometry feeds the terrain
  mask. `GPURenderer::draw` scene raster is excluded; the benchmark times
  the presenter, RC/post chain and its CPU-side uploads only.
- **32 lights by default**, radius `height / 6` (80 / 120 / 180 / 240 / 360
  px at 640x480 / 1280x720 / 1920x1080 / 2560x1440 / 3840x2160), strength
  256. Light-count runs use 0 / 32 / 128 / 256 lights at radius 180 on
 1920x1080.
- **Pass breakdown** uses the temporary stop-stage hooks in
  `Presenter::draw` (see [harness](harness/README.md)); separate runs stop
  after each stage and medians are differenced. Rays/merge also use
  cumulative cascade limits. Small late passes (gather, resolve, present)
  carry roughly +/-0.2-0.5 ms noise; the ray and sky split is well above
  noise.
- **Terrain upload** is measured at a fixed 1280x720 view with map sizes
  1920x696, 3840x1392 and 7680x2784, comparing a cached revision with
  incrementing the revision every frame so the full mask is staged and
  uploaded.
- **Memory** is analytical (texture dimensions and formats from the
  presenter and map size), not driver-reported allocation. It excludes
  `GPURenderer` planes and the screen target (~4 bytes/pixel each) and driver
  allocation padding.

The benchmark scene itself is unchanged; the app's terrain-tracking changes
(`MatchLand`/`MatchWorld`) are outside `Presenter` and are exercised only as
the `SkyTerrain` revision/readback contract in the upload test.

## Results at `577bdcc`

### GI off/on and bloom across resolutions

Fence-waited median / p95 in ms, FPS from median, 32 lights, map = view.
D3D12 (`results/577bdcc/d3d12.txt`):

| Resolution | GI | Bloom | Median ms | p95 ms | FPS |
|---|---:|---:|---:|---:|---:|
| 640x480 | off | off | 0.096 | 0.143 | 10,406 |
| 640x480 | off | on | 0.106 | 0.147 | 9,416 |
| 640x480 | on | off | 2.102 | 2.159 | 476 |
| 640x480 | on | on | 2.140 | 2.196 | 467 |
| 1280x720 | off | off | 0.095 | 0.121 | 10,549 |
| 1280x720 | off | on | 0.139 | 0.174 | 7,215 |
| 1280x720 | on | off | 4.092 | 4.143 | 244 |
| 1280x720 | on | on | 4.119 | 4.267 | 243 |
| 1920x1080 | off | off | 0.119 | 0.128 | 8,432 |
| 1920x1080 | off | on | 0.199 | 0.226 | 5,033 |
| 1920x1080 | on | off | 8.811 | 8.902 | 113.5 |
| 1920x1080 | on | on | 8.886 | 9.024 | 112.5 |
| 2560x1440 | off | off | 0.182 | 0.191 | 5,504 |
| 2560x1440 | off | on | 0.320 | 0.338 | 3,125 |
| 2560x1440 | on | off | 15.370 | 15.695 | 65.1 |
| 2560x1440 | on | on | 15.586 | 15.731 | 64.2 |
| 3840x2160 | off | off | 0.258 | 0.274 | 3,876 |
| 3840x2160 | off | on | 0.549 | 0.782 | 1,821 |
| 3840x2160 | on | off | 34.984 | 35.255 | 28.6 |
| 3840x2160 | on | on | 35.314 | 39.668 | 28.3 |

Vulkan (`results/577bdcc/vulkan.txt`):

| Resolution | GI | Bloom | Median ms | p95 ms | FPS |
|---|---:|---:|---:|---:|---:|
| 640x480 | off | off | 0.085 | 0.098 | 11,737 |
| 640x480 | off | on | 0.119 | 0.152 | 8,410 |
| 640x480 | on | off | 1.685 | 1.712 | 593 |
| 640x480 | on | on | 1.727 | 1.899 | 579 |
| 1280x720 | off | off | 0.111 | 0.139 | 9,042 |
| 1280x720 | off | on | 0.169 | 0.183 | 5,928 |
| 1280x720 | on | off | 3.385 | 3.476 | 295 |
| 1280x720 | on | on | 3.456 | 3.546 | 289 |
| 1920x1080 | off | off | 0.123 | 0.129 | 8,150 |
| 1920x1080 | off | on | 0.226 | 0.276 | 4,429 |
| 1920x1080 | on | off | 7.042 | 7.128 | 142.0 |
| 1920x1080 | on | on | 7.197 | 7.527 | 138.9 |
| 2560x1440 | off | off | 0.155 | 0.200 | 6,464 |
| 2560x1440 | off | on | 0.315 | 0.356 | 3,173 |
| 2560x1440 | on | off | 12.078 | 12.385 | 82.8 |
| 2560x1440 | on | on | 12.320 | 12.673 | 81.2 |
| 3840x2160 | off | off | 0.284 | 0.310 | 3,521 |
| 3840x2160 | off | on | 0.608 | 0.706 | 1,645 |
| 3840x2160 | on | off | 27.497 | 27.692 | 36.4 |
| 3840x2160 | on | on | 27.949 | 28.181 | 35.8 |

Notes:

- D3D12 replicate (`results/577bdcc/d3d12-replicate.txt`) matched within
  run-to-run noise on most rows (for example 1080p GI on: 9.154 ms vs
  8.811 ms, +3.9%; 4K GI on: 35.052 ms vs 34.984 ms, +0.2%).
- GI off remains negligible (0.08-0.6 ms), and CPU record time on GI-on
  frames remains 0.06-0.19 ms (under ~2%).
- Estimated FPS excluding scene raster/vsync: 1080p is comfortably above 60
  on both drivers (D3D12 ~113, Vulkan ~142); 1440p is comfortable on Vulkan
  (~83) and borderline on D3D12 (~65); 4K is below 60 on both (D3D12 ~29,
  Vulkan ~36).
- Bloom adds ~0.02-0.10 ms at 1080p and ~0.3-0.45 ms at 4K (GI-off rows are
  clearest); on GI-on frames it is mostly inside noise.

### Pass breakdown

1920x1080, 32 lights, bloom off. Cumulative medians from prefix runs and
marginal costs:

D3D12, GI on (`577bdcc`):

| Stage | Cumulative median ms | Marginal cost ms |
|---|---:|---:|
| Base resolve (`image_`) | 0.118 | 0.118 |
| + emission | 0.152 | ~0.034 |
| + seed | 0.171 | ~0.019 |
| + jump flood (11 passes, 1024 to 1 px) | 0.551 | ~0.380 |
| + sky grid (4-pixel cells) | 3.131 | ~2.580 |
| + rays (5 cascades) | 8.457 | ~5.326 |
| + merge (4 cascades) | 8.804 | ~0.347 |
| + gather, rc_resolve, present | 8.837 full | ~0.033 combined |

Vulkan, GI on (`577bdcc`):

| Stage | Cumulative median ms | Marginal cost ms |
|---|---:|---:|
| Base resolve | 0.087 | 0.087 |
| + emission | 0.132 | ~0.045 |
| + seed | 0.164 | ~0.032 |
| + jump flood (11 passes) | 0.553 | ~0.389 |
| + sky grid (4-pixel cells) | 2.568 | ~2.015 |
| + rays (5 cascades) | 6.700 | ~4.132 |
| + merge (4 cascades) | 6.980 | ~0.280 |
| + gather, rc_resolve, present | 7.134 full | ~0.154 combined |

4K breakdown (10-frame medians):

| Stage | D3D12 ms | Vulkan ms |
|---|---:|---:|
| Base resolve | 0.202 | 0.185 |
| + emission, seed, jump flood (12 flood passes) | 1.986 (~1.78 rest) | 1.916 (~1.73 rest) |
| + sky grid (4-pixel cells) | 10.152 (**sky ~8.166**) | 8.104 (**sky ~6.188**) |
| + rays (5 cascades) | 33.416 (**rays ~23.264**) | 26.073 (**rays ~17.969**) |
| + merge (4 cascades) | 34.664 (**merge ~1.248**) | 27.180 (**merge ~1.107**) |
| + gather, rc_resolve, present | 35.067 full | 27.741 full |

At 1080p the new sky grid is ~28-29% of the complete GI-on frame and rays
~60%; at 4K rays are ~65-66%, sky ~22-23%, flood ~5%, merge ~3%. The
Catmull-Rom 16-sample reconstruction in `rc_resolve` sits inside the
combined `gather + rc_resolve + present` residual: ~0.03-0.15 ms at 1080p
and ~0.40-0.56 ms at 4K (versus 0.07-0.10 ms and 0.19-0.38 ms on the fresh
`ce699e25` recheck), so its added cost is at most a few tenths of a ms.

### Per-cascade ray cost (1080p)

Cumulative medians from cascade limits, starting before rays (the
`rays_limit_0` row already includes sky), then adding cascades 0 through 4:

| Driver | before rays | + c0 | + c1 | + c2 | + c3 | + c4 |
|---|---:|---:|---:|---:|---:|---:|
| D3D12 cumulative ms | 3.138 | 3.231 | 3.438 | 3.873 | 5.164 | 8.420 |
| D3D12 increment ms | - | ~0.093 | ~0.207 | ~0.435 | ~1.291 | ~3.256 |
| Vulkan cumulative ms | 2.580 | 2.646 | 2.830 | 3.235 | 4.279 | 6.772 |
| Vulkan increment ms | - | ~0.066 | ~0.184 | ~0.405 | ~1.044 | ~2.493 |

Cascade 4 (interval 340-1364 px) remains the single hottest ray pass:
~3.26 ms D3D12 / ~2.49 ms Vulkan, ~60-62% of all ray time and roughly
37-45% of the complete GI-on frame at 1080p.

### Light-count scaling (1920x1080, GI on, bloom off)

| Driver | Lights | Full median ms | Full p95 ms | Emission pass delta ms | CPU record ms |
|---|---:|---:|---:|---:|---:|
| D3D12 | 0 | 8.846 | 8.949 | ~0.030 | 0.056 |
| D3D12 | 32 | 8.902 | 8.994 | ~0.041 | 0.093 |
| D3D12 | 128 | 8.922 | 9.089 | ~0.099 | 0.100 |
| D3D12 | 256 | 9.021 | 9.452 | ~0.209 | 0.125 |
| Vulkan | 0 | 7.031 | 7.111 | ~0.036 | 0.093 |
| Vulkan | 32 | 7.058 | 7.176 | ~0.055 | 0.109 |
| Vulkan | 128 | 7.179 | 7.410 | ~0.092 | 0.156 |
| Vulkan | 256 | 7.223 | 7.358 | ~0.161 | 0.177 |

Light count is still not a bottleneck: 256 lights add ~0.1-0.15 ms total
over 0 lights at 1080p, mostly the emission pass and CPU buffer build.

### Terrain mask upload and memory

1280x720 view, GI on, bloom off, 32 lights. Cached leaves the revision
unchanged; every-frame increments it so the full mask is staged/uploaded
each frame.

| Driver | Map | Cached median ms | Every-frame median ms | Delta median ms | CPU record delta ms | Wait delta ms |
|---|---|---:|---:|---:|---:|---:|
| D3D12 | 1920x696 | 4.093 | 4.180 | +0.087 | +0.042 | +0.048 |
| D3D12 | 3840x1392 | 4.153 | 4.459 | +0.306 | +0.127 | +0.194 |
| D3D12 | 7680x2784 | 4.152 | 5.354 | +1.202 | +0.455 | +0.754 |
| Vulkan | 1920x696 | 3.444 | 3.537 | +0.093 | +0.028 | +0.044 |
| Vulkan | 3840x1392 | 3.511 | 3.826 | +0.315 | +0.119 | +0.185 |
| Vulkan | 7680x2784 | 3.526 | 4.731 | +1.205 | +0.454 | +0.748 |

The upload is skipped entirely when the revision is unchanged. The mask
memory footprint is unchanged (R8_UINT texture plus staging transfer buffer,
both retained at full map size):

| Map | Bytes per copy | Retained texture + transfer |
|---|---:|---:|
| 1920x696 | 1,336,320 B (1.27 MiB) | 2.55 MiB |
| 3840x1392 | 5,346,048 B (5.10 MiB) | 10.20 MiB |
| 7680x2784 | 21,381,120 B (20.39 MiB) | 40.77 MiB |

### RC and presenter memory

Analytical MiB, map = view, bloom cell 4, 32 lights, from `MEM` lines in
`results/577bdcc/d3d12.txt`:

| Resolution | RC targets | Presenter total, no bloom | Presenter total, bloom |
|---|---:|---:|---:|
| 640x480 | 20.89 | 23.23 | 26.16 |
| 1280x720 | 62.81 | 69.84 | 78.63 |
| 1920x1080 | 140.74 | 156.56 | 176.33 |
| 2560x1440 | 249.95 | 278.08 | 313.23 |
| 3840x2160 | 562.37 | 625.65 | 704.75 |

At 1920x1080 the RC target breakdown is emission 15.82, SDF a+b 31.64,
sky grid 1.01 (was 0.25), probe 0.99, raw cascade atlases 39.73, merged
cascade atlases 31.77, lit image 15.82, terrain texture+transfer 3.96
(view-sized map; a standard 1920x696 map saves ~1.4 MiB, bringing presenter
totals to roughly 155.1 / 174.9 MiB). The sky grid grew 4x in memory
(0.16 / 0.45 / 1.01 / 1.79 / 4.00 MiB at 480p / 720p / 1080p / 1440p /
4K, from 0.04 / 0.11 / 0.25 / 0.45 / 1.00 MiB before).

## Before/after vs `ce699e25`

### Why the preserved `ce699e25` numbers need care

The original `ce699e25` run and the `577bdcc` refresh were separated by a
session in which the same machine's effective GPU throughput drifted by
~10-15%. A fresh recheck of the unchanged `ce699e25` binary was therefore
run under the same conditions as `577bdcc` (files:
[results/ce699e25/d3d12-recheck.txt](results/ce699e25/d3d12-recheck.txt)
and [results/ce699e25/vulkan-recheck.txt](results/ce699e25/vulkan-recheck.txt)).
Key medians (ms, GI on, bloom off, 32 lights, or GI-off where noted):

| Configuration | ce699e25 preserved | ce699e25 fresh recheck | 577bdcc |
|---|---:|---:|---:|
| D3D12 1080p GI on | 8.443 | 7.169 | 8.811 |
| D3D12 4K GI on | 38.024 | 33.094 | 34.984 |
| Vulkan 1080p GI on | 6.000 | 6.038 | 7.042 |
| Vulkan 4K GI on | 28.569 | 25.911 | 27.497 |
| D3D12 1080p GI off | 0.145 | 0.122 | 0.119 |
| D3D12 4K GI off | 0.300 | 0.283 | 0.258 |

The stale-vs-new deltas alone would misleadingly suggest 4K got ~8% faster
(D3D12 38.024 -> 34.984 ms) while 1080p got ~4% slower; the fresh recheck
shows the `ce699e25` binary itself dropped from 38.024 to 33.094 ms at 4K
(-13%) and 8.443 to 7.169 ms at 1080p (-15%). Against the same-session
`ce699e25` recheck, `577bdcc` is **slower**:

| Driver | Resolution | ce699e25 recheck | 577bdcc | Delta |
|---|---:|---:|---:|---:|
| D3D12 | 1920x1080 | 7.169 | 8.811 | +1.642 ms (+22.9%) |
| D3D12 | 3840x2160 | 33.094 | 34.984 | +1.890 ms (+5.7%) |
| Vulkan | 1920x1080 | 6.038 | 7.042 | +1.004 ms (+16.6%) |
| Vulkan | 3840x2160 | 25.911 | 27.497 | +1.586 ms (+6.1%) |

All-resolution same-session GI-on/bloom-off medians (ms):

| Resolution | D3D12 ce699e25 -> 577bdcc | Vulkan ce699e25 -> 577bdcc |
|---|---:|---:|
| 640x480 | 2.108 -> 2.102 (-0.006) | 1.654 -> 1.685 (+0.031) |
| 1280x720 | 3.810 -> 4.092 (+0.282) | 3.275 -> 3.385 (+0.110) |
| 1920x1080 | 7.169 -> 8.811 (+1.642) | 6.038 -> 7.042 (+1.004) |
| 2560x1440 | 12.358 -> 15.370 (+3.012) | 10.861 -> 12.078 (+1.217) |
| 3840x2160 | 33.094 -> 34.984 (+1.890) | 25.911 -> 27.497 (+1.586) |

### Pass-level before/after (same-session recheck vs `577bdcc`)

1080p, 32 lights, bloom off, median ms (marginal costs):

| Stage | D3D12 ce699e25 | D3D12 577bdcc | Vulkan ce699e25 | Vulkan 577bdcc |
|---|---:|---:|---:|---:|
| Base resolve | 0.093 | 0.118 | 0.082 | 0.087 |
| Emission | 0.034 | 0.034 | 0.034 | 0.045 |
| Seed | 0.028 | 0.019 | 0.024 | 0.032 |
| Jump flood (11 passes) | 0.392 | 0.380 | 0.391 | 0.389 |
| **Sky grid** | **1.321** | **2.580** | **1.109** | **2.015** |
| **Rays (5 cascades)** | **4.852** | **5.326** | **3.954** | **4.132** |
| Merge (4 cascades) | 0.391 | 0.347 | 0.303 | 0.280 |
| Gather + resolve + present | 0.066 | 0.033 | 0.097 | 0.154 |
| **Full** | **7.177** | **8.837** | **5.994** | **7.134** |

4K, 32 lights, bloom off, median ms (marginal costs):

| Stage | D3D12 ce699e25 | D3D12 577bdcc | Vulkan ce699e25 | Vulkan 577bdcc |
|---|---:|---:|---:|---:|
| Base resolve | 0.183 | 0.202 | 0.182 | 0.185 |
| Emission + seed + flood (12 passes) | 1.821 | 1.784 | 1.753 | 1.731 |
| **Sky grid** | **8.401** | **8.166** | **6.571** | **6.188** |
| **Rays (5 cascades)** | **21.261** | **23.264** | **15.567** | **17.969** |
| Merge (4 cascades) | 1.352 | 1.248 | 0.805 | 1.107 |
| Gather + resolve + present | 0.187 | 0.403 | 0.378 | 0.561 |
| **Full** | **33.205** | **35.067** | **25.256** | **27.741** |

What changed:

- **Sky grid/cell change:** at 1080p the four-pixel grid plus Catmull-Rom
  reconstruction adds ~1.26 ms D3D12 and ~0.91 ms Vulkan (sky pass roughly
  doubles: 1.32 -> 2.58 ms and 1.11 -> 2.02 ms) and 4x sky-grid memory.
  At 4K the measured sky pass did **not** grow (8.40 -> 8.17 ms D3D12,
  6.57 -> 6.19 ms Vulkan) despite 4x cells; treat that as an unexpected
  result to confirm with GPU timestamp profiling rather than assuming a
  4x cost. The Catmull-Rom reconstruction itself is not a large pass
  (inside the small late residual).
- **Ray boundary handling:** the `rc_rays` corner validity/distance change
  adds ~0.47 ms D3D12 / ~0.18 ms Vulkan at 1080p and ~2.00 / ~2.40 ms at
  4K in these runs; cascade 4 still dominates ray time.
- **Terrain upload caching remains effective** and its timing is essentially
  unchanged relative to the GI frame; standard 1920x696 upload still costs
  ~0.09 ms (cached zero) and larger maps scale with CPU staging bytes.
- **App wiring:** unlike `ce699e25`, the final stack *does* pass
  `global_illumination` through `WorldPicture`/`MatchWorld` and tracks the
  terrain mask for sky shadows; that code is outside the presenter
  benchmark harness, which still calls `Presenter::draw` directly with
  `global_illumination = true`.

## Recommendations and next steps

1. **Profile the 4-pixel sky grid with GPU timestamps before tuning it.**
   At 1080p it is now ~29% of GI-on time (2.6 ms D3D12 / 2.0 ms Vulkan)
   and 4x memory (1.01 MiB at 1080p, 4.0 MiB at 4K). The 4K wall-time not
   growing as expected needs timestamp confirmation. Candidates: reduce
   `SKY_STEPS`/raising step size, fewer than 16 rays at high resolution,
   coarser cells only where the map is open (adaptive cell size), or cache
   cells/reuse across static frames.
2. **Keep cascade 4 rays as the primary optimization target.** It is
   ~3.26 ms D3D12 / ~2.49 ms Vulkan at 1080p (~60% of ray time) and still
   the largest single pass at 4K. Revisit cascade count/interval cap,
   adaptive iterations/step size, and cheaper corner/boundary checks;
   consider evaluating the new `corner_distance` path's extra rays cost
   against a precomputed/edge-only branch.
3. **Recover the ray boundary-handling cost if possible.** The final stack
   added ~0.2-0.5 ms at 1080p and ~2 ms at 4K to ray time relative to the
   fresh `ce699e25` build. The extra boundary work is correctness-driven,
   but can likely be hoisted or limited to probes near picture edges.
4. **Accept or tune the 1080p sky-grid cost.** The visual goal (smooth
   Catmull-Rom sky with 4-pixel cells) costs about 0.9-1.3 ms at 1080p;
   this is the main reason 1080p GI-on is ~17-23% slower than `ce699e25`.
   If 1080p headroom matters, a quality tier with 8-pixel cells or a
   lower sky-target resolution could recover most of it with less sharpness.
5. **4K and 1440p quality scaling still needed.** On this GPU, 4K is
   ~29 FPS D3D12 / ~36 FPS Vulkan before scene raster and vsync; 1440p is
   ~65 FPS D3D12 / ~83 FPS Vulkan. A resolution/quality cap for GI, or
   scaling cascade/sky work with target size, is the practical guard.
6. **Lights, bloom, flood and memory footprint are not the first targets.**
   Lights up to 256 add ~0.1-0.15 ms; bloom ~0.1-0.3 ms; jump flood is
   ~0.4 ms at 1080p and ~1.7-1.8 ms at 4K; terrain uploads are cached and
   reasonable. Presenter memory is now ~156.6 MiB (no bloom) / ~176.3 MiB
   (bloom) at 1080p with a view-sized map, and ~626 / ~705 MiB at 4K.

## Caveats

- Synthetic scene and presenter-only timing: no real map art, HUD/front
  layers, particles, `GPURenderer::draw` raster cost, swapchain or vsync.
- Timing is CPU wall clock around submission and fence wait; SDL 3.4.18 has
  no exposed GPU timestamp queries. Per-pass numbers are prefix differences
  with small-pass noise as noted.
- GPU session state drifted ~10-15% between the original `ce699e25` run and
  this refresh. Compare `577bdcc` against the fresh `ce699e25` rechecks in
  the same session; the preserved original `ce699e25` files are kept in
  `results/ce699e25/` as the originally published baseline.
- Memory figures are analytical, not driver-reported allocations.
- One machine and GPU (RTX 5070 Ti), Windows x64, MSVC Release, SDL3 3.4.18.
  Other GPUs, drivers and shader compilers will differ.
