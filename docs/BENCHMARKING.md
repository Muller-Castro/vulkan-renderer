# Benchmarking

This document records benchmark methodology, exact commands, measured results, and analysis
for `vulkan-renderer`. Only measurements actually produced by this project are reported, with
hardware, driver, API version, resolution, scene and settings stated.

## Test environment

- **GPU:** NVIDIA GeForce RTX 3060 (12 GB), discrete GPU
- **Driver:** NVIDIA 620.85.02 (driver version 620.340.128), Vulkan API 1.4.357
  (application requests Vulkan 1.3)
- **CPU / OS:** 16 logical CPUs, Fedora Linux 44, Clang 22.1.8, Release build (`-O3`)
- **Renderer:** `vulkan-renderer` at commit for this document, 1280×720 unless noted
- **Scene:** demo scene — procedural ground plane, 12 pillars, 4 pedestals, 16 ring spheres,
  8 floating spheres, 32 point lights, one shadowed directional light, 12 procedural PBR
  textures, 4 meshes; 553 total instances at default (512 robot heads), or 4137 total
  instances with `--instances 4096`
- **Mode:** `--benchmark` (headless/offscreen, no swapchain or presentation; 30 warmup frames,
  120 measured frames; final 1080p 4096-instance run used 20 warmup / 60 measured)

Validation layers are off in these runs for performance; validation-on runs were performed
separately (clean on NVIDIA and lavapipe). Lavapipe (Mesa 26.3.2 / LLVM 22.1.8) is used only
for correctness/smoke checks and its timings are never presented as GPU performance.

## What is measured

- **GPU frame time** — GPU timestamp queries from the start of the first render-graph pass to
  the end of the last pass (in milliseconds, plus FPS = 1000 / average).
- **CPU frame time** — wall clock around renderer work for a frame: slot synchronization,
  CPU culling (when enabled), uniform and render-graph construction/compile, descriptor
  updates, command-buffer recording and `vkQueueSubmit`; excludes the post-submit fence wait
  and (in headless) the screenshot readback.
- **Pass times** — GPU timestamp deltas per render-graph pass (start/end around each pass).
  Pass timestamps can include pipeline-drain effects between passes; totals are the
  authoritative frame numbers.
- **Visible instances** — oracle count read from the culling stats buffer (identical for GPU
  and CPU culling paths in every run).

Because the benchmark renders headless and waits on the frame fence each frame, there is no
vsync or compositor influence; wall-clock FPS is not reported—FPS in summaries is derived
from average GPU frame time.

## Reproduce

```bash
cmake --preset linux-release
cmake --build --preset linux-release

# Full matrix (writes summaries + CSV files into out/benchmarks)
./scripts/run_benchmarks.sh build out/benchmarks

# Individual examples
./build/vulkan_renderer --benchmark --frames 120 --warmup 30 --csv out/baseline-553-720.csv
./build/vulkan_renderer --benchmark --instances 4096 --frames 120 --warmup 30 --csv out/gpu-cull-4096-720.csv
./build/vulkan_renderer --benchmark --instances 4096 --no-gpu-cull --frames 120 --warmup 30 --csv out/cpu-cull-4096-720.csv
./build/vulkan_renderer --benchmark --instances 4096 --no-depth-prepass --frames 120 --warmup 30
./build/vulkan_renderer --benchmark --instances 4096 --no-bloom --frames 120 --warmup 30
./build/vulkan_renderer --benchmark --instances 4096 --single-threaded --frames 120 --warmup 30
./build/vulkan_renderer --benchmark --width 1920 --height 1080 --frames 120 --warmup 30
```

Each summary prints the GPU, driver, Vulkan version, resolution, scene/instance count, point
lights, enabled toggles, recording mode, warmup/measured frame count, GPU/CPU percentiles,
visible-instance count and average pass timings. `--csv <path>` writes one row per measured
frame: `frame,cpu_ms,gpu_ms,visible_instances,total_instances,<pass>_ms...`.

## Pipeline cache startup measurement

Pipeline creation happens once during initialization, outside the per-frame GPU/CPU
timestamps measured below, so `--pipeline-cache` does not change the benchmark frame tables.
Its effect was measured separately with the renderer's `Pipelines created in X ms` log line
(RTX 3060, NVIDIA 620.85.02, Vulkan 1.4.357, Clang Release, validation layers on):

```bash
# missing cache file (new cache created and saved at exit)
./build/vulkan_renderer --headless --frames 3 --validation --pipeline-cache out/pc-measure/pipeline.cache
# subsequent run with the saved file present
./build/vulkan_renderer --headless --frames 3 --validation --pipeline-cache out/pc-measure/pipeline.cache
```

| Pipeline cache state | Pipeline creation (3 runs) |
|---|---|
| Missing/empty cache file (NVIDIA driver shader caches already warm) | 13.73 / 12.31 / 13.25 ms |
| Saved cache loaded (137,060-byte payload; 137,116-byte file) | 2.98 / 2.79 / 2.35 ms |

The very first launch, before any cache existed (including the driver's own shader caches
being cold), reported 39.90 ms; later missing-cache runs were ~12–14 ms because the driver had
already cached compiled shaders. Loading the saved VkPipelineCache blob therefore cuts
pipeline creation from ~12–14 ms to ~2.4–3.0 ms in steady state on this machine (~10–11 ms
saved; ~80% reduction in the measured pipeline-creation phase). On lavapipe (`--headless
--frames 1 --validation`, correctness only), `vkGetPipelineCacheData` returned only 32 bytes
and pipeline creation was 14.62 ms with a new cache versus 13.82 ms with it loaded — no
meaningful benefit from the persisted blob. Corrupt or wrong-device cache files are rejected
by the wrapper's header/checksum/device checks with a warning and fall back to an empty cache.

## Results — 1280×720, RTX 3060

All runs: 30 warmup + 120 measured frames, Clang Release. Times in milliseconds.

| Configuration | Instances | Visible | GPU avg | GPU p50 | GPU p95 | GPU p99 | GPU FPS | CPU avg | CPU p95 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Baseline (GPU cull, depth pre-pass, bloom, MT recording) | 553 | 487 | 2.544 | 2.557 | 2.889 | 2.990 | 393.1 | 0.133 | 0.176 |
| `--no-depth-prepass` | 553 | 487 | 1.931 | 1.947 | 2.151 | 2.305 | 518.0 | 0.125 | 0.185 |
| `--no-bloom` | 553 | 487 | 2.498 | 2.500 | 2.759 | 2.839 | 400.3 | 0.089 | 0.117 |
| `--no-gpu-cull` (CPU cull, MT) | 553 | 487 | 2.528 | 2.535 | 2.759 | 2.899 | 395.6 | 0.152 | 0.186 |
| `--single-threaded` (GPU cull, serial recording) | 553 | 487 | 2.539 | 2.549 | 2.792 | 2.909 | 393.9 | 0.082 | 0.099 |
| Baseline | 4137 | 3578 | 18.250 | 18.226 | 18.570 | 18.830 | 54.8 | 0.248 | 0.420 |
| `--no-gpu-cull` (CPU cull, MT) | 4137 | 3578 | 18.279 | 18.240 | 18.738 | 18.811 | 54.7 | 0.300 | 0.427 |
| `--no-gpu-cull --single-threaded` | 4137 | 3578 | 18.247 | 18.214 | 18.703 | 18.854 | 54.8 | 0.235 | 0.299 |
| `--single-threaded` (GPU cull, serial recording) | 4137 | 3578 | 18.257 | 18.210 | 18.704 | 18.827 | 54.8 | 0.154 | 0.230 |
| `--no-depth-prepass` | 4137 | 3578 | 12.822 | 12.849 | 13.242 | 13.337 | 78.0 | 0.169 | 0.217 |
| `--no-bloom` | 4137 | 3578 | 18.038 | 18.017 | 18.407 | 18.780 | 55.4 | 0.163 | 0.243 |

### Results — 1920×1080, RTX 3060

| Configuration | Instances | Visible | GPU avg | GPU p50 | GPU p95 | GPU p99 | CPU avg |
|---|---:|---:|---:|---:|---:|---:|---:|
| Baseline (30 warmup / 120 measured) | 553 | 487 | 2.832 | 2.825 | 3.299 | 3.465 | 0.127 |
| Baseline (20 warmup / 60 measured) | 4137 | 3578 | 18.365 | 18.377 | 18.815 | 18.899 | 0.199 |

### Average GPU pass times (ms)

| Pass | 553 instances, 720p | 4137 instances, 720p |
|---|---:|---:|
| `shadow_pass` | 0.769 | 6.096 |
| `reset_buffers` | 0.004 | 0.340 |
| `mesh_cull` (compute) | 0.004 | 0.005 |
| `build_indirect` (compute) | 0.003 | 0.003 |
| `light_cull` (compute) | 0.008 | 0.008 |
| `depth_prepass` | 0.650 | 5.105 |
| `forward_pbr` | 0.983 | 6.196 |
| `bloom_down_0` | 0.049 | 0.298 |
| `bloom_down_1..4` | 0.004 / 0.003 / 0.003 / 0.002 | 0.005 / 0.003 / 0.003 / 0.003 |
| `bloom_up_3..0` | 0.003 / 0.003 / 0.004 / 0.009 | 0.003 / 0.003 / 0.004 / 0.009 |
| `tonemap` | 0.022 | 0.028 |

(With `--no-bloom`, 553 instances: `forward_pbr` 0.994, `tonemap` 0.039, total GPU 2.498 ms;
4137 instances: `forward_pbr` 6.098, `tonemap` 0.324, total 18.038 ms. With
`--no-depth-prepass`, 553 instances: `forward_pbr` 0.911, total 1.931 ms; 4137 instances:
`forward_pbr` 5.900, total 12.822 ms.)

## Analysis

- **The workload is strongly GPU-bound** in both scenes: at 4137 instances the GPU frame is
  ~18.3 ms while CPU frame work is ~0.25 ms. Geometry throughput dominates at 4137 instances
  (3578 visible robot heads × 6112 triangles ≈ 21.9 M triangles in the depth pre-pass and
  again in the forward pass; shadow pass draws all 4137 instances). At 553 instances the scene
  is much lighter and remains mostly vertex/geometry and shadow-pass bound (~2.5 ms GPU).
- **GPU mesh culling vs CPU culling** — both produce the same visible counts (487/553 and
  3578/4137). Moving culling to the compute path reduces CPU frame time from 0.300 ms to
  0.248 ms at 4137 instances (−17%) and from 0.152 ms to 0.133 ms at 553 instances (−13%).
  The culling compute passes themselves cost only ~0.008 ms GPU total. GPU frame time is
  unchanged within run-to-run noise, because the scene is GPU-bound; the gain is on the CPU
  side and scales with instance count. At 4137 instances CPU culling is cheap enough that
  the job-system dispatch overhead makes the single-threaded CPU-cull path slightly faster
  (0.235 ms vs 0.300 ms) — an honest limit of parallelizing a ~25k-plane-test workload.
- **Depth pre-pass** — disabling it reduces GPU frame time by 0.613 ms at 553 instances
  (−24%) and 5.428 ms at 4137 instances (−30%). The pre-pass adds a full geometry pass
  (0.65 ms / 5.10 ms measured) while overdraw savings in this scene are smaller; for
  geometry-heavy, low-overdraw scenes the extra pass is a net loss. It remains implemented
  and toggleable (and default-on) to demonstrate and measure the trade-off; a fill-heavy
  scene with high overdraw would be needed to show a benefit.
- **Bloom** — costs about 0.046 ms GPU at 553 instances and 0.212 ms at 4137 instances
  (plus ~0.04–0.08 ms CPU recording for nine extra passes/descriptor sets). The chain is
  cheap relative to geometry; the late large 4137-instance `tonemap` average with bloom off
  (0.324 ms) reflects timestamp boundary effects rather than a tonemap cost.
- **Parallel command-buffer recording vs single-threaded** — at this pass count (18 passes),
  multi-threaded recording is *slower* on CPU: 0.133 ms vs 0.082 ms at 553 instances and
  0.248 ms vs 0.154 ms at 4137 instances. Worker dispatch plus per-pass command-buffer
  begin/end/submission overhead exceeds the small per-pass CPU work. GPU frame time is
  unaffected. The job system still parallelizes CPU culling; batching multiple passes per
  task or recording secondary command buffers would be needed for a CPU win at this scale.
- **Resolution scaling** — 553 instances: 2.544 ms at 720p vs 2.832 ms at 1080p (+0.29 ms,
  fill/pixel cost); 4137 instances: 18.25 ms at 720p vs 18.37 ms at 1080p, confirming the
  4137-instance scene is geometry-bound rather than fill-bound.
- **Variance** — p95/p99 are within a few percent of the median on GPU; CPU frame p99 is
  noisier on a shared desktop system. The reported numbers are averages over 120 frames from
  a single representative run; re-running reproduces them within normal run-to-run noise
  (roughly ±0.1–0.3 ms on GPU frame time at 720p, with short runs showing more spread).

## Lavapipe (software Vulkan)

Mesa lavapipe runs headless smoke tests and validation checks on a CPU device for CI
correctness. It is orders of magnitude slower and is **not** a GPU performance measurement;
no timing table is reported for it. Screenshot output from lavapipe matches the GPU output
within software-rasterization rounding (mean absolute difference < 1/255 on the demo frame).

## Notes and caveats

- Results are specific to the stated GPU, driver, compiler, resolution and scene; changing
  any of these changes the numbers.
- `--single-threaded` disables both parallel command recording and job-system workers, so the
  CPU-frame comparison mixes both effects when CPU culling is also active.
- Headless GPU frame times from timestamp queries are hardware timestamp deltas; near-pass
  timestamp boundary effects can shift a few tenths of a millisecond between adjacent
  passes without changing the frame total.
