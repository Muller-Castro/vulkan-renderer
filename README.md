# vulkan-renderer

A from-scratch **C++20 / Vulkan 1.3** real-time renderer: render graph with automatic
synchronization, forward+ PBR lighting, shadow mapping, HDR post-processing, compute-driven
culling, multithreaded command recording, and built-in CPU/GPU profiling with a benchmark
mode.

> **Status:** under active development. The full development plan, architecture, milestones,
> and CLI design live in [`docs/PLAN.md`](docs/PLAN.md).

## Platforms

- **Linux (primary)** and **Windows** native builds.
- Requires a Vulkan 1.3-capable GPU and driver. A software Vulkan driver (Mesa lavapipe) can
  be used for headless correctness/smoke tests.

## Docker and dev containers

The `Dockerfile` and `.devcontainer/` setup provide a reproducible **build, test, and
headless-render** environment (also used by CI). They are not the primary way to run the
interactive renderer:

- Run the **windowed renderer natively** on Linux or Windows with a real GPU.
- Inside a container, use `--headless` for screenshots, benchmarks, and smoke tests. Lavapipe
  works everywhere (software rendering — correctness only); on Linux hosts a GPU can be
  passed through with `--device /dev/dri` (plus `nvidia-container-toolkit` for NVIDIA).
- Windowed output inside Docker or Dev Containers requires forwarding an X11/Wayland display
  socket and GPU device and is not a supported workflow. Docker Desktop on Windows/macOS does
  not provide Vulkan GPU passthrough.
- The dev container is intended for editing, building, debugging, unit tests, and headless
  runs.

## License

MIT — see [`LICENSE`](LICENSE).
