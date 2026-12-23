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
- **Scenes:**
  - `demo` (default) — procedural 64×64 ground plane, 12 pillars, 4 pedestals (each topped
    with a robot head), 16 ring spheres, 8 floating spheres, 32 point lights, one shadowed
    directional light, 12 procedural PBR textures, 4 meshes; 553 total instances at default
    (512 robot heads), or 4137 total instances with `--instances 4096`. All instances lie
    inside the shadow map's fitted bounds.
  - `wide` (`--scene wide`) — same central arena with a 256×256 ground and 4096 robot heads
    (default for this preset) spread over a 220-unit field (±110); 4137 total instances. The
    directional shadow map remains fitted to the central ±32 arena, so most instances fall
    outside the shadow box and can be rejected by shadow-caster culling.
- **Mode:** `--benchmark` (headless/offscreen, no swapchain or presentation; 30 warmup frames,
  120 measured frames for every configuration in the tables below)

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
- **Visible instances** — oracle count read from the camera-frustum culling stats buffer
  (identical for GPU and CPU culling paths in every run).
- **Shadow casters** — count of instances kept by shadow-caster culling (read from the shadow
  culling stats buffer); equals total instances when `--no-shadow-cull` is used. In the demo
  scene every instance is inside the shadow map bounds, so this count is equal to total
  instances for both toggle states.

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
./build/vulkan_renderer --benchmark --scene wide --frames 120 --warmup 30 --csv out/wide-baseline-720.csv
./build/vulkan_renderer --benchmark --scene wide --no-shadow-cull --frames 120 --warmup 30
```

Each summary prints the GPU, driver, Vulkan version, resolution, scene/instance count, point
lights, enabled toggles (`gpu-cull`, `shadow-cull`, `depth-prepass`, `bloom`), recording mode,
warmup/measured frame count, GPU/CPU percentiles, visible-instance and shadow-caster counts,
and average pass timings. `--csv <path>` writes one row per measured frame:
`frame,cpu_ms,gpu_ms,visible_instances,shadow_casters,total_instances,<pass>_ms...`.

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
| Missing/empty cache file (NVIDIA driver shader caches already warm) | 12.49 / 12.15 / 12.95 ms |
| Saved cache loaded (148,259-byte payload; 148,315-byte file) | 2.38 / 2.31 / 2.38 ms |

The very first launch, before any cache existed (including the driver's own shader caches
being cold), reported 39.90 ms; later missing-cache runs were ~12–13 ms because the driver had
already cached compiled shaders. Loading the saved VkPipelineCache blob therefore cuts
pipeline creation from ~12–13 ms to ~2.3–2.4 ms in steady state on this machine (~10 ms
saved; ~81% reduction in the measured pipeline-creation phase). On lavapipe (`--headless
--frames 1 --validation`, correctness only), `vkGetPipelineCacheData` returned only 32 bytes
and pipeline creation was 14.62 ms with a new cache versus 13.82 ms with it loaded — no
meaningful benefit from the persisted blob. Corrupt or wrong-device cache files are rejected
by the wrapper's header/checksum/device checks with a warning and fall back to an empty cache.

## Results — demo scene, 1280×720, RTX 3060

All runs: 30 warmup + 120 measured frames, Clang Release. Times in milliseconds.

| Configuration | Instances | Visible | Shadow casters | GPU avg | GPU p50 | GPU p95 | GPU p99 | GPU FPS | CPU avg | CPU p95 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Baseline (GPU cull, shadow cull, depth pre-pass, bloom, MT recording) | 553 | 487 | 553 | 2.584 | 2.561 | 3.021 | 3.271 | 387.1 | 0.132 | 0.169 |
| `--no-shadow-cull` | 553 | 487 | 553 | 2.518 | 2.513 | 2.843 | 2.964 | 397.2 | 0.127 | 0.168 |
| `--no-depth-prepass` | 553 | 487 | 553 | 1.893 | 1.795 | 2.247 | 2.297 | 528.2 | 0.122 | 0.146 |
| `--no-bloom` | 553 | 487 | 553 | 2.450 | 2.353 | 2.783 | 2.812 | 408.1 | 0.091 | 0.117 |
| `--no-gpu-cull` (CPU cull, MT) | 553 | 487 | 553 | 2.480 | 2.385 | 2.809 | 2.853 | 403.3 | 0.147 | 0.191 |
| `--single-threaded` (GPU cull, serial recording) | 553 | 487 | 553 | 2.513 | 2.402 | 2.878 | 3.393 | 397.9 | 0.086 | 0.130 |
| Baseline | 4137 | 3578 | 4137 | 17.852 | 17.807 | 18.337 | 18.743 | 56.0 | 0.185 | 0.343 |
| `--no-gpu-cull` (CPU cull, MT) | 4137 | 3578 | 4137 | 17.655 | 17.676 | 17.973 | 18.070 | 56.6 | 0.206 | 0.280 |
| `--no-gpu-cull --single-threaded` | 4137 | 3578 | 4137 | 18.000 | 17.878 | 18.550 | 18.628 | 55.6 | 0.248 | 0.352 |
| `--single-threaded` (GPU cull, serial recording) | 4137 | 3578 | 4137 | 17.500 | 17.410 | 17.747 | 17.765 | 57.1 | 0.106 | 0.144 |
| `--no-depth-prepass` | 4137 | 3578 | 4137 | 12.556 | 12.583 | 12.668 | 12.757 | 79.6 | 0.128 | 0.156 |
| `--no-bloom` | 4137 | 3578 | 4137 | 17.967 | 17.843 | 18.574 | 18.683 | 55.7 | 0.170 | 0.266 |

### Results — demo scene, 1920×1080, RTX 3060

All runs: 30 warmup + 120 measured frames.

| Configuration | Instances | Visible | Shadow casters | GPU avg | GPU p50 | GPU p95 | GPU p99 | CPU avg |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Baseline | 553 | 487 | 553 | 2.683 | 2.620 | 2.953 | 2.966 | 0.114 |
| Baseline | 4137 | 3578 | 4137 | 17.868 | 17.770 | 18.130 | 18.143 | 0.163 |

### Results — wide scene, 1280×720, RTX 3060

All runs: 30 warmup + 120 measured frames.

| Configuration | Instances | Visible | Shadow casters | GPU avg | GPU p50 | GPU p95 | GPU p99 | GPU FPS | CPU avg | CPU p95 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `--scene wide` (shadow cull on) | 4137 | 1395 | 795 | 5.823 | 5.694 | 6.059 | 6.165 | 171.7 | 0.119 | 0.140 |
| `--scene wide --no-shadow-cull` | 4137 | 1395 | 4137 | 8.085 | 8.161 | 8.256 | 8.377 | 123.7 | 0.123 | 0.150 |

### Average GPU pass times (ms)

Demo scene, 1280×720 (baseline configurations):

| Pass | 553 instances | 4137 instances |
|---|---:|---:|
| `reset_buffers` | 0.003 | 0.003 |
| `mesh_cull` (compute) | 0.003 | 0.004 |
| `build_indirect` (compute) | 0.003 | 0.003 |
| `shadow_cull` (compute) | 0.003 | 0.003 |
| `build_shadow_indirect` (compute) | 0.003 | 0.003 |
| `shadow_pass` | 0.786 | 6.073 |
| `light_cull` (compute) | 0.010 | 0.250 |
| `depth_prepass` | 0.662 | 5.084 |
| `forward_pbr` | 0.990 | 6.048 |
| `bloom_down_0` | 0.046 | 0.269 |
| `bloom_down_1..4` | 0.004 / 0.003 / 0.003 / 0.002 | 0.005 / 0.003 / 0.003 / 0.003 |
| `bloom_up_3..0` | 0.003 / 0.003 / 0.004 / 0.009 | 0.003 / 0.003 / 0.005 / 0.009 |
| `tonemap` | 0.023 | 0.029 |

(With `--no-bloom`, 553 instances: `forward_pbr` 0.947, `tonemap` 0.035, total GPU 2.450 ms;
4137 instances total GPU 17.967 ms. With `--no-depth-prepass`, 553 instances: `forward_pbr`
0.909, total 1.893 ms; 4137 instances total 12.556 ms.)

Wide scene, 1280×720:

| Pass | Shadow cull on | Shadow cull off (`--no-shadow-cull`) |
|---|---:|---:|
| `shadow_cull` (compute) | 0.003 | — |
| `build_shadow_indirect` (compute) | 0.003 | — |
| `shadow_pass` | 1.114 | 3.348 |
| `depth_prepass` | 2.023 | 2.017 |
| `forward_pbr` | 2.471 | 2.470 |
| other passes (camera/light cull, bloom, tonemap) | ~0.22 total | ~0.21 total |

## Analysis

- **The demo scene is strongly GPU-bound** in both instance counts: at 4137 instances the
  GPU frame is ~17.9 ms while CPU frame work is ~0.19 ms. Geometry throughput dominates at
  4137 instances (3578 visible robot heads × 6112 triangles ≈ 21.9 M triangles in the depth
  pre-pass and again in the forward pass; the shadow pass draws all 4137 instances because
  the demo scene fits inside the shadow map bounds). At 553 instances the scene is much
  lighter and remains mostly vertex/geometry and shadow-pass bound (~2.6 ms GPU).
- **Shadow-caster culling (wide scene)** — the wide preset spreads 4137 instances over a
  220-unit field while the shadow map stays fitted to the central ±32 arena. Shadow culling
  keeps 795 of 4137 instances (the rest are outside the orthographic light frustum), cutting
  `shadow_pass` from 3.348 ms to 1.114 ms and total GPU frame time from 8.085 ms to 5.823 ms
  (**−2.262 ms / −28.0%**, FPS 123.7 → 171.7). The two added compute passes cost 0.006 ms
  combined; the forward pass, depth pre-pass, visible counts (1395/4137) and resulting PNG
  screenshots are identical between the two runs (byte-for-byte), confirming that only
  casters outside the shadow map are removed. CPU frame time is unchanged (~0.12 ms). The
  CPU culling path produces the same shadow caster count and screenshot as the GPU path.
- **Demo scene shadow cull overhead** — every demo instance is inside the shadow map, so
  culling has nothing to reject (shadow casters 553/553 and 4137/4137 in both toggle states).
  The default-on cull passes cost ~0.006 ms GPU; total frame time with cull on versus
  `--no-shadow-cull` differs by ~0.07 ms at 553 instances, within the usual run-to-run noise
  (repeated 100-frame runs differed by ~0.01 ms).
- **GPU mesh culling vs CPU culling** — both produce the same visible and shadow-caster
  counts. Moving camera culling to the compute path reduces CPU frame time from 0.206 ms to
  0.185 ms at 4137 instances (−10%) and from 0.147 ms to 0.132 ms at 553 instances (−10%).
  The culling compute passes themselves cost only ~0.006–0.007 ms GPU total. GPU frame time
  is unchanged within run-to-run noise because the scene is GPU-bound; the gain is on the
  CPU side and scales with instance count. Serializing CPU culling as well
  (`--no-gpu-cull --single-threaded`) measured 0.248 ms at 4137 instances — slightly slower
  than the multithreaded CPU-cull path (0.206 ms) in this run.
- **Depth pre-pass** — disabling it reduces GPU frame time by 0.691 ms at 553 instances
  (−26.7%) and 5.296 ms at 4137 instances (−29.7%). The pre-pass adds a full geometry pass
  (0.662 ms / 5.084 ms measured) while overdraw savings in this scene are smaller; for
  geometry-heavy, low-overdraw scenes the extra pass is a net loss. It remains implemented
  and toggleable (and default-on) to demonstrate and measure the trade-off; a fill-heavy
  scene with high overdraw would be needed to show a benefit.
- **Bloom** — the bloom chain's GPU pass times sum to about 0.08 ms at 553 instances and
  0.30 ms at 4137 instances (plus nine extra passes/descriptor sets of CPU recording work).
  Total-frame differences with `--no-bloom` (2.584 vs 2.450 ms at 553; 17.852 vs 17.967 ms at
  4137) are within run-to-run GPU variance at 4137. The chain is cheap relative to geometry.
- **Parallel command-buffer recording vs single-threaded** — at this pass count (20 passes),
  multi-threaded recording is *slower* on CPU: 0.132 ms vs 0.086 ms at 553 instances and
  0.185 ms vs 0.106 ms at 4137 instances. Worker dispatch plus per-pass command-buffer
  begin/end/submission overhead exceeds the small per-pass CPU work. GPU frame time is
  unaffected. The job system still parallelizes CPU culling; batching multiple passes per
  task or recording secondary command buffers would be needed for a CPU win at this scale.
- **Resolution scaling** — 553 instances: 2.584 ms at 720p vs 2.683 ms at 1080p (+0.10 ms
  fill/pixel cost); 4137 instances: 17.852 ms at 720p vs 17.868 ms at 1080p, confirming the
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
- Shadow-caster culling tests instance bounding spheres against the six planes of the
  orthographic light frustum and is conservative (any instance whose sphere intersects the
  shadow map bounds is kept). The `wide` preset is a synthetic stress scene designed to put
  most casters outside the shadowed arena; in the `demo` scene all casters are inside. The
  forward shader returns unshadowed for fragments outside the shadow map UV/depth range.
- `--single-threaded` disables both parallel command recording and job-system workers, so the
  CPU-frame comparison mixes both effects when CPU culling is also active.
- Headless GPU frame times from timestamp queries are hardware timestamp deltas; near-pass
  timestamp boundary effects can shift a few tenths of a millisecond between adjacent
  passes without changing the frame total.
