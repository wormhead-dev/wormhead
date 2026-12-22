# Radiance Cascades performance

Measurements of the GPU radiance cascades global illumination path in
`Presenter::draw`, taken on the commit below before the RC setting was wired
into the app's `WorldPicture::draw`.

- Commit benchmarked: `ce699e25c9d14cd50dcc2289cef896e16d5db787` (`feat/rc-setting` head at the time).
- Raw evidence:
  - [results/d3d12.txt](results/d3d12.txt) (primary D3D12 run)
  - [results/vulkan.txt](results/vulkan.txt) (primary Vulkan run)
  - [results/d3d12-replicate.txt](results/d3d12-replicate.txt) (second D3D12 run for run-to-run variance)
- Harness source and patch: [harness/](harness/README.md).

## Environment

- Windows x64, MSVC 14.52.37025 (Visual Studio 18 Community), Release build,
  SDL3 3.4.18, Ninja/CMake, ccache.
- Adapters present: NVIDIA GeForce RTX 5070 Ti (driver 32.0.16.2140) and
  AMD Radeon iGPU. SDL's default driver on this machine is `direct3d12`;
  `vulkan` was also measured explicitly. Sampling `nvidia-smi` during the
  run showed the RTX 5070 Ti at 98-99% GPU utilization, about 6.7 GiB used
  and 2910 MHz, so the discrete NVIDIA GPU was active.
- No display output: the presenter draws into an offscreen
  `R8G8B8A8_UNORM` target, with no swapchain and no vsync.

## Methodology

- **Timing is CPU wall clock around real GPU work**, not GPU timestamp
  queries. SDL 3.4.18's GPU API exposes fences but no timestamp query API.
  Each frame:
  1. `SDL_AcquireGPUCommandBuffer`, then `Presenter::draw` (includes the
     base resolve, RC passes, bloom and present-image pass). This is
     `record_ms`.
  2. `SDL_SubmitGPUCommandBufferAndAcquireFence`, then
     `SDL_WaitForGPUFences`. The frame's reported time is the sum from
     before acquire to after the fence, so the GPU has completed all
     submitted work.
- A batched throughput mode submits several frames back to back and waits
  only on the last fence. For GPU-bound frames (GI on) it matches the
  per-frame fence latency within about 1-3% (for example, 1080p GI on,
  bloom off: 8.09 ms batched vs 8.44 ms fence-waited on D3D12; 5.91 ms vs
  6.00 ms on Vulkan). For cheap frames (GI off) batched time is dominated
  by SDL/driver command-buffer submission and queue throttling, not GPU
  time, so the fence-waited median is reported as the primary number.
- **Synthetic match-like 2D scene**, drawn once into a `GPURenderer` before
  timing: full-screen background, land ground with hills, three ledges, a
  pillar and an overhang, plus eight object blocks. The same geometry feeds
  the terrain mask. The benchmark times the presenter and its post chain
  only; `GPURenderer::draw` scene raster is excluded. Particles, HUD/front
  layers and real map art are not included.
- **Lights:** 32 warm/varied lights spread across the view by default;
  radius scales as `height / 6` (80 px at 640x480, 120 at 1280x720, 180 at
  1920x1080, 240 at 2560x1440, 360 at 3840x2160), colour channels varied,
  strength 256. The light-count test at 1920x1080 uses 0, 32, 128 and 256
  lights at radius 180.
- **Pass breakdown** uses stop points added temporarily to
  `Presenter::draw` (see [harness](harness/README.md)): separate runs stop
  after each stage and medians are differenced. Large passes (rays, sky,
  jump flood) are stable; small late passes (merge, gather, resolve,
  present) sit within roughly +/-0.2-0.5 ms of run-to-run noise at 1080p.
  Per-cascade ray costs use cumulative limits on the ray loop.
- **Terrain mask upload** is measured at a fixed 1280x720 view with map
  sizes 1920x696 (standard), 3840x1392 and 7680x2784, comparing a cached
  revision against incrementing the revision every frame so the full mask
  is mapped, copied and uploaded each frame.
- **Memory numbers** are calculated from the presenter's texture sizes and
  formats and the map size, not queried from the driver. They exclude
  `GPURenderer` planes and the screen target (roughly 4 bytes/pixel each)
  and driver allocation padding.
- Run-to-run variation on D3D12 is about +/-5-8%; the replicate file shows
  e.g. 1080p GI on at 7.839 ms vs 8.443 ms and 4K GI on at 37.330 ms vs
  38.024 ms. Vulkan was stable to about +/-1-2%.

## GI off/on and bloom across resolutions

Per-frame fence-waited median / p95 in ms, FPS from median, 32 lights,
map = view. D3D12:

| Resolution | GI | Bloom | Median ms | p95 ms | FPS |
|---|---:|---:|---:|---:|---:|
| 640x480 | off | off | 0.077 | 0.123 | 12,987 |
| 640x480 | off | on | 0.123 | 0.323 | 8,117 |
| 640x480 | on | off | 2.341 | 2.601 | 427 |
| 640x480 | on | on | 2.394 | 2.824 | 418 |
| 1280x720 | off | off | 0.090 | 0.112 | 11,074 |
| 1280x720 | off | on | 0.161 | 0.385 | 6,219 |
| 1280x720 | on | off | 4.250 | 5.061 | 235 |
| 1280x720 | on | on | 4.311 | 4.755 | 232 |
| 1920x1080 | off | off | 0.145 | 0.455 | 6,901 |
| 1920x1080 | off | on | 0.209 | 0.540 | 4,794 |
| 1920x1080 | on | off | 8.443 | 9.349 | 118 |
| 1920x1080 | on | on | 7.939 | 9.383 | 126 |
| 2560x1440 | off | off | 0.185 | 0.368 | 5,405 |
| 2560x1440 | off | on | 0.307 | 0.439 | 3,252 |
| 2560x1440 | on | off | 14.630 | 16.101 | 68 |
| 2560x1440 | on | on | 14.579 | 16.219 | 69 |
| 3840x2160 | off | off | 0.300 | 0.395 | 3,338 |
| 3840x2160 | off | on | 0.591 | 0.915 | 1,692 |
| 3840x2160 | on | off | 38.024 | 42.531 | 26 |
| 3840x2160 | on | on | 38.908 | 40.342 | 26 |

Vulkan:

| Resolution | GI | Bloom | Median ms | p95 ms | FPS |
|---|---:|---:|---:|---:|---:|
| 640x480 | off | off | 0.068 | 0.095 | 14,771 |
| 640x480 | off | on | 0.096 | 0.195 | 10,373 |
| 640x480 | on | off | 1.656 | 2.058 | 604 |
| 640x480 | on | on | 1.671 | 2.123 | 599 |
| 1280x720 | off | off | 0.087 | 0.112 | 11,455 |
| 1280x720 | off | on | 0.137 | 0.172 | 7,305 |
| 1280x720 | on | off | 2.985 | 3.735 | 335 |
| 1280x720 | on | on | 3.078 | 3.819 | 325 |
| 1920x1080 | off | off | 0.104 | 0.139 | 9,597 |
| 1920x1080 | off | on | 0.203 | 0.509 | 4,929 |
| 1920x1080 | on | off | 6.000 | 6.646 | 167 |
| 1920x1080 | on | on | 6.067 | 6.575 | 165 |
| 2560x1440 | off | off | 0.145 | 0.171 | 6,887 |
| 2560x1440 | off | on | 0.302 | 0.447 | 3,312 |
| 2560x1440 | on | off | 11.951 | 12.996 | 84 |
| 2560x1440 | on | on | 12.149 | 13.061 | 82 |
| 3840x2160 | off | off | 0.246 | 0.632 | 4,070 |
| 3840x2160 | off | on | 0.568 | 0.909 | 1,762 |
| 3840x2160 | on | off | 28.569 | 29.247 | 35 |
| 3840x2160 | on | on | 29.118 | 30.572 | 34 |

Observations:

- GI off is only the base resolve and present path: 0.07-0.6 ms across all
  resolutions, effectively negligible against GI.
- GI on is dominated by the RC chain: D3D12 about 2.34 / 4.25 / 8.4 /
  14.6 / 38.0 ms at 640x480 / 1280x720 / 1920x1080 / 2560x1440 / 4K;
  Vulkan about 1.66 / 2.99 / 6.0 / 12.0 / 28.6 ms. Vulkan is roughly 24-30%
  faster than D3D12 on this workload.
- CPU recording (`record_ms`) is tiny on GI-on frames (0.05-0.18 ms, under
  2% of frame time); nearly all time is GPU execution and fence wait.
- Bloom adds roughly 0.05-0.12 ms at 1080p and about 0.3 ms at 4K (clear in
  the GI-off rows: 1080p 0.145 -> 0.209 ms D3D12, 4K 0.300 -> 0.591 ms).
  On GI-on frames it is largely inside run-to-run noise.
- Estimated FPS (from median, excluding scene raster, vsync and the
  compositor): 1080p is comfortably above 60 FPS on both drivers; 1440p is
  borderline on D3D12 (68 FPS) and comfortable on Vulkan (84 FPS); 4K is
  below 60 FPS on both (26 D3D12, 35 Vulkan).

## Light-count scaling

1920x1080, GI on, bloom off, light radius 180. `Emission pass` is the
difference between stopping after emission and stopping before it (shown
only for context; the full frame is dominated by rays and sky).

| Driver | Lights | Full median ms | Full p95 ms | Emission pass ms | CPU record ms |
|---|---:|---:|---:|---:|---:|
| D3D12 | 0 | 8.058 | 9.358 | ~0.004 | 0.057 |
| D3D12 | 32 | 7.977 | 9.316 | ~0.051 | 0.071 |
| D3D12 | 128 | 8.262 | 9.127 | ~0.101 | 0.072 |
| D3D12 | 256 | 8.112 | 9.285 | ~0.183 | 0.079 |
| Vulkan | 0 | 6.050 | 6.497 | ~0.002 | 0.073 |
| Vulkan | 32 | 6.058 | 6.621 | ~0.028 | 0.083 |
| Vulkan | 128 | 6.087 | 6.819 | ~0.088 | 0.091 |
| Vulkan | 256 | 6.193 | 7.026 | ~0.166 | 0.137 |

Light count and light-buffer upload are not a bottleneck: 256 overlapping
lights add about 0.2 ms (D3D12) or 0.14 ms (Vulkan) for the emission pass,
plus about 0.02-0.06 ms of CPU light-buffer construction. The cascade
passes themselves do not scale with light count here.

## Pass breakdown

1920x1080, 32 lights, bloom off. Cumulative medians from separate stop
runs; marginal costs are differences. Small passes after rays are within
about +/-0.2-0.5 ms noise.

D3D12 (GI on):

| Stage | Cumulative median ms | Marginal cost |
|---|---:|---:|
| Base resolve (`image_`) | 0.084 | 0.084 |
| + emission | 0.136 | ~0.052 |
| + seed | 0.142 | ~0.006 |
| + jump flood (11 passes, 1024 to 1 px) | 0.545 | ~0.403 |
| + sky grid | 2.006 | ~1.461 |
| + rays (5 cascades) | 7.711 | ~5.705 |
| + merge (4 cascades) | 7.897 | ~0.186 (noisy, ~0.2-0.4) |
| + gather, rc_resolve, bloom, present | 8.243 full | ~0.346 combined |

Vulkan (GI on):

| Stage | Cumulative median ms | Marginal cost |
|---|---:|---:|
| Base resolve | 0.087 | 0.087 |
| + emission | 0.108 | ~0.021 |
| + seed | 0.134 | ~0.026 |
| + jump flood (11 passes) | 0.540 | ~0.406 |
| + sky grid | 1.631 | ~1.091 |
| + rays (5 cascades) | 5.559 | ~3.928 |
| + merge (4 cascades) | 5.905 | ~0.346 |
| + gather, rc_resolve, bloom, present | 5.894-6.00 full | within noise; roughly 0.2 or less combined |

At 1080p, rays are about 68% (D3D12) or 66% (Vulkan) of the complete GI-on
frame, sky about 18%, jump flood about 5%, merge about 2-6%, and every
other stage including base resolve and bloom is small.

4K breakdown (10-frame medians):

| Stage | D3D12 ms | Vulkan ms |
|---|---:|---:|
| Base resolve | 0.170 | 0.170 |
| + emission, seed and jump flood (12 flood passes) | 1.985 (flood ~1.8) | 2.104 (flood ~1.9) |
| + sky grid | 11.436 (sky ~9.45) | 9.041 (sky ~6.94) |
| + rays | 36.468 (rays ~25.0) | 26.884 (rays ~17.8) |
| + merge | 37.672 (merge ~1.2) | 27.778 (merge ~0.9) |
| + gather, resolve and present | 37.531 full | 27.597 full |

At 4K, rays are roughly 66% of frame time on D3D12 (~25 ms of ~38 ms),
sky about 25%, jump flood about 5%, merge about 3%. Sky grows slightly
faster than pixel count from 1080p to 4K (about 6x for 4x pixels on
D3D12, 6.4x on Vulkan), while rays scale close to linearly.

### Per-cascade ray cost

Cumulative time after each ray cascade is added at 1080p (32 lights, no
bloom), starting before rays and adding cascades 0 through 4:

| Driver | Before rays | + c0 | + c1 | + c2 | + c3 | + c4 |
|---|---:|---:|---:|---:|---:|---:|
| D3D12 cumulative ms | 1.951 | 2.129 | 2.308 | 2.778 | 4.136 | 7.671 |
| D3D12 increment ms | - | ~0.18 | ~0.18 | ~0.47 | ~1.36 | ~3.54 |
| Vulkan cumulative ms | 1.649 | 1.661 | 1.898 | 2.232 | 3.196 | 6.201 |
| Vulkan increment ms | - | ~0.01-0.14* | ~0.24 | ~0.33 | ~0.96 | ~3.01 |

\*The first cascade's cost is at the edge of noise; the separate stage
run measured about 3.9 ms for all rays on Vulkan.

**Cascade 4** (interval 340-1364 px) is the single hottest pass: its
rough ~3.5 ms D3D12 / ~3.0 ms Vulkan is 60-65% of all ray time and
roughly 45-48% of the complete GI-on frame at 1080p. Higher cascades do
the same number of atlas entries but longer intervals exercise far more
of the 12-step ray loop and DDA caster checks per entry.

## Terrain mask upload and memory

Fixed 1280x720 view, GI on, bloom off, 32 lights. "Cached" leaves the
revision unchanged (no upload); "every frame" increments it so the full
map mask is mapped, copied and uploaded every frame.

| Driver | Map | Cached median ms | Every-frame median ms | Delta median ms | CPU record delta ms | Wait delta ms |
|---|---|---:|---:|---:|---:|---:|
| D3D12 | 1920x696 | 4.112 | 4.153 | +0.041 | +0.040 | +0.018 |
| D3D12 | 3840x1392 | 4.142 | 4.342 | +0.200 | +0.128 | +0.040 |
| D3D12 | 7680x2784 | 4.126 | 5.568 | +1.442 | +0.529 | +0.869 |
| Vulkan | 1920x696 | 3.071 | 3.309 | +0.238 | +0.039 | +0.193 |
| Vulkan | 3840x1392 | 3.186 | 3.428 | +0.242 | +0.124 | +0.110 |
| Vulkan | 7680x2784 | 3.164 | 4.601 | +1.437 | +0.542 | +0.908 |

The small-map deltas are within about +/-0.1-0.2 ms run-to-run noise, but
the CPU staging delta cleanly scales with size (about 0.04 ms for
1920x696, 0.12-0.13 ms for 2x area, 0.53-0.54 ms for 4x area). When the
revision is unchanged the upload is skipped entirely.

Terrain mask retained memory (R8_UINT texture plus upload transfer
buffer, both kept at full map size):

| Map | Bytes per copy (texture or transfer) | Retained texture + transfer |
|---|---:|---:|
| 1920x696 | 1,336,320 B (1.27 MiB) | 2.55 MiB |
| 3840x1392 | 5,346,048 B (5.10 MiB) | 10.20 MiB |
| 7680x2784 | 21,381,120 B (20.39 MiB) | 40.77 MiB |

The standard 1920x696 mask is about 2.5 MiB retained and costs about
0.04-0.24 ms on a changed frame; a 4x area map costs about 1.4 ms per
changed frame and about 41 MiB retained.

## RC and presenter memory

Calculated MiB, map = view, bloom cell 4, 32 lights, from the `MEM` lines
in the raw logs. `Presenter total` includes the RC targets, `image_`, the
bloomed image and bloom grids, and terrain texture plus transfer buffer.

| Resolution | RC targets | Presenter total, no bloom | Presenter total, bloom |
|---|---:|---:|---:|
| 640x480 | 20.77 | 23.11 | 26.04 |
| 1280x720 | 62.47 | 69.50 | 78.29 |
| 1920x1080 | 139.98 | 155.80 | 175.57 |
| 2560x1440 | 248.61 | 276.74 | 311.89 |
| 3840x2160 | 559.37 | 622.65 | 701.75 |

RC target breakdown at 1920x1080 (MiB): emission 15.82, SDF a+b 31.64,
sky grid 0.25, probe 0.99, raw cascade atlases 39.73, merged cascade
atlases 31.77, lit image 15.82, terrain texture+transfer 3.96 (view-sized
map; a standard 1920x696 map reduces the presenter total by about
1.4 MiB, to roughly 154.4 without bloom and 174.2 with bloom).

Raw + merged cascade atlases are about 51% of RC target memory at every
resolution. Each raw/merged atlas texture is 1024 px wide; at 4K its
height is about 4050, so the nine cascade textures total about 285 MiB of
the 559 MiB RC footprint. Add roughly 4 bytes/pixel for `GPURenderer`
targets and another 4 bytes/pixel for the screen target if counting the
whole path.

## Recommendations and next steps

1. **Attack cascade 4 rays first.** It is roughly 3.5 ms at 1080p and
   25 ms at 4K on D3D12 (over 60% of ray time). Worth testing:
   - drop to four cascades (cap the farthest interval) or reduce the
     farthest cascade's interval/spacing; compare image quality against
     the current five;
   - reduce `ITERATIONS`/`SAMPLES` adaptively by cascade, or tighten step
     bounds for the longest intervals;
   - optimize `rc_rays.hlsl` hot path (`crosses_caster` DDA,
     `segment_in_picture`, repeated `casts` fetches), or replace per-step
     DDA with a cheaper SDF-guided traversal that still checks casters;
   - consider whether the sky/emission field can be sampled at lower
     resolution for the far cascades.
2. **Reduce the sky grid pass.** It is about 1.5 ms at 1080p and about
   9.5 ms D3D12 / 6.9 ms Vulkan at 4K. `rc_sky.hlsl` casts 16 upward rays
   over up to 64 steps per 8-px cell. Options: reduce ray count or step
   budget at high resolutions, coarsen cells (for example 16 px) at 4K,
   cache sky cells across frames when the terrain revision is unchanged
   and the view is static or cells are outside the updated region, or
   optimize `segment_blocks`/terrain sampling.
3. **Jump flood is cheap at 1080p (~0.4 ms) but reaches ~1.8-1.9 ms at
   4K** because it runs 12 full-resolution RGBA16F ping-pong passes. Not
   the first target, but a half-resolution SDF or fewer initial passes
   would recover a few ms at 4K.
4. **Keep terrain uploads incremental on large maps.** Standard
   1920x696 uploads are cheap and cached correctly; 7680x2784 costs about
   1.4 ms per changed frame plus about 41 MiB retained for texture and
   transfer buffer. If large custom maps change often (explosions editing
   terrain), consider tiled/partial mask uploads and/or a smaller staging
   strategy.
5. **Quality/resolution scaling is the practical 4K lever.** 1080p and
   1440p are fine on this GPU (1080p ~118-167 FPS; 1440p ~68 D3D12 /
   ~84 Vulkan), while 4K is ~26 FPS D3D12 / ~35 FPS Vulkan before scene
   raster and vsync. If full-quality 4K GI is required, the cascade-4 and
   sky changes above are needed; otherwise a resolution/quality cap for
   GI is the simplest guard.
6. **Do not optimize lights, bloom or merge first.** Lights up to 256 cost
   only fractions of a millisecond, bloom is ~0.1-0.3 ms, and merge is
   ~0.2-0.4 ms at 1080p. Vulkan is consistently ~25% faster than D3D12
   here and is worth considering if the app can choose it, though the
   default path on Windows was D3D12 during these runs.

## Caveats

- The scene is synthetic and presenter-only: no real map art, HUD/front
  layers, particles, `GPURenderer::draw` raster cost, swapchain, or vsync.
  The measurements isolate the presenter/RC/post chain.
- Timing is CPU wall clock around submission and fence wait because SDL
  3.4.18 has no GPU timestamp queries exposed. Per-pass numbers come from
  separate prefix runs, so small passes carry noise and are approximate.
- The base commit `ce699e25` has `Presenter` support for global
  illumination, but `WorldPicture::draw` constructs `FrameEffects` without
  setting `global_illumination`; the app does not yet turn the RC path on.
  This benchmark calls `Presenter::draw` directly with
  `global_illumination = true` and made no production changes.
- Memory figures are analytical from texture formats and sizes, not
  driver-reported allocations.
- These numbers are from one machine and one GPU (RTX 5070 Ti); other GPUs
  and drivers will differ.
