# Third-party libraries

Vendored, header-only or single-source libraries with their upstream licenses. Do not modify
these files; update them with a clear vendoring commit noting the upstream version.

| Library | Version / commit | License | Upstream |
|---|---|---|---|
| volk | `vulkan-sdk-1.4.370.0` (header version 370) | MIT (`volk/LICENSE.md`) | https://github.com/zeux/volk |
| Vulkan Memory Allocator (VMA) | `v3.5.0` | MIT (`vma/LICENSE.txt`) | https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator |
| cgltf | `v1.15` | MIT (`cgltf/LICENSE`) | https://github.com/jkuhlmann/cgltf |
| GLM | `1.0.3` | MIT (`glm/LICENSE`) | https://github.com/g-truc/glm |
| stb_image / stb_image_write | `21866938dc8288aec83f31bb02e655a0d3847cd7` | MIT / public domain (`stb/LICENSE`) | https://github.com/nothings/stb |

GLFW 3.5.1 (zlib/libpng license) is not vendored; it is fetched by CMake `FetchContent`
(pinned tag, with a `find_package(glfw3 3.5)` fallback). See `cmake/Dependencies.cmake`.

The optional in-app RenderDoc capture helper (`src/util/renderdoc.cpp`) includes
`renderdoc_app.h` from RenderDoc (v1.x, MIT license, `renderdoc/LICENSE.md`); it is used only
when the renderer is launched under RenderDoc with `--renderdoc <path>`.
