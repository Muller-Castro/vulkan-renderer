# Architecture

`vulkan-renderer` is a single-window, single-queue Vulkan 1.3 renderer built around an
explicit render graph. This document describes how the modules fit together, the
synchronization and resource-lifetime model, the frame pipeline, and the reasoning behind
the main design choices.

## High-level flow

```
Application (src/app)
  ├─ Window (GLFW, surface or headless)
  ├─ VulkanContext (instance, physical/logical device, queue, validation/debug utils)
  ├─ GpuAllocator (VMA buffers/images, uploads, immediate submit)
  ├─ Swapchain (windowed) / offscreen target (headless, owned by Renderer)
  └─ Renderer (src/renderer)
       ├─ Scene (CPU) ──upload──▶ persistent GPU buffers + texture array + shadow map
       ├─ FrameSlot[2] (fence, command pools, UBO, culling/light buffers, timer, transient pool)
       └─ per frame: build RenderGraph passes → compile → record (single or parallel) → submit
```

Initialization is explicit and ordered: `Application::init()` creates the window and
queries required instance extensions, then `VulkanContext` creates the instance, the window
creates its surface, and the context selects a physical device and creates the logical device.
`GpuAllocator` and the one-time scene upload happen next, followed by pipelines, descriptor
layout/sets and frame-slot resources.

## Core layer (`src/core`)

- **`VulkanContext`** — volk-based instance/device bootstrap. Device selection prefers a
  discrete GPU, filters by `--device` (substring or index), validates Vulkan 1.3 features
  (`synchronization2`, dynamic rendering, `shaderSampledImageArrayDynamicIndexing`,
  `multiDrawIndirect`, `samplerAnisotropy`) and supports a graphics+compute queue family.
  Requests `VK_EXT_debug_utils` when available; validation layers are enabled by `--validation`
  or by default in debug builds. Logs the selected device, driver name/info and API version.
- **`Window`** — GLFW wrapper (`GLFW_NO_API`), Wayland/X11/Windows surface creation, resize and
  scroll callbacks, plus a headless mode that never initializes GLFW and creates no surface.
  Wayland is preferred on Linux when GLFW selects it. If the Vulkan instance does not expose
  `VK_KHR_wayland_surface` (for example under RenderDoc 1.45's capture layer, which hides
  Wayland surface extensions), the wrapper reinitializes GLFW with X11/XWayland and logs the
  fallback; if GLFW still cannot report surface extensions, it falls back to the current
  platform's surface extension names.
- **`Swapchain`** — sRGB format selection (handles the single-`UNDEFINED` surface case and
  warns if no sRGB format exists), FIFO when vsync is on (or immediate/mailbox when off, with
  FIFO fallback), composite-alpha fallback, per-swapchain-image render-finished semaphores,
  out-of-date recovery, and recreation that passes the retired swapchain as `oldSwapchain`
  after draining the device. Minimized windows skip rendering until a valid size returns.
- **`GpuAllocator`** — VMA wrapper with named `Buffer`/`Image` structs, staging uploads,
  mip-chain generation via `vkCmdBlitImage2`, an immediate-submit helper used at load time,
  host flush/invalidate helpers for mapped buffers, and allocation/block memory totals from
  `vmaCalculateStatistics` (printed by `--stats`).
- **Pipelines** — `src/core/pipeline.*` builds graphics/compute pipelines against
  `VkPipelineRenderingCreateInfo` (dynamic rendering, no legacy render passes or framebuffers)
  with dynamic viewport/scissor, optional additive blending, depth bias (for the shadow pass),
  and explicit vertex layouts. Descriptor set layouts and pipeline layouts are created with
  plain Vulkan structs.
- **`PipelineCache`** — optional persistent `VkPipelineCache` (`--pipeline-cache <path>`). The
  saved blob is wrapped in a fixed-layout header (magic, format version, vendor/device/driver
  IDs, `pipelineCacheUUID`, payload size and FNV-1a checksum). On load, any header, size,
  checksum or device mismatch is warned about and ignored so startup falls back to an empty
  cache; on shutdown the updated driver blob is serialized and written back. Without the flag
  the pipeline helpers pass `VK_NULL_HANDLE` as before.
- **`DebugUtils`** — guards `VK_EXT_debug_utils` object names and command-buffer labels; all
  calls are no-ops when the extension is unavailable.

## Render graph (`src/gfx/render_graph.*`)

The render graph is the synchronization centerpiece. Passes do not create barriers; they
declare resource usage, and the graph derives ordering and barriers.

### API model

- Resources are images or buffers, either **imported** (owned by the renderer: shadow map,
  swapchain/offscreen target, UBO/SSBOs, vertex/index buffers, screenshots readback) or
  **transient images** created by the graph (HDR target, depth buffer, bloom mips) and backed
  by a `TransientPool` per frame slot.
- A pass is either a graphics pass (color attachments, optional depth attachment, clear
  flags, render area) or a compute/transfer-style pass (no attachments). Each pass has a
  `setup` callback that declares `readImage` / `writeImage` / `readBuffer` / `writeBuffer`
  with an access descriptor: layout, pipeline stage, access mask and read/write direction.
  Semantic helpers (`ImageUsage::Sampled`, `StorageWrite`, `TransferSrc`, …) map to concrete
  Vulkan layouts/stages/access masks.
- Attachments are declared implicitly by the graphics pass description (color attachment
  writes, depth attachment write or read-only `DEPTH_STENCIL_READ_ONLY_OPTIMAL`).

### Compile step

1. **Access collection** — setup callbacks run once to collect the per-pass access lists.
2. **Dependency inference and topological sort** — for each resource, writers are ordered in
   declaration order (WAW), and every reader is ordered after all writers (RAW). Kahn's
   algorithm with a min-heap keyed on declaration index produces a deterministic order.
   The contract is single-writer-per-frame for the resources used here (the graph documents
   this in `render_graph.hpp`); a cycle is reported as a fatal error.
3. **Barrier compilation** — image state tracks layout, last stage/access, last write stage/
   access, and whether a previous access exists. For each access the compiler emits a
   `VkImageMemoryBarrier2` or `VkBufferMemoryBarrier2` when the layout differs, a write is
   pending, a write follows a read, or a read follows a write; `srcStage/srcAccess` cover the
   previous writer and `dstStage/dstAccess` cover the new use. Barriers are batched into one
   `vkCmdPipelineBarrier2` per pass. Imported images can specify an `initialLayout` and an
   optional `finalLayout` (swapchain → `PRESENT_SRC_KHR`), whose transition is emitted after
   the last pass.
4. **Transient pool** — each frame slot owns a `TransientPool`. At execution start the graph
   resolves transient logical images by acquiring a matching unused pooled image (exact
   descriptor match: format, extent, usage, aspect, mips, samples), and releases the whole
   pool after recording. Images are therefore reused across frames without per-frame
   allocation; distinct-format/extent image aliasing is future work.

### Execute step

`RenderGraph::execute()` resolves resources, records timestamp start, then for each pass in
order records barriers, begins the debug label, for graphics passes calls
`vkCmdBeginRendering` with the declared attachments, sets the full-target viewport/scissor,
invokes the pass callback, ends rendering, and writes the pass end timestamp. Final layout
barriers and the total end timestamp are recorded at the end and the transient pool is
released. For parallel recording, `resolveResources()`, `recordPass()`, `recordFinal()` and
`releaseResources()` expose the same steps so each pass can be recorded into its own command
buffer on a worker thread (see Threading).

## Frame pipeline

Per frame, the renderer builds the following passes (in dependency order):

| # | Pass | Type | Attachments / outputs | Notes |
|---|---|---|---|---|
| 1 | `reset_buffers` | Transfer-style | Fill mesh counters, cull stats, shadow counters/stats, tile counts with 0 | `vkCmdFillBuffer` |
| 2 | `mesh_cull` | Compute | Writes camera-visible instance list, per-mesh counters, stats | 1 thread/instance, sphere vs 6 camera planes |
| 3 | `build_indirect` | Compute | Writes `VkDrawIndexedIndirectCommand` per mesh | 1 thread/mesh |
| 4 | `shadow_cull` | Compute | Writes shadow-caster list, per-mesh counters, stats | 1 thread/instance, sphere vs 6 light-frustum planes |
| 5 | `build_shadow_indirect` | Compute | Writes shadow indirect commands per mesh | 1 thread/mesh |
| 6 | `shadow_pass` | Graphics | Depth: 2048² `D32_SFLOAT` shadow map (clear) | Culled casters via dynamic shadow indirect buffer (mode 2); depth bias |
| 7 | `light_cull` | Compute | Writes per-tile light counts + index lists | One 64-thread group per 16×16 tile |
| 8 | `depth_prepass` | Graphics | Depth transient image (clear) | Visible instances via indirect draw (mode 1) |
| 9 | `forward_pbr` | Graphics | HDR `RGBA16F` (clear to sky color) + depth | Depth `EQUAL` read-only after pre-pass (or `LESS` write when disabled); PBR + shadow + tile lights |
| 10 | `bloom_down_0..4` | Graphics | 5 half-to-1/32 RGBA16F mips | `bloom_down_0` applies threshold prefilter |
| 11 | `bloom_up_3..0` | Graphics | 4 RGBA16F combine targets | Upsample lower mip + add base mip |
| 12 | `tonemap` | Graphics | Swapchain image or offscreen RGBA8 sRGB | Exposure + ACES; adds bloom if enabled |
| 13 | `screenshot_copy` | Transfer-style | Copies target image to host-visible readback buffer | Only when `--screenshot` is requested |

Buffer/texture resources are imported with their persistent handles; transient images
(`depth_buffer`, `hdr_color`, bloom mips) are resolved through the pool. When bloom is disabled
the bloom passes and images are omitted. When `--no-shadow-cull` is active, passes 4–5 are
omitted and `shadow_pass` draws all instances from the prebuilt static indirect buffer (mode
0). When `--no-gpu-cull` is active, passes 2–5 are omitted and the CPU fills the camera and
shadow visible lists, indirect commands and stats in mapped buffers before recording (same
downstream draw path). In headless/benchmark runs `screenshot_copy` is only added when a
screenshot is requested.

### GPU mesh culling and indirect drawing

The scene merges primitive and glTF geometry into a single vertex/index buffer pair. Meshes
own contiguous index ranges and contiguous instance ranges; instance data lives in one SSBO
(`model`, `normalMatrix`, world bounding sphere `bounds`, `meshIndex`, `materialIndex`).
The scene also carries a `shadowBounds` box used to fit the directional shadow map: in the
default `demo` preset it equals the scene bounds, while the `wide` stress preset spreads 4096
robot heads over a 220-unit field with the shadow map focused on the central ±32 arena.

`mesh_cull.comp.hlsl` tests each instance's world bounding sphere against six normalized
camera frustum planes passed in the UBO; `shadow_cull.comp.hlsl` uses the same layout and logic
against six planes extracted from the orthographic light view-projection matrix
(`frame.shadowFrustumPlanes`). Visible and shadow-visible instances are appended to per-mesh
regions of separate visible-index SSBOs via `InterlockedAdd` on per-mesh counters;
`build_indirect` (reused for both paths) converts the counters into one
`VkDrawIndexedIndirectCommand` per mesh with `firstInstance` pointing at the mesh's region.
The forward and depth pre-pass pipelines bind the merged vertex/index buffers and issue one
`vkCmdDrawIndexedIndirect` for the camera-visible list (mode 1); the shadow pass issues one for
the shadow-caster list (mode 2) when culling is enabled, or the prebuilt full-count static
indirect buffer (mode 0) with `--no-shadow-cull`. The depth vertex shader resolves
`SV_InstanceID` (= `gl_InstanceIndex`, including `firstInstance`) through either the direct
instance range (mode 0) or the appropriate visible list (modes 1/2), and selects the camera
or light view-projection accordingly. The forward shader returns unshadowed when a fragment
projects outside the shadow map UV/depth range, so instances outside the shadowed arena in the
`wide` preset render without shadowing rather than sampling clamped edge texels.

### Forward+ light culling

`light_cull.comp.hlsl` dispatches one workgroup per 16×16-pixel tile. Each thread tests a
subset of point lights by projecting the light sphere to screen space and checking overlap
with the tile rectangle; hits are atomically appended to a fixed-capacity per-tile list
(`kMaxLightsPerTile = 64`). `forward.frag.hlsl` computes its tile from `SV_Position`, loops
over the bounded list and evaluates the same GGX light integral as the directional light.
32 point lights are present in the demo scene; the tile grid is sized from the current render
resolution.

### Shading and post-processing

- **PBR**: GGX normal distribution, Schlick-GGX geometry, Fresnel-Schlick, metallic-roughness
  workflow reading base color (sRGB), normal and ORM (AO/roughness/metallic) textures from a
  32-slot sampled-image array. Normal mapping derives a tangent frame from screen-space
  derivatives (`ddx/ddy` of world position and UV), so meshes do not need tangent attributes.
- **Shadow map**: orthographic light-space fit computed on the CPU (`math/shadow_fit.*`) from
  the scene's `shadowBounds` AABB and directional light; 3×3 PCF with normal offset and
  constant depth bias. Shadow-caster culling tests bounding spheres against the same
  light-frustum planes so casters outside the shadow map are never submitted to the shadow
  pass.
- **Bloom/tonemap**: dual-filter-style chain; threshold applied at the first downsample;
  upsample passes combine the lower-resolution result with the corresponding base mip. Tone
  mapping uses an ACES fitted curve with exposure; the sRGB output format performs encoding.

## Resource lifetimes and frames in flight

Two frame slots (`kMaxFramesInFlight = 2`) alternate by frame counter. Each slot owns:
command pool(s), one primary command buffer for serial recording, per-pass command pools and
command buffers for parallel recording, a fence, an acquire semaphore, a descriptor pool, a
`TransientPool`, a GPU timer query pool, and host-visible buffers for the frame UBO, camera
and shadow visible-instance lists, camera and shadow indirect command arrays, culling stats,
plus device-local buffers for camera/shadow mesh counters and the light tile grid. Persistent
resources (vertex/index/instance/material/light/mesh-info buffers, static shadow indirect
buffer, textures, shadow map, samplers, pipelines, layout objects) are shared and immutable
during steady-state rendering.

A slot is reused only after its fence signals; descriptor pools and transient pools are reset
or re-acquired after that wait. The shadow map and headless/HDR transient images are imported
with `UNDEFINED` initial layout each frame, letting the graph's first-use barrier discard
previous contents while transitioning to the required layout. Windowed swapchain images are
imported with `UNDEFINED` initial layout and `PRESENT_SRC_KHR` final layout; the graph emits
the presentation transition after the last pass.

## Threading

`JobSystem` (`src/jobs/job_system.*`) is a small mutex/condition-variable thread pool with a
dynamic-chunk `parallelFor`. It is used for:

- **CPU culling** (`--no-gpu-cull`): camera and shadow-frustum sphere tests run via
  `parallelFor`; a short serial pass compacts visible indices and builds both indirect command
  arrays (shadow culling is skipped when `--no-shadow-cull` is set).
- **Parallel command-buffer recording**: after resource resolution, each graph pass (plus a
  final command buffer for final barriers/total end timestamp) is recorded into its own
  primary command buffer from its own command pool on a worker task; all command buffers are
  submitted in order in one `vkQueueSubmit`. Descriptor allocation/updates are guarded by a
  mutex because the descriptor pool is shared. `--single-threaded` records one command buffer
  serially and sets the worker count to zero.

GPU object creation stays on the main thread. The benchmark in `docs/BENCHMARKING.md` reports
an honest negative result for parallel recording at this pass count: synchronization and
multi-command-buffer submission overhead exceed the small per-pass CPU work, so serial
recording is faster in the measured scenes.

## Profiling

- **GPU timestamps**: each slot has a timestamp query pool (66 queries). The graph records
  deterministic query indices: index 0 = total start, `1 + 2i` / `2 + 2i` = pass start/end,
  final index = total end. Deterministic indices allow parallel command-buffer recording; the
  timer's used-query count is updated atomically. `GpuTimer` reads results with
  `VK_QUERY_RESULT_64_BIT | WAIT` after the frame fence and converts ticks with
  `timestampPeriod`.
- **CPU frame time** measures the renderer work from after the slot fence wait through
  descriptor reset, CPU culling (if enabled), uniform build, graph build/compile, descriptor
  writes, command recording and `vkQueueSubmit` (excluding the post-submit fence wait).
- **BenchmarkRunner** collects measured frames after warmup, computes avg/min/max/p50/p95/p99
  for GPU and CPU frame times, averages pass timings, reports visible-instance and
  shadow-caster counts, prints a summary with GPU/driver/API/resolution/settings, and writes a
  per-frame CSV (`frame,cpu_ms,gpu_ms,visible_instances,shadow_casters,total_instances,<pass>_ms...`).
- **Startup/pipeline cache timing** — the renderer logs the pipeline creation time and the
  pipeline cache load/save result, which makes the effect of `--pipeline-cache` measurable
  (see `docs/BENCHMARKING.md`). `--stats` additionally prints VMA allocated/reserved GPU memory.
- **Device diagnostics** — missing required device features are reported by name when a
  physical device is skipped, instead of a generic failure line.

## Design trade-offs and known limitations

- **No engine-style abstraction**: explicit Vulkan structs and barriers are visible; the
  render graph only owns layout transitions and barrier placement, not resource hiding.
- **Single queue**: graphics and compute share one queue; no async compute overlap.
- **Single-writer render graph contract**: readers always depend on all writers of a resource;
  additive read-modify-write chains use separate images instead of multiple writers.
- **Transient pool reuse, not general aliasing**: images are reused across frames by exact
  descriptor; cross-format extent aliasing is not implemented.
- **Depth pre-pass**: implemented and toggleable, but measured as a net loss on the included
  geometry-heavy scenes because it adds a full geometry pass while overdraw savings are small.
- **glTF loader**: static triangle geometry only (positions, normals, UVs, node transforms);
  no skinning, animation, embedded materials or textures. Scene definition is code-driven.
- **Single-sample rendering**, no alpha blending, single directional shadow cascade.
- **Shadow-caster culling** uses the directional light's fixed orthographic shadow box; all
  instances in the `demo` scene are inside it, so the benefit is demonstrated on the `wide`
  preset (shadow map intentionally focused on the central arena; 795 of 4137 casters kept).
- **Headless mode** renders to an offscreen sRGB target and reads it back through a staging
  copy; it is the path used for benchmarks and lavapipe smoke tests.
