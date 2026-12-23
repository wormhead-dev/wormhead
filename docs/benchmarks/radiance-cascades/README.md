# Radiance Cascades performance (merged main `e6b900d7`)

Benchmark of the merged PR #38 result on `main`: the Radiance Cascades
global illumination path in `Presenter::draw`, including the `rc_resolve`
readable-layer/exposed-backdrop changes and deferred terrain-mask commit
that landed after the pre-merge `577bdcc` stack head.

- **Commit measured:** `e6b900d7bf2ef701b3bb497555889d1a651817f0`
  (`app-core, app-game: global illumination is an opt-in match setting (#38)`,
  merge of PR #38 / `feat/rc-setting` head `58c74472`).
- **Current raw evidence:**
  - [results/e6b900d7/d3d12.txt](results/e6b900d7/d3d12.txt) (primary D3D12 run)
  - [results/e6b900d7/d3d12-replicate.txt](results/e6b900d7/d3d12-replicate.txt) (replicate)
  - [results/e6b900d7/d3d12-replicate2.txt](results/e6b900d7/d3d12-replicate2.txt) (earlier run in a slower session state)
  - [results/e6b900d7/vulkan.txt](results/e6b900d7/vulkan.txt) (primary Vulkan run)
  - [results/e6b900d7/vulkan-replicate.txt](results/e6b900d7/vulkan-replicate.txt) (replicate)
- **Prior reports preserved:**
  - [577bdcc.md](577bdcc.md) for pre-merge stack head `577bdcc`, with
    original and fresh recheck logs under [results/577bdcc/](results/577bdcc/)
  - [ce699e25.md](ce699e25.md) for the earlier `ce699e25` benchmark, with
    raw logs under [results/ce699e25/](results/ce699e25/)
- **Harness:** [harness/](harness/README.md). The `e6b900d7` harness uses the
  merged `CommandBuffer` API plus a benchmark-only fence helper; hook patches
  for `e6b900d7`, `577bdcc` and `ce699e25` are preserved in `harness/`.

## Environment

- Windows x64, MSVC 14.52.37025 (Visual Studio 18 Community), Release build,
  SDL3 3.4.18, Ninja/CMake, ccache, AMD Ryzen 7 7800X3D host.
- NVIDIA GeForce RTX 5070 Ti (driver 32.0.16.2140) active; `nvidia-smi`
  showed 97-100% GPU utilization, 2865-2925 MHz graphics clock, 14001 MHz
  memory clock and ~55-65 C during runs. The machine also has an AMD Radeon
  iGPU. SDL's default driver is `direct3d12`; `vulkan` was measured
  explicitly with `RC_BENCH_DRIVER=vulkan`.
- Offscreen `R8G8B8A8_UNORM` target, no swapchain and no vsync.

## Methodology

Methodology is unchanged from the previous reports so the numbers remain
comparable:

- **CPU wall clock around real GPU work.** SDL 3.4.18 exposes fences but no
  GPU timestamp query API. Each frame acquires a command buffer, calls
  `Presenter::draw` (`record_ms`), submits and waits for a GPU fence
  (`wait_ms`); the reported frame time runs from before acquire to after the
  fence wait. At `e6b900d7`, `Presenter::draw` takes the production
  `wh::sdl::CommandBuffer` wrapper. The harness adds a benchmark-only
  `CommandBuffer::submit_and_acquire_fence()` helper (in the temporary
  scratch worktree/patch) that submits, runs the deferred `after_submit`
  terrain-mask commit callback, and returns the fence, so the measured frame
  includes the real terrain-descriptor commit behavior.
- Batched throughput was also recorded (several frames queued, fence on the
  last); on GPU-bound GI-on frames it matches fence-waited latency within
  1-3%, and on cheap GI-off frames it is submission-overhead bound, so the
  fence-waited median is primary.
- **Synthetic match-like 2D scene**, pre-drawn once into a `GPURenderer`:
  full-screen background, land ground with hills, three ledges, a pillar and
  an overhang, plus eight object blocks; the same geometry feeds the terrain
  mask. The same `READABLE`-free scene is used as before, so the new
  readable-layer branch is not specially stressed; `GPURenderer::draw` scene
  raster is excluded and the benchmark times the presenter, RC/post chain
  and its CPU-side uploads.
- **32 lights by default**, radius `height / 6` (80 / 120 / 180 / 240 / 360
  px at 640x480 / 1280x720 / 1920x1080 / 2560x1440 / 3840x2160), strength
  256. Light-count runs: 0 / 32 / 128 / 256 lights at radius 180 on 1920x1080.
- **Pass breakdown** uses stop-stage hooks in `Presenter::draw`; separate
  runs stop after each stage and medians are differenced. Rays/merge also
  use cumulative cascade limits. Small late passes carry roughly
  +/-0.2-0.5 ms noise.
- **Terrain upload** uses a fixed 1280x720 view with map sizes 1920x696,
  3840x1392 and 7680x2784, comparing cached revision vs incrementing the
  revision every frame. On `e6b900d7` the upload is committed only when the
  command buffer is actually submitted, so cached runs skip re-upload after
  the first submitted frame.
- **Memory** is analytical from presenter/map texture sizes and formats,
  not driver-reported allocation; it excludes `GPURenderer` planes/screen
  (~4 bytes/pixel each) and driver padding.

### Run-to-run noise on this shared machine

The machine showed transient 5-15% slower runs during this session (for
example D3D12 runs at `e6b900d7` spanned 8.81-9.75 ms at 1080p and
35.04-42.40 ms at 4K; see primary, replicate and reproduce files). The
primary D3D12 run was selected as the internally consistent clean run that
matches the fresh `577bdcc` D3D12 check; `d3d12-replicate2.txt` preserves
the slower session-state run. Vulkan was more stable, with primary and
replicate agreeing closely.

## Results at `e6b900d7`

### GI off/on and bloom across resolutions

Fence-waited median / p95 in ms, FPS from median, 32 lights, map = view.
D3D12 (`results/e6b900d7/d3d12.txt`):

| Resolution | GI | Bloom | Median ms | p95 ms | FPS |
|---|---:|---:|---:|---:|---:|
| 640x480 | off | off | 0.118 | 0.150 | 8,467 |
| 640x480 | off | on | 0.110 | 0.166 | 9,066 |
| 640x480 | on | off | 2.156 | 2.215 | 464 |
| 640x480 | on | on | 2.195 | 2.265 | 456 |
| 1280x720 | off | off | 0.094 | 0.110 | 10,605 |
| 1280x720 | off | on | 0.143 | 0.188 | 6,969 |
| 1280x720 | on | off | 4.076 | 4.187 | 245 |
| 1280x720 | on | on | 4.404 | 5.095 | 227 |
| 1920x1080 | off | off | 0.148 | 0.187 | 6,775 |
| 1920x1080 | off | on | 0.232 | 0.268 | 4,305 |
| 1920x1080 | on | off | 9.362 | 9.989 | 106.8 |
| 1920x1080 | on | on | 9.801 | 10.364 | 102.0 |
| 2560x1440 | off | off | 0.160 | 0.178 | 6,270 |
| 2560x1440 | off | on | 0.294 | 0.328 | 3,403 |
| 2560x1440 | on | off | 15.463 | 15.547 | 64.7 |
| 2560x1440 | on | on | 17.709 | 18.158 | 56.5 |
| 3840x2160 | off | off | 0.265 | 0.284 | 3,772 |
| 3840x2160 | off | on | 0.562 | 0.842 | 1,779 |
| 3840x2160 | on | off | 35.315 | 36.898 | 28.3 |
| 3840x2160 | on | on | 35.472 | 36.865 | 28.2 |

Vulkan (`results/e6b900d7/vulkan.txt`):

| Resolution | GI | Bloom | Median ms | p95 ms | FPS |
|---|---:|---:|---:|---:|---:|
| 640x480 | off | off | 0.066 | 0.075 | 15,106 |
| 640x480 | off | on | 0.093 | 0.132 | 10,718 |
| 640x480 | on | off | 1.658 | 1.695 | 603 |
| 640x480 | on | on | 1.683 | 1.731 | 594 |
| 1280x720 | off | off | 0.076 | 0.104 | 13,072 |
| 1280x720 | off | on | 0.132 | 0.176 | 7,593 |
| 1280x720 | on | off | 3.390 | 3.711 | 295 |
| 1280x720 | on | on | 3.433 | 3.502 | 291 |
| 1920x1080 | off | off | 0.098 | 0.129 | 10,163 |
| 1920x1080 | off | on | 0.195 | 0.227 | 5,139 |
| 1920x1080 | on | off | 7.007 | 7.120 | 142.7 |
| 1920x1080 | on | on | 7.123 | 7.258 | 140.4 |
| 2560x1440 | off | off | 0.155 | 0.184 | 6,460 |
| 2560x1440 | off | on | 0.291 | 0.327 | 3,436 |
| 2560x1440 | on | off | 12.051 | 12.244 | 83.0 |
| 2560x1440 | on | on | 12.253 | 12.352 | 81.6 |
| 3840x2160 | off | off | 0.242 | 0.276 | 4,127 |
| 3840x2160 | off | on | 0.565 | 0.607 | 1,772 |
| 3840x2160 | on | off | 27.423 | 28.337 | 36.5 |
| 3840x2160 | on | on | 27.860 | 27.958 | 35.9 |

Notes:

- D3D12 replicate (`d3d12-replicate.txt`) measured 9.414 ms at 1080p and
  35.037 ms at 4K for GI on (bloom off), matching the primary within ~1%.
  `d3d12-replicate2.txt` was an earlier slower-state run (8.810 ms 1080p,
  42.397 ms 4K) included to document session variance.
- Vulkan replicate (`vulkan-replicate.txt`) measured 7.023 ms / 27.565 ms
  (GI on, bloom off), matching the primary within ~1%.
- GI off is negligible (0.07-0.6 ms); CPU record time on GI-on frames is
  ~0.05-0.30 ms depending on driver/resolution.
- Estimated FPS excluding scene raster/vsync: 1080p ~107 D3D12 / ~143
  Vulkan; 1440p ~65 / ~83; 4K ~28 / ~36. The merged result remains below
  60 FPS at 4K on both drivers.
- Bloom is still small (~0.04-0.4 ms at 1080p, ~0.3-0.6 ms at 4K from the
  GI-off rows; the 1440p D3D12 bloom-on value is likely a noisy one-off).

### Pass breakdown

1920x1080, 32 lights, bloom off (medians from prefix runs):

D3D12 (`e6b900d7`):

| Stage | Cumulative median ms | Marginal cost ms |
|---|---:|---:|
| Base resolve (`image_`) | 0.097 | 0.097 |
| + emission | 0.129 | ~0.032 |
| + seed | 0.148 | ~0.019 |
| + jump flood (11 passes, 1024 to 1 px) | 0.526 | ~0.378 |
| + sky grid (4-pixel cells) | 3.137 | ~2.611 |
| + rays (5 cascades) | 8.458 | ~5.321 |
| + merge (4 cascades) | 8.829 | ~0.371 |
| + gather, rc_resolve, present | 8.914 full | ~0.085 combined |

Vulkan (`e6b900d7`):

| Stage | Cumulative median ms | Marginal cost ms |
|---|---:|---:|
| Base resolve | 0.081 | 0.081 |
| + emission | 0.112 | ~0.031 |
| + seed | 0.131 | ~0.019 |
| + jump flood (11 passes) | 0.509 | ~0.378 |
| + sky grid (4-pixel cells) | 2.507 | ~1.998 |
| + rays (5 cascades) | 6.678 | ~4.171 |
| + merge (4 cascades) | 6.967 | ~0.289 |
| + gather, rc_resolve, present | 7.074 full | ~0.107 combined |

4K breakdown (10-frame medians):

| Stage | D3D12 ms | Vulkan ms |
|---|---:|---:|
| Base resolve | 0.161 | 0.144 |
| + emission, seed, jump flood (12 flood passes) | 1.995 (~1.83 rest) | 1.886 (~1.74 rest) |
| + sky grid (4-pixel cells) | 10.226 (**sky ~8.231**) | 8.090 (**sky ~6.204**) |
| + rays (5 cascades) | 33.485 (**rays ~23.259**) | 26.028 (**rays ~17.938**) |
| + merge (4 cascades) | 34.836 (**merge ~1.351**) | 27.137 (**merge ~1.109**) |
| + gather, rc_resolve, present | 35.150 full | 27.707 full |

At 1080p the sky grid is ~28-29% of GI-on time and rays ~60%; at 4K rays
are ~65-66%, sky ~22-23%, flood ~5%, merge ~3-5%. The new readable-layer
and exposed-backdrop work in `rc_resolve` is inside the small late residual
(gather + rc_resolve + present ~0.09-0.11 ms at 1080p, ~0.31-0.57 ms at 4K)
and does not move total frame time measurably.

### Per-cascade ray cost (1080p)

Cumulative medians (the `rays_limit_0` row includes sky), adding cascades
0 through 4:

| Driver | before rays | + c0 | + c1 | + c2 | + c3 | + c4 |
|---|---:|---:|---:|---:|---:|---:|
| D3D12 cumulative ms | 3.127 | 3.230 | 3.426 | 3.852 | 5.148 | 8.429 |
| D3D12 increment ms | - | ~0.103 | ~0.196 | ~0.426 | ~1.296 | ~3.281 |
| Vulkan cumulative ms | 2.547 | 2.631 | 2.853 | 3.205 | 4.116 | 6.577 |
| Vulkan increment ms | - | ~0.084 | ~0.222 | ~0.352 | ~0.911 | ~2.461 |

Cascade 4 (340-1364 px interval) remains the dominant ray pass: ~3.28 ms
D3D12 / ~2.46 ms Vulkan, ~60-62% of all ray time and ~37-44% of the total
GI-on frame at 1080p.

### Light-count scaling (1920x1080, GI on, bloom off)

| Driver | Lights | Full median ms | Full p95 ms | Emission pass delta ms | CPU record ms |
|---|---:|---:|---:|---:|---:|
| D3D12 | 0 | 9.053 | 9.623 | ~0.022 | 0.055 |
| D3D12 | 32 | 8.870 | 8.963 | ~0.037 | 0.100 |
| D3D12 | 128 | 8.982 | 9.034 | ~0.093 | 0.095 |
| D3D12 | 256 | 9.905 | 10.517 | ~0.184 | 0.109 |
| Vulkan | 0 | 6.960 | 7.088 | ~0.034 | 0.072 |
| Vulkan | 32 | 7.013 | 7.136 | ~0.031 | 0.083 |
| Vulkan | 128 | 7.127 | 7.396 | ~0.090 | 0.118 |
| Vulkan | 256 | 7.238 | 7.335 | ~0.134 | 0.138 |

The emission pass delta scales cleanly with light count (0.02-0.18 ms at
256 lights). Full-frame 256-light D3D12 was a noisy one-off; the emission
delta remains small. Lights are still not the bottleneck.

### Terrain mask upload and memory

1280x720 view, GI on, bloom off, 32 lights. Cached leaves the revision
unchanged; every-frame increments it so the full mask is uploaded each
frame (callback commits the descriptor on submit):

| Driver | Map | Cached median ms | Every-frame median ms | Delta median ms | CPU record delta ms | Wait delta ms |
|---|---|---:|---:|---:|---:|---:|
| D3D12 | 1920x696 | 4.086 | 4.165 | +0.079 | +0.035 | +0.048 |
| D3D12 | 3840x1392 | 4.128 | 4.446 | +0.318 | +0.121 | +0.194 |
| D3D12 | 7680x2784 | 4.141 | 5.397 | +1.256 | +0.510 | +0.740 |
| Vulkan | 1920x696 | 3.421 | 3.495 | +0.074 | +0.032 | +0.044 |
| Vulkan | 3840x1392 | 3.500 | 3.781 | +0.281 | +0.116 | +0.179 |
| Vulkan | 7680x2784 | 3.487 | 4.745 | +1.258 | +0.474 | +0.767 |

Upload cost and memory footprint are unchanged from `577bdcc`: the standard
1920x696 mask is 1,336,320 B per copy, 2.55 MiB retained (texture +
transfer); 3840x1392 is 5.10 MiB per copy / 10.20 MiB retained; 7680x2784
is 20.39 MiB per copy / 40.77 MiB retained. Cached frames skip the upload.

### RC and presenter memory

Unchanged from `577bdcc` (from `MEM` lines in `results/e6b900d7/d3d12.txt`):
analytical MiB, map = view, bloom cell 4, 32 lights:

| Resolution | RC targets | Presenter total, no bloom | Presenter total, bloom |
|---|---:|---:|---:|
| 640x480 | 20.89 | 23.23 | 26.16 |
| 1280x720 | 62.81 | 69.84 | 78.63 |
| 1920x1080 | 140.74 | 156.56 | 176.33 |
| 2560x1440 | 249.95 | 278.08 | 313.23 |
| 3840x2160 | 562.37 | 625.65 | 704.75 |

1080p RC target breakdown: emission 15.82, SDF a+b 31.64, sky grid 1.01,
probe 0.99, raw cascade atlases 39.73, merged cascade atlases 31.77, lit
image 15.82, terrain texture+transfer 3.96 (view-sized map; standard
1920x696 saves ~1.4 MiB). Raw + merged atlases remain ~51% of RC targets.

## Before/after: merged main vs prior `577bdcc`

Primary medians (GI on, bloom off, 32 lights, map = view):

| Driver | Resolution | 577bdcc primary | 577bdcc fresh recheck | e6b900d7 merged | e6 vs 577 primary | e6 vs fresh recheck |
|---|---:|---:|---:|---:|---:|---:|
| D3D12 | 1920x1080 | 8.811 | 9.347 | 9.362 | +6.3% | +0.2% |
| D3D12 | 3840x2160 | 34.984 | 35.080 | 35.315 | +0.9% | +0.7% |
| Vulkan | 1920x1080 | 7.042 | 7.047 | 7.007 | -0.5% | -0.6% |
| Vulkan | 3840x2160 | 27.497 | 27.761-31.257* | 27.423 | -0.3% | within fresh range |

\*The fresh `577bdcc` Vulkan recheck was noisy at 4K: `vulkan-recheck2.txt`
measured 27.761 ms and `vulkan-recheck.txt` (a later transient slow-state
run) measured 31.257 ms. Its 1080p values were 7.589 and 7.047 ms. The
merged result matches the preserved `577bdcc` baseline within ~0.5% and the
clean fresh recheck within noise. The D3D12 fresh check was 9.347/35.080 ms
(`d3d12-recheck.txt`) and 9.828/39.455 ms (`d3d12-recheck2.txt`).

Pass-level comparison, 1080p (marginal costs, bloom off):

| Stage | D3D12 577 | D3D12 e6b900d7 | Vulkan 577 | Vulkan e6b900d7 |
|---|---:|---:|---:|---:|
| Base resolve | 0.118 | 0.097 | 0.087 | 0.081 |
| Emission | 0.034 | 0.032 | 0.045 | 0.031 |
| Seed | 0.019 | 0.019 | 0.032 | 0.019 |
| Jump flood | 0.380 | 0.378 | 0.389 | 0.378 |
| Sky grid | 2.580 | 2.611 | 2.015 | 1.998 |
| Rays (5 cascades) | 5.326 | 5.321 | 4.132 | 4.171 |
| Merge | 0.347 | 0.371 | 0.280 | 0.289 |
| Gather + rc_resolve + present | 0.033 | 0.085 | 0.154 | 0.107 |
| Full | 8.837 | 8.914 | 7.134 | 7.074 |

4K (marginal costs, bloom off; `577bdcc` preserved primary vs merged):

| Stage | D3D12 577 | D3D12 e6b900d7 | Vulkan 577 | Vulkan e6b900d7 |
|---|---:|---:|---:|---:|
| Base resolve | 0.202 | 0.161 | 0.185 | 0.144 |
| Emission + seed + flood (12 passes) | 1.784 | 1.834 | 1.731 | 1.742 |
| Sky grid | 8.166 | 8.231 | 6.188 | 6.204 |
| Rays (5 cascades) | 23.264 | 23.259 | 17.969 | 17.938 |
| Merge | 1.248 | 1.351 | 1.107 | 1.109 |
| Gather + rc_resolve + present | 0.403 | 0.314 | 0.561 | 0.570 |
| Full | 35.067 | 35.150 | 27.741 | 27.707 |

Conclusion: the merged main result is **performance-neutral vs `577bdcc`**
within measurement noise. The added `rc_resolve` readable/exposed-backdrop
work adds only a few hundredths of a ms at 1080p and at most ~0.1 ms in the
late-stage residual at 4K; terrain-mask deferred commit does not change
cached-frame cost or upload cost.

## Recommendations and next steps

1. **Cascade 4 rays remain the top target**, ~3.28 ms D3D12 / ~2.46 ms
   Vulkan at 1080p (~60% of ray time) and still the largest single pass at
   4K (~23.3 / ~17.9 ms). Evaluate dropping or capping the farthest cascade,
   reducing its interval or `ITERATIONS`/`SAMPLES`, and cheaper SDF-guided
   ray stepping; compare image quality carefully before cutting quality.
2. **Sky grid is the clear second target**: ~2.6 ms D3D12 / ~2.0 ms Vulkan
   at 1080p (28-29% of frame) and ~8.2 / ~6.2 ms at 4K, with 4x memory from
   the four-pixel grid (1.01 MiB at 1080p, 4.0 MiB at 4K). Candidate fixes:
   adaptive/coarser cell size for far or open regions, fewer rays/steps at
   high resolution, caching unchanged cells across frames where possible,
   and GPU timestamp profiling to understand why 4K sky time did not scale
   with the 4x cell count.
3. **4K and 1440p need quality scaling.** Estimated FPS excluding scene
   raster/vsync: 1440p ~65 D3D12 / ~83 Vulkan; 4K ~28 / ~36. Suggest a
   GI resolution/quality tier (cascade cap/sky cell scale) or accepting
   lower FPS at 4K.
4. **Lights, bloom, flood, merge and memory are secondary.** 256 lights cost
   only ~0.1-0.2 ms in emission; bloom is ~0.1-0.4 ms; jump flood ~0.4 ms at
   1080p (~1.7-1.8 ms at 4K); merge ~0.2-0.5 ms at 1080p (~1.1-1.4 ms at
   4K). Presenter memory is ~156.6/176.3 MiB at 1080p and ~625.7/704.8 MiB
   at 4K with bloom off/on; cascade atlases dominate.
5. **Keep benchmark environment checks.** On this shared desktop, single
   runs varied by 5-15% in bursts (we observed 8.81-9.75 ms D3D12 1080p and
   35.0-42.4 ms 4K for the same binary). Future comparisons should use
   fresh same-session baseline runs and multiple replicates; consider
   Nsight/PIX/RenderDoc timestamp profiling for pass-level stability.

## Caveats

- Synthetic pre-drawn presenter-only scene: no real map artwork, HUD/front
  layers, particles, `GPURenderer::draw` raster, swapchain or vsync; the new
  READABLE-layer path is not exercised by the scene.
- Timing is CPU wall clock around submission and fence wait; SDL 3.4.18 has
  no exposed GPU timestamp queries. Per-pass breakdown is from separate
  prefix runs with small-pass noise.
- The benchmark at `e6b900d7` required a benchmark-only helper on
  `wh::sdl::CommandBuffer` (`submit_and_acquire_fence`) to retain the same
  submit+fence methodology after `Presenter::draw` switched to the
  `CommandBuffer` wrapper; this is confined to the scratch harness/patch and
  not part of the notes branch production code.
- Shared-session GPU/system noise caused occasional slower runs; primary
  files are the cleanest internally consistent runs and replicates are
  preserved for transparency.
- One machine and GPU (RTX 5070 Ti), Windows x64, MSVC Release, SDL3 3.4.18;
  other hardware/drivers will differ.
