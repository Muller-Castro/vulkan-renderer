// Single translation unit compiling the vendored implementation libraries.
// Warnings are suppressed for this target (see CMakeLists.txt).

#include <volk.h>

#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>

#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
