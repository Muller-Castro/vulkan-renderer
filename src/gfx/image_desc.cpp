#include "gfx/image_desc.hpp"

#include <algorithm>

uint32_t formatBytesPerPixel(VkFormat format) {
    switch (format) {
        case VK_FORMAT_R8_UNORM:
        case VK_FORMAT_R8_SRGB:
            return 1;
        case VK_FORMAT_R8G8B8A8_UNORM:
        case VK_FORMAT_R8G8B8A8_SRGB:
        case VK_FORMAT_B8G8R8A8_UNORM:
        case VK_FORMAT_B8G8R8A8_SRGB:
        case VK_FORMAT_D32_SFLOAT:
        case VK_FORMAT_R16G16_SFLOAT:
            return 4;
        case VK_FORMAT_R16G16B16A16_SFLOAT:
        case VK_FORMAT_R32G32_SFLOAT:
            return 8;
        case VK_FORMAT_R32G32B32A32_SFLOAT:
            return 16;
        default:
            return 4;
    }
}

uint64_t estimateImageBytes(const ImageDesc& desc) {
    uint64_t bytes = static_cast<uint64_t>(desc.extent.width) * desc.extent.height * formatBytesPerPixel(desc.format);
    for (uint32_t level = 1; level < desc.mipLevels; ++level) {
        bytes += static_cast<uint64_t>(std::max(1U, desc.extent.width >> level)) *
                std::max(1U, desc.extent.height >> level) * formatBytesPerPixel(desc.format);
    }
    return bytes;
}
