# Vulkan Renderer — Development Plan

## Overview

`vulkan-renderer` is a from-scratch **C++20 / Vulkan 1.3** real-time renderer. It is built to
demonstrate explicit, modern graphics-API work: a render graph with automatic synchronization,
forward+ physically based rendering, shadow mapping, HDR post-processing, compute-driven culling,
multithreaded command recording, and built-in CPU/GPU profiling with a benchmark mode.

**Target platforms:** Linux (primary) and Windows. The project requires a Vulkan 1.3 capable
GPU and driver; any conformant implementation should work. A software Vulkan driver (Mesa
lavapipe) is supported for headless runs and CI smoke tests — software-rendering results are
correctness/validation checks only and are never reported as GPU performance.

The repository is container-agnostic and self-contained: standard CMake build, no hard-coded
machine paths, and no requirement to run inside any particular environment.

### Docker and dev containers

The `Dockerfile`, `.dockerignore`, and `.devcontainer/` configuration provide a reproducible
**build, test, and headless-render** environment (also used by CI): toolchain, Vulkan
headers/validation layers, DXC, lavapipe, and GLFW build dependencies. They are not the
primary way to run windowed mode:

- **Native builds on Linux and Windows** are the intended way to run the interactive renderer
  with a real GPU and a window.
- **Inside a container**, `--headless` (screenshots, benchmarks, smoke tests) works without a
  display server. Lavapipe (software Vulkan) works everywhere for correctness checks; on
  Linux hosts a hardware GPU can be passed through for headless GPU runs (`--device /dev/dri
  --group-add render` for AMD/Intel Mesa; `--device nvidia.com/gpu=all` with
  `nvidia-container-toolkit`/CDI for NVIDIA).
- **Windowed output inside Docker / Dev Containers** would require forwarding an X11 or
  Wayland display socket together with the GPU device; this is fragile and not a supported
  workflow. Docker Desktop on Windows/macOS does not provide Vulkan GPU passthrough.
- The dev container is intended for editing, building, debugging, unit tests, and headless
  runs — not for presenting the render window.

---

## Scope

### Core (must ship)

- **Vulkan 1.3 foundation:** instance/device/queues, validation layers (optional), dynamic
  rendering, synchronization2 barriers, explicit memory management via VMA.
- **Window + swapchain** through GLFW (`GLFW_NO_API`), with a **headless/offscreen mode** that
  renders to an offscreen target and writes a PNG screenshot (used by CI and `--screenshot`).
- **Render graph:** passes declare reads/writes with usage and layout; dependency inference and
  topological ordering; automatic synchronization2 image/buffer barriers; transient image pool;
  per-pass debug labels; graph compile logic covered by unit tests.
- **Rendering pipeline (Forward+):**
  1. GPU mesh-culling compute passes (camera frustum → visible instance list + indirect
     commands; shadow frustum → shadow-caster list + shadow indirect commands).
  2. Directional shadow map pass (depth-only, PCF, drawn from the culled shadow casters).
  3. Tile-based light-culling compute pass (per-tile visible light lists, bounded light count).
  4. Depth pre-pass.
  5. Forward PBR pass (metallic-roughness, normal mapping, tile light iteration, HDR RGBA16F).
  6. Bloom (threshold + downsample/upsample chain).
  7. Tonemap (exposure + ACES-style curve) to swapchain or offscreen target.
- **Camera & 3D math:** GLM for primitives; own math module for camera projection (Vulkan clip
  conventions), frustum extraction and AABB intersection, directional shadow-fit matrix, and
  orbit/fly camera controller, with unit tests.
- **Scene & assets:** glTF 2.0 static mesh loader (cgltf) for geometry, procedural PBR
  textures and primitives generated in code, demo scene with configurable instance counts
  built in code for reliability. Third-party assets only with compatible licenses and attribution
  (CC0 or CC-BY with attribution page).
- **Shaders:** HLSL compiled to SPIR-V with DXC (Vulkan bindings declared explicitly). Compiled
  SPIR-V is committed under `shaders/compiled/` so running the renderer requires no shader
  toolchain; rebuilding shaders with DXC is an optional CMake step.
- **Multithreading:** small job system (thread pool, futures, `parallelFor`); optional
  parallel command-buffer recording (one primary command buffer per pass, submitted in order)
  and CPU reference path for culling comparison.
- **Performance instrumentation:** CPU stage timings, GPU timestamp queries per pass and per
  frame, benchmark CLI producing console summary (avg/min/max/p50/p95/p99) and CSV, plus
  feature toggles for before/after measurements (`--no-gpu-cull`, `--no-shadow-cull`,
  `--no-depth-prepass`, `--single-threaded`, `--no-bloom`).
- **Tooling & docs:** CMake presets, warnings-as-errors, unit tests via CTest, GitHub Actions CI
  (Linux build + lavapipe headless smoke test, Windows MSVC build), README with build/run
  instructions, architecture documentation, benchmark methodology and measured results with
  stated hardware/driver/API/resolution, RenderDoc capture instructions, screenshots.
- **License:** MIT.

### Stretch goals (priority order, only after core is solid)

1. Compute mesh culling refinements / indirect draw count (`vkCmdDrawIndexedIndirect`).
2. Multithreaded command recording / job system optimizations.
3. Render-graph transient resource aliasing with measured memory savings.
4. glTF/OBJ scene-file support (if assets need it) or additional scene definitions.
5. Optional 4x MSAA.

### Non-goals

- No full game, editor, scripting language, asset cooker, netcode, or cross-API abstraction layer.
- No copied engine/tutorial code and no copyrighted assets.
- No claims of features or measurements that are not implemented and verified.

---

## Key decisions

| Area | Decision | Rationale |
|---|---|---|
| Language / API | C++20, Vulkan 1.3 | Explicit modern API, sync2 + dynamic rendering |
| Build system | CMake + Ninja + `CMakePresets.json` | Industry standard, first-class MSVC/Windows, FetchContent, CTest, `compile_commands.json` |
| Compilers | Clang (primary Linux dev), GCC (CI parity), MSVC (Windows) | Broad compiler coverage; sanitizer-friendly Clang; MSVC required on Windows |
| Formatting / analysis | `.clang-format`, `.clang-tidy`, `.clangd`, `.editorconfig`, pre-commit | Enforced consistently via git hooks and CI static checks |
| Windowing | GLFW 3.5.1 (`GLFW_NO_API`), FetchContent pinned tag | Standard, lightweight, Win32 + Wayland/X11, easy headless |
| Vulkan loading | volk (vendored) | Dynamic loading; no SDK needed to run on Windows/Linux |
| GPU memory | VMA (vendored) | Industry-standard allocator; keeps focus on rendering |
| Math | GLM (vendored headers) + own `math/` helpers | Reliable primitives + demonstrable 3D-math ownership |
| Other deps | stb_image, stb_image_write, cgltf (vendored) | Minimal, permissive, single-header |
| Shader language | HLSL → SPIR-V via DXC | HLSL is the common shading language; DXC is the current toolchain |
| Shader delivery | Precompiled `.spv` committed; optional rebuild | Recruiter/user can run with no shader toolchain |
| Lighting | Forward+ (tiled light culling) | Modern, visually strong, natural compute usage, simple barriers |
| Assets | glTF path via cgltf; CC0/CC-BY assets or procedural | Asset-pipeline relevance; license-clean |
| Pipelines | Dynamic rendering | No legacy render-pass/framebuffer objects |
| Sync | synchronization2 barriers via render graph | Explicit minimal stage/access masks, automatic layout transitions |
| CI | GitHub Actions (free tier) | Linux build + lavapipe smoke; Windows MSVC build |
| Tabs vs spaces | 4 spaces, `.clang-format` committed (120 columns, LF) | Consistent style |
| Error handling | Fatal errors via checked helpers/asserts; RAII Vulkan wrappers | Simple, explicit lifecycle |
| Benchmarking | Headless offscreen, vsync-independent, GPU timestamps + CPU wall time | Reproducible; state hardware/driver honestly |
| Dev commands | `Justfile` recipes over CMake presets; helper scripts in `scripts/` | Ergonomic, consistent Linux/Windows commands |

Dependencies policy: no git submodules. Tiny/single-header libraries are vendored under
`third_party/<lib>/` with their license files; GLFW is fetched via CMake `FetchContent` pinned
to tag 3.5.1 with a `find_package(glfw3 3.5)` fallback.

---

## Repository layout

```
vulkan-renderer/
├── CMakeLists.txt
├── CMakePresets.json
├── Justfile                      # developer commands over the presets
├── Dockerfile / .dockerignore    # reproducible build + headless runtime image
├── .devcontainer/                # dev container (Dockerfile + devcontainer.json)
├── AGENTS.md / CLAUDE.md / .goosehints   # agent instructions (point at AGENTS.md)
├── LICENSE
├── README.md
├── .clang-format / .clang-tidy / .clangd
├── .editorconfig / .gitattributes / .pre-commit-config.yaml
├── .github/
│   ├── workflows/ci.yml          # static checks + Linux/lavapipe + Windows builds
│   ├── ISSUE_TEMPLATE/           # bug report + feature request
│   ├── PULL_REQUEST_TEMPLATE.md
│   └── dependabot.yml            # weekly GitHub Actions updates
├── cmake/
│   ├── CompileShaders.cmake      # HLSL -> SPIR-V via DXC (optional rebuild target)
│   └── Dependencies.cmake        # GLFW FetchContent, vendored libs
├── third_party/                  # vendored libs + their LICENSE files
├── docs/
│   ├── PLAN.md                   # this file
│   ├── ARCHITECTURE.md           # render graph, passes, barriers, design rationale
│   ├── BENCHMARKING.md           # methodology + measured results
│   ├── RENDERDOC.md              # capture instructions
│   └── images/                   # screenshots, diagrams
├── assets/
│   ├── models/  textures/  scenes/
│   └── LICENSES/                 # third-party asset attribution
├── scripts/                      # .sh/.ps1 helpers (+ README.md conventions)
├── shaders/
│   ├── common/                   # shared HLSL headers: bindings, PBR, shadow sampling
│   ├── *.hlsl                    # shadow, depth_prepass, forward_pbr, light_culling.comp,
│   │                             #   mesh_culling.comp, bloom_*, tonemap
│   └── compiled/                 # committed SPIR-V
├── src/
│   ├── main.cpp                  # CLI parsing + entry
│   ├── app/                      # Application loop, Window (GLFW), CameraController, CLI
│   ├── core/                     # VulkanContext, Swapchain, GpuAllocator (VMA),
│   │                             #   DescriptorAllocator, PipelineBuilder, ShaderModule, DebugUtils
│   ├── math/                     # Camera, Frustum, Aabb, shadow fit, quaternion helpers
│   ├── gfx/                      # RenderGraph, TransientPool, Barriers, CommandBuffer utils, GpuTimer
│   ├── renderer/                 # Renderer + passes: Shadow, LightCull, DepthPrepass, MeshCull,
│   │                             #   ForwardPbr, Bloom, Tonemap; FrameResources
│   ├── scene/                    # Mesh, Material, Texture, GltfLoader, DemoScene/SceneBuilder
│   ├── jobs/                     # JobSystem (thread pool, futures, parallelFor)
│   ├── profiling/                # FrameStats, BenchmarkRunner, CSV output
│   └── util/                     # logging, file IO, PNG writer, CLI flags
├── tests/                        # assert-based unit tests (math, render graph, jobs)
└── tools/                        # small scripts (e.g., asset inspection) if needed
```

### Build targets

- `vr` — static library containing all engine code.
- `vulkan_renderer` — executable (`main.cpp`).
- `vr_tests` — unit tests registered with CTest.
- `shaders` — optional custom target to recompile HLSL → SPIR-V with DXC.
- Asset/shader files copied next to the executable at build time; runtime also falls back to
  the source tree path so the executable works from any working directory.

### Developer tooling & conventions

- **Build system:** CMake (not SCons). Presets (`linux-debug`, `linux-release`,
  `windows-msvc`) produce `build/` with the executable at `build/vulkan_renderer`; warnings
  are errors; `compile_commands.json` is exported for clangd/clang-tidy.
- **Compilers:** Clang is the primary Linux development compiler (sanitizer support); GCC is
  validated for parity/CI; MSVC builds on Windows. Portable C++20 only, with `#ifdef` guards
  for any platform-specific code.
- **Formatting / lint:** `.editorconfig` (4 spaces, LF, 120 columns, final newline);
  `.clang-format` (LLVM base, spaces, pointer-left); `.clang-tidy` selected checks; `.clangd`
  config. pre-commit hooks (run in git hooks and CI): file hygiene (shebangs, large files,
  merge conflicts, YAML, EOF, whitespace, LF), `clang-format`, `ruff` (check + format for
  Python), `shellcheck --severity=warning`, `codespell`. `third_party/`, `shaders/compiled/`,
  and binary assets are excluded from hooks. Never bypass with `--no-verify`.
- **Developer commands:** `Justfile` wraps the presets (`just build`, `release`, `test`, `run`,
  `screenshot`, `smoke`, `bench`, `shaders`, `hooks`, `format`, `lint`, `clean`).
- **Scripts:** POSIX `.sh` and PowerShell `.ps1` helpers live in `scripts/` (see
  `scripts/README.md`): paired where practical, path-agnostic, executable with shebang,
  shellcheck-clean, documented as added. Prefer CMake targets / `just` recipes when a script
  is not genuinely needed.
- **Containers:** `Dockerfile` builds and smoke-tests the renderer and ships a minimal
  runtime + lavapipe image for headless runs; `.dockerignore` excludes build artifacts, git
  metadata, and local-only files; `.devcontainer/` provides the same toolchain for VS Code.
  Windowed mode is run natively, not in containers.
- **GitHub metadata:** issue templates (bug/feature), PR template with verification checklist,
  dependabot for GitHub Actions. Planned CI conventions: minimal `permissions: contents:
  read`, PR concurrency cancellation, timeouts, pinned action SHAs, `persist-credentials:
  false`, separate static-checks job (pre-commit), Ubuntu build + CTest + lavapipe smoke, and
  Windows MSVC build + tests.
- **Commits:** small, coherent, imperative messages; each commit builds and passes tests;
  no build artifacts committed (precompiled `.spv` excepted).

---

## Module responsibilities

### `core/`

- `VulkanContext`: volk init, instance creation, optional validation/debug-utils, physical
  device selection (prefer discrete GPU; CLI override by name substring or index), logical
  device with enabled features (synchronization2, dynamic rendering, `multiDrawIndirect`,
  `shaderSampledImageArrayDynamicIndexing`), graphics/compute queue.
- `Window`: GLFW wrapper (`GLFW_NO_API`), surface creation for Wayland/X11/Windows, resize
  callbacks, mode switch for headless (no window/surface). Interactive camera input.
- `Swapchain`: surface format/present mode selection, image views, acquire/present, recreate.
  In headless mode replaced by a fixed-size offscreen color target.
- `GpuAllocator`: VMA wrapper; buffer/image creation helpers, staging uploads, image view
  helpers, mip generation via `vkCmdBlitImage`.
- `PipelineBuilder`, `ShaderModule`, `DescriptorAllocator`, `DebugUtils`: concise helpers with
  debug names on every object.

### `gfx/` — render graph

- Declares transient/imported images and buffers and passes; passes declare reads/writes with
  desired usage/layout/access/stage, and optionally color/depth attachments for dynamic
  rendering.
- `compile()`: reference counting for first/last use → topological order (Kahn;
  write-before-read/write ordering) → synchronization2 barrier schedule (image layout
  transitions + buffer memory barriers) → transient image allocation from a per-frame pool
  with non-overlapping reuse (peak-live vs requested bytes reported).
- `execute()`: emits barriers, debug labels and calls pass callbacks; supports single-CB
  serial execution and per-pass parallel recording.
- `GpuTimer`: timestamp query pools per frame-in-flight; per-pass begin/end writes; results
  read back after fence wait and converted with `timestampPeriod`.

### `renderer/`

- `Renderer` owns persistent resources (shadow map, instance/light buffers, light grid,
  indirect draw buffer, material textures, HDR/bloom targets, descriptor sets per frame slot)
  and builds the render graph each frame.
- Passes:
  - `ShadowPass`: orthographic light-space matrix fit to scene bounds, 2048² `D32_FLOAT`,
    PCF sampling.
  - `LightCullPass` (compute): per-tile (e.g., 16×16) light bounds test; compact per-tile
    light index lists; bounded per-tile count.
  - `DepthPrepass`: depth-only pipeline; forward pass uses `EQUAL` depth test with no writes.
  - `MeshCullPass` (compute): frustum test of instance bounds; atomic append to per-mesh
    visible list; writes `VkDrawIndexedIndirectCommand` instance counts; visible-count stats.
  - `ForwardPbrPass`: dynamic rendering into RGBA16F; vertex shader fetches instance from
    `visibleIndices[gl_InstanceIndex]` and reads instance SSBO; PBR direct lighting + shadow +
    tile lights; normal/Bloom inputs.
  - `BloomPass`: threshold + 5-level downsample/upsample chain.
  - `TonemapPass`: exposure + ACES curve; writes swapchain image or offscreen target.
- GPU-culling output and CPU-culling reference path share the same draw-data layout so
  `--no-gpu-cull` produces an apples-to-apples comparison.

### `scene/`

- Runtime data: `Mesh` (vertex/index buffers, AABB), `Material` (factors + texture indices),
  `Texture` (sRGB/linear formats, mips), `Instance` (transform, mesh/material id, bounds),
  `Light` (directional + point/spot), `Camera`.
- `GltfLoader` (cgltf): nodes/hierarchy transform flattening, primitives, materials, textures
  from embedded `.glb`/external files; recenter/scale into scene units.
- `DemoScene`: loads selected assets (or procedural primitives), scatters N instances in a
  grid with deterministic pseudo-random rotation/scale, adds colored point lights and a key
  directional light, fits camera; `--instances N` controls scale for benchmarks.

### `jobs/`

- Thread pool with `std::thread`, task queue, `submit`/futures, `parallelFor(count, grain, fn)`.
- Used for scene updates, CPU-culling baseline, and per-pass command-buffer recording.
- Correctness covered by unit tests (parallel sums, nested/parallel tasks).

### `profiling/`

- `FrameStats`: CPU timings per stage (scene update, culling, graph compile, recording,
  submit, wait) and GPU timestamps per pass + total.
- `BenchmarkRunner`: warmup frames, N measured frames, collects frame times; outputs console
  table (avg/min/max/p50/p95/p99, FPS) and CSV
  (`frame,cpu_ms,gpu_ms,visible_instances,shadow_casters,total_instances,<pass>_ms...`).
- Reports visible-instance, shadow-caster, transient pool, and VMA GPU memory stats
  (`--stats`).

### `app/` & CLI

Flags: `--headless`, `--benchmark`, `--frames N`, `--warmup N`, `--width`, `--height`,
`--vsync`, `--device <name|index>`, `--scene <demo|wide>`, `--instances N`, `--screenshot <path>`,
`--csv <path>`, `--renderdoc <path>`, `--pipeline-cache <path>`, `--validation`, `--stats`,
`--no-gpu-cull`, `--no-shadow-cull`, `--no-depth-prepass`, `--single-threaded`, `--no-bloom`,
`--help`.

Interactive controls: orbit camera (left-drag rotate, wheel zoom, WASD pan, Q/E height,
`R` reset, `Esc` quit). Screenshots and RenderDoc captures are triggered from the CLI.

---

## Render pass order & data flow (per frame)

1. **Scene update** (CPU): camera matrices, light list, instance transforms.
2. **Culling compute** (or CPU path with `--no-gpu-cull`): reset counters; camera mesh cull +
   indirect commands; shadow-caster cull against the light frustum + shadow indirect commands
   (omitted with `--no-shadow-cull`).
3. **Shadow pass**: depth-only directional shadow map (dynamic rendering; culled casters via
   shadow indirect draw, or all instances directly with `--no-shadow-cull`).
4. **Light culling compute**: build per-tile light lists from point lights + camera data.
5. **Depth prepass**: depth buffer from camera-visible instances.
6. **Forward PBR pass**: HDR RGBA16F; depth `EQUAL` read-only; tile light loop; shadow map.
7. **Bloom**: threshold + downsample/upsample chain (transient HDR mips).
8. **Tonemap**: exposure + ACES → swapchain image or offscreen RGBA8 target.
9. **Offscreen readback** (headless/screenshot): copy → staging buffer → PNG.

`vkQueueSubmit` batches the frame with binary semaphores for acquire/present and a fence per
frame-in-flight; 2 frames in flight. In headless/benchmark mode no swapchain is used; each
frame is fence-synchronized for timestamp readback.

---

## Shader pipeline

- HLSL files under `shaders/`, shared code in `shaders/common/`.
- Bindings declared explicitly with `[[vk::binding(binding, set)]]`; push constants with
  `[[vk::push_constant]]`. Descriptor sets: set 0 = per-frame globals (UBO + scene SSBOs);
  set 1 = pass resources (textures/samplers, intermediate images); set 2 = per-pass data as
  needed.
- Compiled with DXC: `dxc -T <vs_6_0|ps_6_0|cs_6_0> -E main -spirv -fspv-target-env=vulkan1.3`.
- Committed SPIR-V in `shaders/compiled/` is the default runtime source; `shaders` CMake target
  recompiles when DXC is found (Vulkan SDK on Windows: `%VULKAN_SDK%/Bin/dxc.exe`; Linux
  package or official release).

---

## Testing & CI

- **Unit tests (`vr_tests`, CTest):** math conventions (Vulkan 0..1 depth, frustum extraction
  vs known AABBs, shadow-fit matrix and shadow-frustum culling, quaternion/matrix equivalence),
  render-graph topological sort + barrier/dependency logic, pipeline-cache blob validation,
  CLI parsing, job system.
- **Headless smoke test:** `vulkan_renderer --headless --screenshot out.png --frames 3` under
  selected driver (lavapipe via `VK_ICD_FILENAMES`); verifies exit code, PNG output non-empty.
- **GitHub Actions:** `ubuntu-latest` job installs build deps + Mesa lavapipe, builds, runs
  unit tests + lavapipe smoke test; `windows-latest` job configures/builds with MSVC
  (warnings-as-errors) and runs unit tests.

---

## Implementation status

All core milestones below were implemented and verified (unit tests, validation layers clean on
NVIDIA and lavapipe, windowed and headless screenshots, benchmarks on the RTX 3060). Notable
actual outcomes and deviations from the original plan:

- Implemented: forward+ PBR with tiled compute light culling, 2048² PCF shadow map, GPU mesh
  culling (camera and shadow frusta) with indirect draws, optional shadow-caster culling
  (`--no-shadow-cull`) and `wide` scene preset, CPU-culling reference path, HDR bloom + ACES
  tonemap, render graph with topological sort/barriers/transient pool, parallel per-pass
  command recording via the job system, GPU timestamps + CPU frame timing + benchmark
  CSV/percentiles, RenderDoc in-app capture (`--renderdoc`), optional persistent Vulkan
  pipeline cache (`--pipeline-cache`), swapchain format/composite-alpha/present-mode fallbacks
  with `oldSwapchain` recreation, CMake presets (Clang/GCC/MSVC), CI workflow, unit tests,
  Docker/devcontainer, benchmark matrix scripts.
- Deviations / honest limitations: timeline semaphores are not used; the glTF loader imports
  static geometry only (procedural PBR materials are assigned by the demo scene); transient
  images are reused across frames by exact descriptor but not aliased across formats/extents;
  no MSAA; the depth pre-pass was measured slower than disabling it on the included
  geometry-heavy scenes; parallel command recording was measured slower than serial recording
  at this pass count; shadow-caster culling has no candidates in the default `demo` scene
  (benefit demonstrated on the `wide` preset). Details and measured numbers are in
  `docs/ARCHITECTURE.md` and `docs/BENCHMARKING.md`.

## Milestones

Compressed schedule (weekend implementation sprint; milestones reported as completed):

1. **Setup & first pixels** — toolchain verified; repo skeleton + CMake + vendored deps +
   GLFW; Vulkan instance/device; headless clear + PNG screenshot; lavapipe smoke test;
   validation layers active.
2. **Render graph** — graph compile/sort/barriers/transient pool + unit tests; swapchain
   windowed clear + headless clear both working.
3. **Real rendering** — math/camera/frustum; scene + glTF assets; shadow map; forward+ PBR
   with tiled light culling; depth prepass; HDR bloom + tonemap; screenshots.
4. **Optimization & profiling** — GPU timestamps, CPU timings, benchmark CLI/CSV; GPU mesh
   culling + indirect draws; parallel command-buffer recording; before/after measurements
   (GPU culling vs CPU, depth prepass on/off, MT recording on/off) recorded on the actual GPU.
5. **Polish & publish-ready** — RenderDoc capture/instructions; README, ARCHITECTURE,
   BENCHMARKING, RENDERDOC, screenshots; CI workflow; unit tests green; clean commits; final
   honesty/license/placeholder audit.

---

## Risks / items to confirm during implementation

- DXC availability and HLSL→SPIR-V binding semantics verified early with a minimal shader.
- Asset license/size check (Godot `tps-demo` vs Kenney CC0 vs procedural) before committing.
- RenderDoc usability in a headless/Wayland environment; document capture steps honestly.
- Keep repo size reasonable (assets trimmed, no binaries other than committed `.spv`).
