# vulkan-renderer

[![CI](https://github.com/Muller-Castro/vulkan-renderer/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/Muller-Castro/vulkan-renderer/actions/workflows/ci.yml)

A from-scratch **C++20 / Vulkan 1.3** real-time renderer: a render graph with automatic
synchronization, forward+ PBR lighting, shadow mapping, HDR bloom and tone mapping, compute
mesh culling with indirect draws, tiled compute light culling, multithreaded command recording,
and built-in CPU/GPU profiling with a benchmark mode.

![vulkan-renderer screenshot](docs/images/screenshot-1280x720.png)

*Demo scene — 553 instances (512 glTF robot heads, pillars, spheres, procedural ground),
32 point lights, one shadowed directional light, 1280×720. Rendered on an NVIDIA GeForce
RTX 3060 (driver 620.85.02, Vulkan 1.4.357) with validation layers enabled.*

## Download & run (no build required)

Prebuilt packages for the latest release are attached to
[GitHub Releases](https://github.com/Muller-Castro/vulkan-renderer/releases):
`vulkan-renderer-linux-x86_64.tar.gz` (Linux x86_64, glibc 2.39+, e.g. Ubuntu 24.04 or newer)
and `vulkan-renderer-windows-x64.zip` (Windows x64). A Vulkan loader and Vulkan 1.3-capable
GPU driver are the only runtime requirements; the archives include the binary, compiled
shaders, assets and license.

**Linux (x86_64):**

```bash
curl -fsSL https://raw.githubusercontent.com/Muller-Castro/vulkan-renderer/main/scripts/install.sh | bash
```

Installs to `~/.local/share/vulkan-renderer`, creates a `vulkan-renderer` launcher in
`~/.local/bin`, and verifies the release's SHA-256 checksum. Pin a version with
`VULKAN_RENDERER_VERSION=v0.1.0`. You can also download the `.tar.gz` and run `./vulkan_renderer`
from the extracted directory.

**Windows (x64):**

```powershell
Invoke-RestMethod https://raw.githubusercontent.com/Muller-Castro/vulkan-renderer/main/scripts/install.ps1 | Invoke-Expression
```

Or save the script to a file first and then run it:

```powershell
Invoke-WebRequest -Uri "https://raw.githubusercontent.com/Muller-Castro/vulkan-renderer/main/scripts/install.ps1" -OutFile install.ps1; .\install.ps1
```

Installs to `%LOCALAPPDATA%\vulkan-renderer`, creates a `vulkan-renderer` launcher in
`%USERPROFILE%\.local\bin`, and verifies the release's SHA-256 checksum. You can also download
the `.zip`, extract it and run `vulkan_renderer.exe`.

Releases are produced by the [Release workflow](.github/workflows/release.yml) when a `v*` tag
is pushed.

## Features

- **Native Vulkan 1.3** — dynamic rendering, `synchronization2` barriers, explicit layouts and
  memory management (VMA), volk dynamic loading (no Vulkan SDK needed to run on Windows),
  validation layers and debug-utils object/pass labels.
- **Render graph** (`src/gfx/render_graph.*`) — passes declare image/buffer reads and writes
  with usage, stage and access; the graph performs dependency inference and topological
  sorting, inserts `VkImageMemoryBarrier2` / `VkBufferMemoryBarrier2` transitions
  automatically, and records `vkCmdBeginRendering` scopes. Transient images (HDR target, depth
  buffer, bloom chain) come from a per-frame-slot pool. Graph compile/sort/barrier logic is
  unit tested without a GPU.
- **Forward+ PBR rendering** — metallic-roughness Cook-Torrance GGX BRDF, normal mapping via
  screen-space tangent frames, 2048² directional shadow map with 3×3 PCF, and 16×16-pixel
  tile-based light culling performed in a compute shader.
- **GPU-driven culling** — compute shaders frustum-test per-instance bounding spheres for
  both the camera and the directional shadow frustum, compact visible lists per mesh, and
  write `VkDrawIndexedIndirectCommand`s; the geometry and shadow passes each issue one
  `vkCmdDrawIndexedIndirect` call per pass. Shadow-caster culling is toggleable
  (`--no-shadow-cull`) and exercised by the `wide` scene preset, where most casters lie
  outside the shadow box (measured −28% GPU frame time; see [`docs/BENCHMARKING.md`](docs/BENCHMARKING.md)).
  A CPU reference culling path (`--no-gpu-cull`) preserves the same draw path for comparison.
- **HDR post-processing** — RGBA16F HDR target, 5-level bloom downsample/upsample chain with
  threshold prefilter, ACES tone mapping and exposure, output to an sRGB swapchain or an
  offscreen sRGB target for headless mode.
- **Windowed and headless modes** — GLFW window + swapchain on Linux (Wayland preferred,
  with an automatic X11/XWayland fallback when the Wayland Vulkan surface extension is
  unavailable, e.g. under RenderDoc) and Windows, or `--headless` offscreen rendering with
  PNG screenshot and no display server (works with Mesa lavapipe for CI).
- **Multithreading** — a small `JobSystem` thread pool (`parallelFor`) used for CPU culling and
  optional per-pass parallel command-buffer recording (`--single-threaded` disables both).
- **Profiling & benchmarking** — GPU timestamp queries per pass and per frame, CPU frame time,
  visible-instance and shadow-caster counters, VMA GPU memory totals, percentile summaries
  and per-frame CSV output; feature toggles (`--no-gpu-cull`, `--no-shadow-cull`,
  `--no-depth-prepass`, `--no-bloom`, `--single-threaded`) for reproducible before/after
  measurements. See [`docs/BENCHMARKING.md`](docs/BENCHMARKING.md).
- **Persistent pipeline cache** — optional `--pipeline-cache <path>` saves the
  `VkPipelineCache` blob with a validated device/driver/checksum header and reloads it next
  run; stale, corrupt or wrong-device files are ignored with a warning instead of failing
  startup.
- **Assets** — tiny procedural mesh generators (plane, cube, sphere), procedural PBR textures
  generated in code, and a static glTF 2.0 mesh loader (`cgltf`) used for the robot-head prop.
- **RenderDoc integration** — optional in-app capture via `--renderdoc <path>` when launched
  under RenderDoc; see [`docs/RENDERDOC.md`](docs/RENDERDOC.md).
- **Build & tooling** — CMake presets (Clang Linux debug/release, GCC release parity, MSVC
  Windows), warnings-as-errors, DXC HLSL→SPIR-V rebuild target (committed SPIR-V is the
  default runtime source), CTest unit tests, pre-commit hooks (clang-format, shellcheck, ruff,
  codespell, hygiene), GitHub Actions CI, Dockerfile and dev container.

## Requirements

- **Linux** (primary) or **Windows**.
- A Vulkan 1.3-capable GPU and driver supporting `synchronization2`, dynamic rendering,
  `multiDrawIndirect` and shader-sampled-image arrays. A software Vulkan driver (Mesa lavapipe)
  works for headless correctness/smoke tests — never for GPU performance numbers.
- **Linux build:** Clang (presets) or GCC (parity preset), CMake ≥ 3.24, Ninja, a Vulkan
  loader, and GLFW's X11/Wayland build dependencies. GLFW 3.5.1 and the Vulkan headers are
  taken from the system if present, otherwise fetched by CMake. Optional: Vulkan validation
  layers, DXC for shader rebuilds, RenderDoc.
- **Windows build:** Visual Studio 2022 or newer (MSVC) and CMake ≥ 3.24. Vulkan headers come
  from the Vulkan SDK if installed or are fetched by CMake automatically; running needs only a
  Vulkan driver — volk loads `vulkan-1.dll` dynamically.

### Linux packages (Fedora example)

```bash
sudo dnf install clang cmake ninja-build pkgconf-pkg-config \
    vulkan-headers vulkan-loader vulkan-loader-devel vulkan-validation-layers mesa-vulkan-drivers \
    wayland-devel wayland-protocols-devel libxkbcommon-devel \
    libX11-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel libXxf86vm-devel
```

On Ubuntu/Debian: `clang cmake ninja-build pkg-config libvulkan-dev vulkan-validationlayers
mesa-vulkan-drivers libwayland-dev wayland-protocols libxkbcommon-dev libx11-dev
libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxxf86vm-dev`.

## Build

```bash
# Linux debug (Clang)
cmake --preset linux-debug
cmake --build --preset linux-debug

# Linux release (Clang)
cmake --preset linux-release
cmake --build --preset linux-release

# GCC release parity build (separate build-gcc directory)
cmake --preset linux-gcc-release
cmake --build --preset linux-gcc-release

# Linux debug with AddressSanitizer + UndefinedBehaviorSanitizer (Clang, build-asan)
cmake --preset linux-asan
cmake --build --preset linux-asan

# Windows (Visual Studio 2022 or newer, x64)
cmake --preset windows-msvc
cmake --build --preset windows-release
```

The executable is written to `build/vulkan_renderer` (`build/Release/vulkan_renderer.exe` on
Windows multi-config builds); shaders and assets are copied next to it automatically. The
`windows-msvc` preset lets CMake pick the installed Visual Studio generator, so any Visual
Studio 2022+ works.

### Rebuilding shaders (optional)

Committed SPIR-V in `shaders/compiled/` is the default runtime source, so DXC is not required
to build or run. With `dxc` on `PATH` (or in `%VULKAN_SDK%/Bin` on Windows), recompile HLSL
sources with:

```bash
cmake --build build --target shaders
```

## Run

```bash
# Interactive window (orbit camera: left-drag rotate, wheel zoom, WASD pan, Q/E height, R reset, Esc quit)
./build/vulkan_renderer

# Headless render to PNG (no display server required)
./build/vulkan_renderer --headless --frames 3 --screenshot out.png

# Software Vulkan (lavapipe) smoke test — correctness only, not a GPU performance result
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
    ./build/vulkan_renderer --headless --frames 2 --screenshot smoke.png --validation

# Benchmark (headless; writes console summary and optional CSV)
./build/vulkan_renderer --benchmark --frames 120 --warmup 30 --csv out/frames.csv

# Capture a frame with RenderDoc (launch under RenderDoc; see docs/RENDERDOC.md)
renderdoccmd capture -d "$(pwd)" -w ./build/vulkan_renderer --headless --frames 3 --renderdoc out/captures/demo

# Helper shortcuts (requires `just`): build, test, run, screenshot, smoke, bench, lint
just smoke
```

### CLI flags

| Flag | Description |
|---|---|
| `--headless` | Render offscreen without a window or surface |
| `--screenshot <path>` | Write a PNG screenshot (captured on the final rendered frame) |
| `--frames <n>` | Number of frames to render (headless default 3; benchmark default 300) |
| `--width <n>`, `--height <n>` | Render resolution (default 1280×720; must fit the device `maxImageDimension2D`) |
| `--benchmark` | Headless benchmark mode with warmup and percentile summary |
| `--warmup <n>` | Benchmark warmup frames (default 30) |
| `--csv <path>` | Write per-frame benchmark CSV |
| `--stats` | Print per-frame CPU/GPU timing, visible/shadow-caster counts, and GPU memory |
| `--vsync <on\|off>`, `--no-vsync` | Windowed present mode (default on = FIFO) |
| `--device <name\|index>` | Select a Vulkan physical device by name substring or index |
| `--scene <name>` | Scene preset: `demo` (default) or `wide` (4137 instances over a 220-unit field; shadow map focused on the central arena) |
| `--instances <n>` | Override the number of scattered robot-head instances |
| `--validation` | Enable Vulkan validation layers (also default in debug builds when available) |
| `--no-gpu-cull` | CPU frustum culling instead of the compute mesh-culling path |
| `--no-shadow-cull` | Disable shadow-caster culling (shadow pass draws all instances) |
| `--no-depth-prepass` | Skip the depth pre-pass (forward pass writes depth instead) |
| `--no-bloom` | Skip the bloom chain |
| `--single-threaded` | Record on one thread and disable job-system workers |
| `--renderdoc <path>` | Trigger an in-app RenderDoc capture of the final frame |
| `--pipeline-cache <path>` | Persist the Vulkan pipeline cache to disk between runs |
| `--help`, `-h` | Show usage |

## Docker

A multi-stage `Dockerfile` builds the renderer, runs unit tests and a lavapipe smoke test, and
produces a runtime image with the binary, shaders and assets (Ubuntu 24.04, non-root user).

```bash
docker build -t vulkan-renderer .

# Headless render using software Vulkan (lavapipe) — correctness only, works without a GPU
docker run --rm vulkan-renderer --headless --frames 3 --screenshot /tmp/out.png

# GPU passthrough — AMD/Intel (Mesa in the image talks to the DRM render node)
docker run --rm --device /dev/dri --group-add render vulkan-renderer \
    --headless --frames 3 --screenshot /tmp/out.png --stats

# GPU passthrough — NVIDIA (needs nvidia-container-toolkit / CDI on the host)
docker run --rm --device nvidia.com/gpu=all \
    -e NVIDIA_DRIVER_CAPABILITIES=graphics,utility,compute \
    vulkan-renderer --headless --frames 3 --screenshot /tmp/out.png --stats
```

With GPU passthrough the log shows `Using GPU 0: <GPU name>` instead of `llvmpipe` and `--stats`
reports real GPU frame timings. Verified with an NVIDIA GeForce RTX 3060 (driver 620.85.02,
`--device nvidia.com/gpu=all`, Docker 29 CDI).

## Tests

```bash
ctest --test-dir build --output-on-failure
```

`vr_tests` covers Vulkan clip conventions and frustum/AABB/shadow-fit math (including
shadow-frustum culling), render-graph topological sorting and barrier generation, pipeline-cache
blob validation, CLI parsing, and the job system. GPU-side
verification uses validation layers (clean on NVIDIA and lavapipe), the headless smoke test,
and screenshot comparison across the GPU-cull, CPU-cull, and single-threaded paths. CI also
builds the `linux-asan` preset (Clang AddressSanitizer + UndefinedBehaviorSanitizer) and runs
the unit tests and headless smoke test under it.

## Performance

Measured on an NVIDIA GeForce RTX 3060 (driver 620.85.02, Vulkan 1.4.357), 1280×720, Release
build, 120 measured frames after 30 warmup frames:

| Configuration | Scene instances | Visible | GPU frame avg | p95 | CPU frame avg | FPS |
|---|---:|---:|---:|---:|---:|---:|
| Baseline (GPU cull, shadow cull, depth pre-pass, bloom) | 553 | 487 | 2.584 ms | 3.021 ms | 0.132 ms | 387 |
| `--no-depth-prepass` | 553 | 487 | 1.893 ms | 2.247 ms | 0.122 ms | 528 |
| `--no-bloom` | 553 | 487 | 2.450 ms | 2.783 ms | 0.091 ms | 408 |
| `--no-gpu-cull` | 553 | 487 | 2.480 ms | 2.809 ms | 0.147 ms | 403 |
| `--single-threaded` | 553 | 487 | 2.513 ms | 2.878 ms | 0.086 ms | 398 |
| Baseline | 4137 | 3578 | 17.852 ms | 18.337 ms | 0.185 ms | 56 |
| `--no-gpu-cull` | 4137 | 3578 | 17.655 ms | 17.973 ms | 0.206 ms | 57 |
| `--no-depth-prepass` | 4137 | 3578 | 12.556 ms | 12.668 ms | 0.128 ms | 80 |
| `--no-bloom` | 4137 | 3578 | 17.967 ms | 18.574 ms | 0.170 ms | 56 |
| `--single-threaded` | 4137 | 3578 | 17.500 ms | 17.747 ms | 0.106 ms | 57 |
| `--scene wide` (shadow casters 795/4137) | 4137 | 1395 | 5.823 ms | 6.059 ms | 0.119 ms | 172 |
| `--scene wide --no-shadow-cull` (4137/4137) | 4137 | 1395 | 8.085 ms | 8.256 ms | 0.123 ms | 124 |

Full context, pass breakdowns, exact commands, and analysis (including the measured negative
results for the depth pre-pass on the geometry-heavy demo scenes and for parallel recording
overhead at this pass count, and the shadow-caster culling measurements on the wide scene)
are in [`docs/BENCHMARKING.md`](docs/BENCHMARKING.md).
Lavapipe runs are correctness/smoke tests only and are not reported as GPU performance.

## Documentation

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — render graph, passes, barriers, threading,
  data flow and design rationale.
- [`docs/BENCHMARKING.md`](docs/BENCHMARKING.md) — methodology, measured tables, analysis.
- [`docs/RENDERDOC.md`](docs/RENDERDOC.md) — capture workflow and what to inspect.
- [`docs/PLAN.md`](docs/PLAN.md) — development plan and scope.
- [`CONTRIBUTING.md`](CONTRIBUTING.md) — contribution guide: setup, commit conventions, definition of done.
- [`AGENTS.md`](AGENTS.md) — contributor/agent conventions.

## Repository layout

```
src/app/        Application loop, window/input, CLI entry
src/core/       VulkanContext, Swapchain, GpuAllocator (VMA), pipelines, pipeline cache, debug utils
src/gfx/        RenderGraph, TransientPool, GpuTimer, synchronization helpers
src/renderer/   Renderer, FrameSlot resources, pipelines, all passes
src/scene/      Procedural meshes/textures, glTF loader, demo scene
src/math/       Camera, Frustum, Aabb, directional shadow fit
src/jobs/       JobSystem thread pool / parallelFor
src/profiling/  BenchmarkRunner (percentiles, CSV)
src/util/       Logging, CLI parsing, file/PNG IO, RenderDoc capture helper
shaders/        HLSL sources + common headers; shaders/compiled/ has committed SPIR-V
tests/          Unit tests (math, render graph, pipeline cache, CLI, job system)
assets/         Robot-head glTF asset + LICENSE attribution
docs/           PLAN, ARCHITECTURE, BENCHMARKING, RENDERDOC, screenshots
scripts/        Benchmark matrix helpers and release install scripts (.sh/.ps1)
```

## Limitations & future work

Honest status of what is **not** implemented (also see `docs/PLAN.md`):

- No MSAA (single-sample rendering), no alpha blending/transparency, no material animations.
- Single directional shadow cascade (no cascaded shadow maps; no spot-light shadows).
- The glTF loader imports static triangle geometry (positions, normals, UVs, node transforms);
  glTF materials/textures, skinning and animations are not imported. The demo scene assigns
  its own procedural PBR materials, and scene layout is built in code (no scene file format
  yet).
- The transient pool reuses images across frames and identical-description resources, but does
  not yet alias different formats/extents within a frame.
- Shadow-caster culling uses a fixed orthographic fit for the single directional light; every
  instance of the `demo` scene lies inside the shadow box. The `wide` preset is a synthetic
  stress scene where the shadow map intentionally covers only the central arena (outer
  instances are unshadowed).
- Depth pre-pass is measured slower than disabling it on the included geometry-heavy scenes;
  it remains implemented and toggleable for benchmark comparison.
- Parallel command-buffer recording and job-system CPU culling are implemented and measured,
  but at this pass count/instance count their synchronization overhead exceeds the small
  parallel gains; see `docs/BENCHMARKING.md`.
- No engine abstraction layer, editor, scripting, audio, or asset cooker — the project stays
  close to raw Vulkan on purpose.

## Assets & licenses

- `assets/models/part_head.glb` comes from the Godot Engine TPS demo, © 2018 Juan Linietsky
  and Fernando Miguel Calabró, licensed under CC-BY 3.0. Full attribution and license copy are
  in [`assets/LICENSES/`](assets/LICENSES/).
- Vendored third-party libraries (volk, VMA, cgltf, GLM, stb, RenderDoc app header) and their
  licenses are documented in [`third_party/README.md`](third_party/README.md). GLFW is fetched
  at configure time (zlib/libpng license).
- All other code, shaders, procedural textures and geometry in this repository are original.

## License

MIT — see [`LICENSE`](LICENSE).
