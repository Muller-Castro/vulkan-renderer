#pragma once

#include <volk.h>

#include <cstdint>

struct ImageDesc {
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
    VkImageUsageFlags usage = 0;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    uint32_t mipLevels = 1;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;

    bool operator==(const ImageDesc& other) const {
        return format == other.format && extent.width == other.extent.width && extent.height == other.extent.height &&
                usage == other.usage && aspect == other.aspect && mipLevels == other.mipLevels &&
                samples == other.samples;
    }
};

uint32_t formatBytesPerPixel(VkFormat format);
uint64_t estimateImageBytes(const ImageDesc& desc);
