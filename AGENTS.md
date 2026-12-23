# Agent Notes — vulkan-renderer

`vulkan-renderer` is a public, from-scratch **C++20 / Vulkan 1.3** real-time renderer built as
a graphics programming portfolio project. It demonstrates explicit modern-API rendering: a
render graph with automatic synchronization, forward+ PBR lighting, shadow mapping, HDR
post-processing, compute-driven culling, multithreaded command recording, and built-in
CPU/GPU profiling with a benchmark mode.

The full development plan — scope, architecture, module responsibilities, pass order, CLI
flags, and milestones — lives in [`docs/PLAN.md`](docs/PLAN.md). Read it before making
structural changes; it is the source of truth for scope.

## Platform & build expectations

- **Linux (primary) and Windows** must both build and run. Keep the project
  container-agnostic: no machine-specific or environment-specific assumptions in code, CMake,
  or docs.
- Requires a Vulkan 1.3-capable GPU/driver to run. Headless/offscreen mode must work with a
  software Vulkan driver (Mesa lavapipe) for CI smoke tests; never present software-rendering
  results as GPU performance.
- Dependencies: GLFW via CMake `FetchContent` (pinned tag) with `find_package` fallback;
  Vulkan headers from the system/SDK or a pinned `FetchContent` fallback; volk, VMA,
  stb_image, stb_image_write, cgltf, and GLM vendored in `third_party/` with their license
  files. No git submodules. Do not modify vendored code; update via a clear vendoring commit
  with upstream version/license noted.
- Shaders: HLSL compiled to SPIR-V with DXC; committed SPIR-V lives in `shaders/compiled/`
  and is the default runtime source. Rebuilding shaders via CMake is optional and requires
  DXC.
- CMake + Ninja, C++20, warnings-as-errors; `vr` static library, `vulkan_renderer`
  executable, `vr_tests` tests registered with CTest.
- Do not commit build outputs (`build/`, binaries, caches, captures). Committed precompiled
  `.spv` shaders are the only intentional binary artifacts.

## Setup and commands

Install the toolchain per your distribution/OS (C++20 compiler, CMake, Ninja, Vulkan
headers/loader, optional validation layers and DXC, GLFW build dependencies). Then:

```bash
# Configure / build (Linux presets use Clang; linux-gcc-release for GCC parity)
cmake --preset linux-debug
cmake --build --preset linux-debug
cmake --preset linux-release && cmake --build --preset linux-release
cmake --preset linux-asan && cmake --build --preset linux-asan   # Clang ASan + UBSan

# Tests
ctest --test-dir build --output-on-failure

# Headless render + PNG screenshot (works without a display)
./build/vulkan_renderer --headless --screenshot out.png --frames 3

# Force software Vulkan (lavapipe) for CI-style smoke tests
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
    ./build/vulkan_renderer --headless --screenshot out.png --frames 3

# Formatting / lint (git hooks run these automatically)
pre-commit run --all-files

# Equivalent developer shortcuts (see Justfile)
just build        # configure + build linux-debug
just test         # build + CTest
just screenshot   # headless render to out.png
just smoke        # CTest + lavapipe headless smoke test
just bench        # release build + headless benchmark
just lint         # pre-commit run --all-files
```

Toolchain matrix: Clang is the primary Linux development compiler (sanitizer builds), GCC
is validated for parity/CI, and MSVC is the Windows compiler. Pair POSIX `.sh` and PowerShell
`.ps1` helper scripts in `scripts/` (see `scripts/README.md`); prefer CMake targets or `just`
recipes when a script is not genuinely needed. Docker and the dev container are for
build/test/headless rendering only — windowed mode runs natively (see `docs/PLAN.md`).

Run focused tests while iterating; run the unit tests and the headless smoke test before
considering a change done. Never bypass git hooks (`--no-verify`).

## Repository structure

```
src/app/          Application loop, GLFW window, camera controller, CLI
src/core/         VulkanContext, Swapchain, GpuAllocator (VMA), pipelines, descriptors, debug utils
src/gfx/          RenderGraph, transient pool, barriers, command-buffer helpers, GpuTimer
src/renderer/     Renderer + passes (shadow, light cull, depth prepass, mesh cull, PBR, bloom, tonemap)
src/scene/        Mesh, Material, Texture, glTF loader, demo scene
src/math/         Camera, frustum, AABB, shadow-fit helpers, camera controller
src/jobs/         JobSystem (thread pool, futures, parallelFor)
src/profiling/    FrameStats, BenchmarkRunner, CSV output
src/util/         Logging, file IO, PNG writer, CLI flags
shaders/          HLSL sources + common headers; shaders/compiled/ has committed SPIR-V
tests/            Unit tests (math, render graph, job system)
assets/           Self-authored or licensed assets + assets/LICENSES/ attribution
docs/             PLAN.md, ARCHITECTURE.md, BENCHMARKING.md, RENDERDOC.md, images
```

## Working conventions

- Work in small, coherent, self-contained commits using
  [Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/) subjects
  (`type(scope): summary`); keep unrelated changes out. Every commit should build and pass
  tests. See `CONTRIBUTING.md`.
- Keep the implementation within the agreed scope in `docs/PLAN.md`. Check before taking on
  stretch goals or changing architecture.
- Leave the tree in a working state: format, tests, and the headless smoke test pass before
  you consider a change done.
- Prefer the smallest complete change that solves the task; do not add speculative
  abstractions, dead code, or unused options.
- Update documentation with the code: architectural decisions in `docs/ARCHITECTURE.md`,
  benchmark methodology/results in `docs/BENCHMARKING.md`, capture workflows in
  `docs/RENDERDOC.md`. Keep README accurate about implemented vs. planned features.
- Follow the committed `.clang-format`, `.clang-tidy`, and `.editorconfig` (4 spaces, LF, 120
  columns). No tabs.

## Code quality

- Write self-documenting code: clear names, small focused functions and modules. Comments
  should explain **why** (constraints, invariants, non-obvious synchronization or math), never
  restate what the code does. Do not comment obvious operations, getters, or constructors.
- Use RAII for Vulkan handles, GPU resources, and file/OS resources. Never leak or silently
  ignore a `VkResult`: use the project's checked helpers or explicit error handling. Fail
  fast with a clear message on unrecoverable initialization errors.
- Prefer standard containers, `std::span`, `std::string_view`, `std::filesystem`, and
  `std::unique_ptr`; avoid raw `new`/`delete` and owning raw pointers. Prefer value semantics
  and `const` correctness.
- Booleans should default to false rather than becoming tri-state options. Don't make things
  optional that don't need to be.
- Keep logging purposeful: errors and important lifecycle events, no debug spam left behind.
- Portability: avoid POSIX-only or compiler-specific constructs without `#ifdef` guards and a
  Windows equivalent; never hardcode `/`-only path assumptions, home directories, or
  machine-specific paths.

## Vulkan & rendering rules

- Stay close to the native Vulkan API: no engine-style abstraction layer hiding barriers,
  layouts, or pipeline state. Explicit synchronization via `synchronization2`; dynamic
  rendering instead of legacy render passes/framebuffers.
- Passes declare resource reads/writes to the render graph; the graph owns layout transitions
  and barriers. Do not insert ad-hoc barriers outside the graph unless documented.
- Name Vulkan objects and tag passes/resources with debug labels (`VK_EXT_debug_utils`).
  Validation layers must run clean — investigate every error/warning rather than suppressing.
- Keep resource lifetimes and frame-in-flight ownership obvious; double-buffer anything
  written by the GPU while in flight.
- Shaders (HLSL): explicit `[[vk::binding(binding, set)]]` and `[[vk::push_constant]]`;
  shared constants/math in `shaders/common/`; no magic binding numbers duplicated between C++
  and HLSL. Recompile and commit updated `shaders/compiled/*.spv` with any shader change.
- Threading: job-system tasks must not touch shared mutable state without synchronization;
  GPU object creation stays on the main thread. Keep task graphs deterministic and testable.

## Testing

- Add/extend unit tests in `tests/` for pure logic: math conventions (Vulkan 0..1 depth,
  handedness, frustum extraction), render-graph ordering/barriers, job system, CLI parsing.
- Test behavior and contracts, not implementation internals. Prefer the cheapest layer that
  can catch the failure; keep tests deterministic and fast.
- When fixing a bug, extend an existing test before adding a new one. When behavior changes,
  update or delete stale tests rather than bending them.
- Never hide flakes with retries or relaxed assertions — fix the root cause.
- GPU-side verification: validation layers clean + headless smoke test + non-trivial PNG
  screenshot checks. Keep CI on lavapipe for correctness only.

## Benchmarks & truthfulness

- Report only measurements actually produced by the project, and always state the hardware,
  driver, API version, resolution, scene/instance count, and settings alongside them.
- Never present software-rendering (lavapipe/llvmpipe) results as GPU performance; label them
  as correctness/smoke-test runs.
- Do not fake benchmarks, skip correctness checks, or describe features that are not
  implemented and tested. Incomplete or experimental features must be clearly marked in the
  README and docs.
- Benchmark toggles (`--no-gpu-cull`, `--no-shadow-cull`, `--no-depth-prepass`,
  `--single-threaded`, `--no-bloom`) must produce honest, reproducible before/after
  comparisons. Record the exact command and environment with each result.

## Assets & licenses

- Third-party assets are allowed only with a compatible license (CC0 or CC-BY with
  attribution); record attribution under `assets/LICENSES/` and keep assets trimmed.
- Do not add copyrighted assets, copied engine/tutorial code, or code of unclear provenance.

## Public repository boundary

- Everything committed here is public. Never commit personal data, credentials, private
  paths or notes, internal hosts, employer/client details, or machine-specific setup.
- Use generic example values (`example.com`, `example.org`) in docs, tests, and comments.
- Docs and code must read as a standalone graphics project; no references to private
  planning or application materials.

## Never

- Never bypass pre-commit hooks or skip formatting/lint checks.
- Never commit build outputs, binaries, caches, captures, or secrets (compiled `.spv` shaders
  are the only exception).
- Never fabricate metrics, test output, screenshots, or feature claims.
- Never suppress Vulkan validation errors to make a test pass.
- Never add a git remote or push; publication is handled separately.
- Never leave `TODO`/placeholder markers or dead code in public docs or finished features.

## Current state

- Core renderer implemented: render graph, forward+ PBR, shadow map, GPU culling/indirect
  draws (camera + shadow-caster culling with `--no-shadow-cull` and the `wide` scene preset),
  bloom/tonemap, windowed + headless modes, optional persistent pipeline cache, benchmark
  mode, profiling, tests, CI, Docker/devcontainer, a tag-triggered release workflow for
  prebuilt Linux/Windows archives with `scripts/install.sh`/`install.ps1`, and documentation
  (`docs/ARCHITECTURE.md`, `docs/BENCHMARKING.md`, `docs/RENDERDOC.md`, `README.md`).
- Verification loop: `ctest --test-dir build --output-on-failure`, the headless smoke test
  (NVIDIA and lavapipe), validation layers clean, and `pre-commit run --all-files`.
- Known limitations and measured trade-offs are listed in `README.md` and
  `docs/BENCHMARKING.md`; keep those documents accurate when changing behaviour.
