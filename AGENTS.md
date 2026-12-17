# Agent Notes — vulkan-renderer

This repository is a public, from-scratch **C++20 / Vulkan 1.3** real-time renderer built as a
graphics programming portfolio project. It aims to demonstrate explicit modern-API rendering:
a render graph with automatic synchronization, forward+ PBR lighting, shadow mapping, HDR
post-processing, compute-driven culling, multithreaded command recording, and built-in
CPU/GPU profiling with a benchmark mode.

The full development plan, module responsibilities, pass order, CLI flags, and milestones live
in [`docs/PLAN.md`](docs/PLAN.md). Read it before making structural changes.

## Platform & build expectations

- **Linux (primary) and Windows** must both build and run. Keep the project container-agnostic:
  no machine-specific or environment-specific assumptions in code, CMake, or docs.
- Requires a Vulkan 1.3-capable GPU/driver to run. Headless/offscreen mode must work with a
  software Vulkan driver (Mesa lavapipe) for CI smoke tests.
- Dependencies: GLFW via CMake `FetchContent` (pinned tag) with `find_package` fallback;
  volk, VMA, stb_image, stb_image_write, cgltf, and GLM vendored in `third_party/` with their
  license files. No git submodules.
- Shaders: HLSL compiled to SPIR-V with DXC; committed SPIR-V lives in `shaders/compiled/` and
  is the default runtime source. Rebuilding shaders via CMake is optional and requires DXC.
- CMake + Ninja, C++20, warnings-as-errors; `vr` static library, `vulkan_renderer` executable,
  `vr_tests` tests registered with CTest.
- Do not commit build outputs (`build/`, binaries, caches, captures). Committed precompiled
  `.spv` shaders are the only intentional binary artifacts.

## Truthfulness rules

- Report only measurements that were actually produced by this project, and always state the
  hardware, driver, API version, resolution, and settings alongside them.
- Never present software-rendering (lavapipe/llvmpipe) results as GPU performance; label them
  as correctness/smoke-test runs.
- Do not fake benchmarks, skip correctness checks, or describe features that are not actually
  implemented and tested. Incomplete or experimental features must be clearly marked in the
  README and docs.
- Keep documentation and code accurate to what is in the tree; update docs when behaviour or
  measurements change.

## Working conventions

- Commit in coherent, self-contained steps with clear messages; keep unrelated changes out.
- Keep code readable, documented, and justified: explicit synchronization, named resources,
  debug labels on Vulkan objects and render-graph passes.
- Follow the committed `.clang-format` (4 spaces, consistent with existing files).
- Handle Vulkan errors with checked helpers/via RAII wrappers; avoid silent failures.
- Prefer small, testable modules. Add/extend unit tests in `tests/` for pure logic such as
  math conventions, render-graph ordering/barriers, and the job system.
- Document new architectural decisions in `docs/ARCHITECTURE.md`, benchmarks and methodology
  in `docs/BENCHMARKING.md`, and capture workflows in `docs/RENDERDOC.md`.
- Run the unit tests and the headless smoke test before considering a change done:
  - `cmake --preset <preset>` / `cmake --build --preset <preset>`
  - `ctest --test-dir build --output-on-failure`
  - `vulkan_renderer --headless --screenshot out.png --frames 3`
- Third-party assets are allowed only with a compatible license (CC0 or CC-BY with
  attribution); record attribution under `assets/LICENSES/`. Do not add copyrighted assets.
- Do not add a git remote or push; publication is handled separately.

## Scope summary

- **Core:** native Vulkan 1.3 (synchronization2, dynamic rendering, explicit barriers),
  render graph, forward+ PBR + shadow map + bloom/tonemap, glTF assets, HLSL→SPIR-V via DXC,
  compute light culling, GPU mesh culling + indirect draws, job system + parallel command
  recording, GPU timestamp queries + benchmark mode, RenderDoc guidance, CMake, headless
  lavapipe CI smoke test, README and MIT LICENSE.
- **Stretch (only after core is solid):** GPU-culling refinements, multithreaded recording
  tuning, transient resource aliasing metric, extended scene/asset formats, optional MSAA.
- **Non-goals:** game, editor, scripting, asset cooker, cross-API abstraction layer.

## Current state

- Repository scaffolded with docs, license, and planning (`docs/PLAN.md`); no application code
  yet.
- Next: toolchain/dependency setup, CMake skeleton, then milestones in `docs/PLAN.md`.
