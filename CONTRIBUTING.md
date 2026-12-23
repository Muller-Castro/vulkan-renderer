# Contributing

Thanks for your interest in vulkan-renderer. This is a from-scratch C++20 / Vulkan 1.3
renderer that aims to stay close to the native API while remaining readable. Contributions
that keep it focused, correct, and honest are welcome.

## Before you start

- Read [`README.md`](README.md) for features, requirements, and build/run instructions.
- Skim [`docs/PLAN.md`](docs/PLAN.md) for scope, goals, and non-goals, and
  [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for how the renderer is put together.
- Check existing issues before opening a new one, and use the issue templates for bug reports
  and feature requests.

## Development setup

The build uses CMake + Ninja presets, with `just` shortcuts for the common commands (see the
[`Justfile`](Justfile) and the [Build section](README.md#build) of the README):

```bash
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --test-dir build --output-on-failure
pre-commit run --all-files

# Headless render and software-Vulkan smoke test
./build/vulkan_renderer --headless --screenshot out.png --frames 3
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
    ./build/vulkan_renderer --headless --screenshot out.png --frames 3
```

Windows uses the `windows-msvc` preset; see the README. `just build`, `just test`, `just smoke`
and `just lint` wrap the same commands.

## Definition of done

Before opening a pull request (or pushing to `main`), make sure:

- the tree builds cleanly (`-Werror` / `/WX`) with the presets you touched;
- unit tests and the headless smoke test pass;
- Vulkan validation layers run clean for rendering/synchronization changes (`--validation`),
  or any remaining message is explained;
- docs are updated: architecture in [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md),
  methodology and measured tables in [`docs/BENCHMARKING.md`](docs/BENCHMARKING.md), capture
  workflow in [`docs/RENDERDOC.md`](docs/RENDERDOC.md), and feature/limitation status in
  [`README.md`](README.md) and [`docs/PLAN.md`](docs/PLAN.md);
- benchmark numbers are measured on real hardware and reported with the hardware, driver,
  resolution, scene, and flags; software-rendering (lavapipe) runs are correctness checks
  only and are never reported as GPU performance.

## Commit conventions

Commits follow [Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/):

```
<type>(optional-scope): short lowercase summary
```

Common types are `feat`, `fix`, `docs`, `build`, `ci`, `perf`, `refactor`, `test`, and
`chore`. Keep commits small, coherent, and self-contained; each one should build and pass
tests. Avoid mixing unrelated changes. Put the "why" in the body when the subject alone is
not enough.

Examples:

```
feat(render-graph): add transient image pool
fix(scene): avoid pedestal overlap in the robot grid
docs(benchmark): refresh pipeline cache startup measurement
```

## Code and review guidelines

- Match the style in [`AGENTS.md`](AGENTS.md) and the committed `.clang-format`, `.clang-tidy`,
  and `.editorconfig` (4 spaces, LF, 120 columns, no tabs).
- Stay close to native Vulkan: explicit `synchronization2` barriers and dynamic rendering,
  with render-graph-declared resources rather than ad-hoc barriers. See the "Vulkan &
  rendering rules" section of [`AGENTS.md`](AGENTS.md).
- Tests should check behavior and contracts, not implementation details.
- AI-assisted contributions are welcome, but you are responsible for reviewing, testing, and
  standing behind the final code.

## Pull requests and bug reports

- Keep pull requests focused on one change and describe how you verified it (commands run,
  validation status, screenshots for rendering changes).
- For bugs, use the bug report template and include OS, GPU, Vulkan driver, the exact command
  line (flags, scene preset, resolution), and a screenshot or capture when rendering is wrong.
  A RenderDoc capture (see [`docs/RENDERDOC.md`](docs/RENDERDOC.md)) is especially helpful.
