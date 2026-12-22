# Radiance Cascades benchmark harness

These files are the reusable benchmark harness used for the numbers in
[../README.md](../README.md) and [../ce699e25.md](../ce699e25.md). They are
benchmark-only and are **not** part of the production build or test suite in
this repository; keep any use in a throwaway/isolated worktree.

## Files

- `benchmark_rc.cc`: a hidden Catch2 test (`[.rcbench]`, test name
  `radiance cascades benchmark`) that builds synthetic match-like scenes,
  drives `wh::gpu::Presenter` with GI on/off, bloom on/off, several
  resolutions, light counts and terrain maps, and prints raw `RUN`, `MEM`
  and `DONE` lines. It measures CPU wall time around
  `SDL_AcquireGPUCommandBuffer`, `Presenter::draw`,
  `SDL_SubmitGPUCommandBufferAndAcquireFence` and `SDL_WaitForGPUFences`.
  This source is updated for `577bdcc`: `RC_SKY_CELL = 4`, sky grid target
  padding of four extra columns/rows (matching the Catmull-Rom sky grid),
  and a `commit=577bdcc...` header in the output.
- `presenter-bench-hooks.patch`: temporary instrumentation against
  `code/app/gpu/src/presenter.cc` at commit
  `577bdccbf89600d352ad4beae5fccac98634624c`. It adds three globals
  (`benchmark_stop_stage`, `benchmark_rays_limit`, `benchmark_merge_limit`)
  and early returns after selected stages so prefix timing runs can stop
  after base resolve, emission, seed, flood, sky, rays, merge, gather,
  rc resolve, bloom, or before/after present.
- `presenter-bench-hooks-ce699e25.patch`: preserved hook patch against the
  earlier benchmarked commit `ce699e25c9d14cd50dcc2289cef896e16d5db787`.
  To reproduce the archived `ce699e25` numbers with this repo's git history,
  retrieve the original harness copy from commit `b4cab45` with
  `git show b4cab45:docs/benchmarks/radiance-cascades/harness/benchmark_rc.cc`,
  or edit the updated `benchmark_rc.cc` back to `RC_SKY_CELL = 8`, sky
  padding `+ 2`, and the `ce699e25` commit string (timing itself is
  unaffected; only the `MEM` formula and header differ).

## Reproducing the refresh (`577bdcc`)

Create an isolated worktree at the benchmarked commit (do not apply this to
a shared/production worktree):

```bat
git worktree add --detach C:\Users\piotr\AppData\Local\Temp\opencode\rc-perf-577bdcc 577bdccbf89600d352ad4beae5fccac98634624c
```

Then, from the `radiance-cascades/harness/` folder of this notes worktree:

1. Copy `benchmark_rc.cc` into
   `<isolated>\tests\app\gpu\benchmark_rc.cc`.
2. Copy `presenter-bench-hooks.patch` into the isolated worktree root and
   apply it there: `git apply presenter-bench-hooks.patch` (paths in the
   patch are relative to the repository root).
3. Add `benchmark_rc.cc` to the `add_executable(wh-app-gpu-tests ...)`
   source list in `tests\app\gpu\CMakeLists.txt` in the isolated worktree.
4. Configure and build one target:
   - from an x64 VS developer prompt: `cmake --preset msvc`
   - `cmake --build --preset msvc-release --target wh-app-gpu-tests`
5. Run the benchmark (from a folder for the output files):
   - D3D12/default:
     `set RC_BENCH_OUT=...\results_d3d12.txt`
     `...\wh-app-gpu-tests.exe "radiance cascades benchmark"`
   - Vulkan:
     `set RC_BENCH_DRIVER=vulkan`
     `set RC_BENCH_OUT=...\results_vulkan.txt`
     `...\wh-app-gpu-tests.exe "radiance cascades benchmark"`

`RC_BENCH_DRIVER` is optional; when unset SDL picks its default driver.
`RC_BENCH_OUT` defaults to `rc_bench_results.txt` in the current directory.

For comparability when refreshing numbers later, also re-run the previous
commit's already-built benchmark under the same current conditions
(`results/ce699e25/*-recheck.txt` in this tree). GPU/session state moved by
10-15% between the original `ce699e25` runs and the `577bdcc` refresh, so
same-session pairs are the reliable before/after comparison.

The benchmark takes roughly 15-20 seconds per driver on an RTX 5070 Ti when
the GPU is otherwise idle. Check that `nvidia-smi` shows no other load, and
expect occasional slower runs if unrelated desktop/GPU work is active.

## Output format

Each `RUN` line has key=value fields:

- `name`: `matrix`, `lights`, `light_stage`, `stage`, `stage4k`,
  `rays_limit_N`, `merge_limit_N`, `upload_cached`,
  `upload_every_frame`.
- `driver`, `res`, `gi`, `bloom`, `lights`, `light_radius`, `map`, `stop`,
  `frames`.
- Timing: `median_ms`, `p95_ms`, `mean_ms`, `min_ms`, `max_ms`, `fps`,
  `record_ms` (acquire + `Presenter::draw`), `wait_ms`
  (submit + fence wait), `record_frac`.
- Batched queue: `batch_ms`, `batch_fps`, `batch_record_ms`. For cheap
  (GI-off) frames this is dominated by driver submission overhead rather
  than GPU time; use `median_ms` from the fence-waited run as primary.

`MEM` lines report analytical texture memory from the same formulas as
`report_memory()` in `benchmark_rc.cc`.

## Caveats

- `presenter-bench-hooks.patch` is pinned to `577bdcc`;
  `presenter-bench-hooks-ce699e25.patch` is pinned to `ce699e25`. Later
  changes to `presenter.cc` will likely require regenerating the hooks.
- `benchmark_rc.cc` uses test-support headers (`<support/gpu_support.hh>`)
  and the same `wh-app-gpu` test target, so it needs the app/gpu test build
  dependencies (SDL3, Catch2) that the normal GPU tests use.
- Removing the harness is just reverting the patch and deleting the test
  source and the CMake line; nothing else in production depends on it.
