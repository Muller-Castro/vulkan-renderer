# RenderDoc capture guide

`vulkan-renderer` supports RenderDoc captures in two ways:

1. **In-app API capture (`--renderdoc <template>`)** — the renderer dynamically looks up
   RenderDoc's in-app API when launched under RenderDoc and calls
   `StartFrameCapture`/`EndFrameCapture` around the final rendered frame. This works for both
   headless and windowed runs without needing an overlay hotkey.
2. **RenderDoc UI** — launch `renderdoc` (or `qrenderdoc`), launch the executable through it,
   and press **F12** to capture a frame interactively. Passes and resources carry debug-utils
   labels (`shadow_pass`, `mesh_cull`, `forward_pbr`, `bloom_down_*`, `tonemap`, …).

## Command-line captures

Use `-d "$(pwd)"` so relative paths in the arguments are resolved from the repository root
(without `-d`, `renderdoccmd` runs the executable with its own directory as the working
directory).

### Headless capture (no swapchain)

```bash
# Build first (any preset; Release recommended)
cmake --preset linux-release && cmake --build --preset linux-release

renderdoccmd capture -d "$(pwd)" -w ./build/vulkan_renderer \
    --headless --frames 3 --renderdoc out/captures/demo

# The renderer logs the exact capture path, e.g.:
# [info]  RenderDoc capture written: .../out/captures/demo_capture.rdc
```

### Windowed capture

```bash
renderdoccmd capture -d "$(pwd)" -w ./build/vulkan_renderer \
    --frames 3 --renderdoc out/captures/windowed
```

Normal Linux runs use Wayland when the session and driver provide it. RenderDoc 1.45's
Vulkan capture layer may expose only X11 surface extensions from instance enumeration, so the
renderer automatically detects the missing `VK_KHR_wayland_surface` extension and falls back
to X11/XWayland for the window (it logs `Wayland Vulkan surface extension unavailable;
falling back to X11/XWayland`). No environment override is required; the command above works
unchanged on a Wayland desktop.

### Verify a capture

```bash
renderdoccmd replay -l 1 out/captures/demo_capture.rdc
```

Capture files are large (around 20–23 MB for the demo frame at 1280×720) and are ignored by
`.gitignore` (`*.rdc`, `captures/`); keep them local or attach them to a release rather than
committing them.

## What was verified with this project

- RenderDoc 1.45 (`renderdoccmd` 1.45) on the RTX 3060 (driver 620.85.02, Vulkan 1.4.357):
  - headless capture with `--headless --frames 3 --renderdoc …` produced a valid capture
    (`demo_capture.rdc`, ~23 MB) that replayed successfully with `renderdoccmd replay -l 1`;
  - windowed capture on a Wayland desktop (automatic X11/XWayland fallback) produced a valid
    capture (~21 MB) that also replayed successfully.
- The in-app helper uses `third_party/renderdoc/renderdoc_app.h` (MIT, vendored with its
  license) and only loads it via `dlopen`/`GetModuleHandle`; when not running under RenderDoc
  the helper is a no-op and `--renderdoc` logs a warning.

## What to inspect in the capture

- **Render graph passes** — the debug-utils labels on command buffers should show:
  `reset_buffers`, `mesh_cull`, `build_indirect`, `shadow_cull`, `build_shadow_indirect`,
  `shadow_pass`, `light_cull`, `depth_prepass`, `forward_pbr`, `bloom_down_0..4`,
  `bloom_up_3..0`, `tonemap`, and `screenshot_copy` (when `--screenshot` is used). With
  `--no-gpu-cull` the culling compute labels disappear; with `--no-shadow-cull`,
  `shadow_cull` and `build_shadow_indirect` are omitted.
- **Shadow map** — a 2048×2048 `D32_SFLOAT` image; check the `shadow_pass` depth attachment
  and its transition to `SHADER_READ_ONLY_OPTIMAL` before `forward_pbr`.
- **Culling compute** — `mesh_cull` and `shadow_cull` dispatches (one thread per instance,
  atomic appends into separate camera-visible and shadow-caster index buffers) followed by
  `build_indirect` and `build_shadow_indirect` writing `VkDrawIndexedIndirectCommand`s.
- **Indirect draws** — a single `vkCmdDrawIndexedIndirect` per geometry pass covering all four
  meshes; compare the instance counts with the visible and shadow-caster counts reported by
  `--stats` (487 of 553 visible by default, 3578 of 4137 with `--instances 4096`; on
  `--scene wide`, 1395 visible and 795 shadow casters of 4137 with culling on versus 4137
  with `--no-shadow-cull`).
- **Light culling** — `light_cull` dispatch (one group per 16×16 tile) writing tile counts and
  per-tile light index lists consumed by `forward_pbr`.
- **HDR and post** — `hdr_color` RGBA16F target, the bloom mip chain, and the tonemap pass
  writing the sRGB target. Resource and pass names are tagged through `VK_EXT_debug_utils`.
- **Barriers** — the render graph inserts `VK_PIPELINE_STAGE_2_*` barriers before each pass:
  e.g. compute write → indirect draw read for the indirect buffer, color attachment write →
  shader read for the HDR target, depth attachment write → depth read-only for the depth
  pre-pass output, and the final transition to `PRESENT_SRC_KHR` for swapchain images.
- **Pipeline state** — dynamic rendering (no legacy render pass objects), synchronization2
  barriers, one graphics+compute queue, descriptor sets split into frame resources (set 0),
  textures/samplers (set 1) and post-processing inputs.

## Troubleshooting

- If `--renderdoc` warns that the in-app API is not loaded, the process was not launched
  under RenderDoc; use `renderdoccmd capture …` or launch from the RenderDoc UI.
- If no capture file appears, check the path printed by the renderer and the working
  directory (`-d` above); RenderDoc appends `_capture.rdc` (or `_frameN.rdc` depending on
  version) to the path template.
- Under RenderDoc, the Vulkan API version string reported by the capture layer can differ
  from the raw driver string (e.g. showing 1.4.0); the benchmark documents use the direct
  driver values (`vulkaninfo`/renderer logs) instead.
