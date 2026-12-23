# Radiance Cascades benchmark harness

These files are the reusable benchmark harness used for the numbers in
[../README.md](../README.md) (`e6b900d7`), [../577bdcc.md](../577bdcc.md)
and [../ce699e25.md](../ce699e25.md). They are benchmark-only and are
**not** part of the production build or test suite in this repository; keep
any use in a throwaway/isolated worktree.

## Files

- `benchmark_rc.cc`: hidden Catch2 test (`[.rcbench]`, test name
  `radiance cascades benchmark`) that builds synthetic match-like scenes,
  drives `wh::gpu::Presenter` with GI on/off, bloom on/off, several
  resolutions, light counts and terrain maps, and prints raw `RUN`, `MEM`
  and `DONE` lines. This copy targets merged main `e6b900d7`: it calls
  `Presenter::draw` with the production `wh::sdl::CommandBuffer` wrapper,
  uses `RC_SKY_CELL = 4` and four-cell sky-target padding, and records
  commit `e6b900d7...` in the output header.
  - The `577bdcc` harness source is recoverable from commit `ef0a48b`
    (`git show ef0a48b:docs/benchmarks/radiance-cascades/harness/benchmark_rc.cc`);
    the `ce699e25` source from commit `b4cab45`.
- `presenter-bench-hooks-e6b900d7.patch`: temporary `Presenter::draw`
  stop-stage/cascade-limit instrumentation against
  `code/app/gpu/src/presenter.cc` at `e6b900d7`. It adds
  `benchmark_stop_stage`, `benchmark_rays_limit` and
  `benchmark_merge_limit` and early returns after selected stages.
- `command-buffer-bench-fence.patch`: benchmark-only
  `wh::sdl::CommandBuffer::submit_and_acquire_fence()` added to
  `code/app/sdl/include/wh/sdl/gpu/frame.hh` and `src/gpu/frame.cc` at
  `e6b900d7`. It submits with a fence and runs `after_submit` callbacks
  (needed for the deferred terrain-mask descriptor commit) while preserving
  the submit+fence-wait timing methodology.
- `presenter-bench-hooks-577bdcc.patch` and
  `presenter-bench-hooks-ce699e25.patch`: preserved hook patches for the
  earlier commits (those versions use raw `SDL_GPUCommandBuffer*` directly,
  not the `CommandBuffer` wrapper).

## Reproducing the refresh (`e6b900d7`)

Create an isolated worktree at the benchmarked commit (do not apply this to
a shared/production worktree):

```bat
git worktree add --detach C:\Users\piotr\AppData\Local\Temp\opencode\rc-perf-e6b900d7 e6b900d7bf2ef701b3bb497555889d1a651817f0
```

From the `radiance-cascades/harness/` folder of this notes worktree:

1. Copy `benchmark_rc.cc` into
   `<isolated>\tests\app\gpu\benchmark_rc.cc`.
2. Copy `presenter-bench-hooks-e6b900d7.patch` and
   `command-buffer-bench-fence.patch` into the isolated worktree root and
   apply them there:
   `git apply presenter-bench-hooks-e6b900d7.patch`
   `git apply command-buffer-bench-fence.patch`
3. Add `benchmark_rc.cc` to `add_executable(wh-app-gpu-tests ...)` in
   `tests\app\gpu\CMakeLists.txt`.
4. Configure and build one target:
   - from an x64 VS developer prompt: `cmake --preset msvc`
   - `cmake --build --preset msvc-release --target wh-app-gpu-tests`
5. Run the benchmark (from a folder for output files):
   - D3D12/default:
     `set RC_BENCH_OUT=...\results_d3d12.txt`
     `...\wh-app-gpu-tests.exe "radiance cascades benchmark"`
   - Vulkan:
     `set RC_BENCH_DRIVER=vulkan`
     `set RC_BENCH_OUT=...\results_vulkan.txt`
     `...\wh-app-gpu-tests.exe "radiance cascades benchmark"`

`RC_BENCH_DRIVER` is optional; when unset SDL picks its default driver.
`RC_BENCH_OUT` defaults to `rc_bench_results.txt` in the current directory.

The benchmark takes roughly 15-20 seconds per driver on an RTX 5070 Ti when
the GPU is otherwise idle. The shared desktop/lab machine showed occasional
5-15% slower runs; check `nvidia-smi` load and run replicates / fresh
same-session baseline rechecks before trusting small deltas.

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

- Patches are pinned to their commits; later `presenter.cc` / `frame.hh`
  changes will likely require regenerating the hooks.
- `benchmark_rc.cc` uses test-support headers (`<support/gpu_support.hh>`)
  and the same `wh-app-gpu` test target, so it needs the app/gpu test build
  dependencies (SDL3, Catch2) that the normal GPU tests use.
- Removing the harness is just reverting the patches and deleting the test
  source and CMake line; nothing else in production depends on it.
