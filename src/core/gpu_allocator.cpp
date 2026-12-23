#include "core/gpu_allocator.hpp"

#include <volk.h>

#include "core/vulkan_context.hpp"
#include "util/log.hpp"
#include "util/vk_check.hpp"

#include <algorithm>
#include <cstring>

GpuAllocator::~GpuAllocator() {
    shutdown();
}

void GpuAllocator::init(VulkanContext& ctx) {
    ctx_ = &ctx;

    VmaAllocatorCreateInfo allocatorInfo{};
    allocatorInfo.physicalDevice = ctx.physicalDevice();
    allocatorInfo.device = ctx.device();
    allocatorInfo.instance = ctx.instance();
    allocatorInfo.vulkanApiVersion = VK_API_VERSION_1_3;
    VmaVulkanFunctions vulkanFunctions{};
    vulkanFunctions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    vulkanFunctions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    allocatorInfo.pVulkanFunctions = &vulkanFunctions;
    VK_CHECK(vmaCreateAllocator(&allocatorInfo, &allocator_));

    VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = ctx.graphicsQueueFamily();
    VK_CHECK(vkCreateCommandPool(ctx.device(), &poolInfo, nullptr, &commandPool_));

    VkFenceCreateInfo fenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VK_CHECK(vkCreateFence(ctx.device(), &fenceInfo, nullptr, &immediateFence_));
}

void GpuAllocator::shutdown() {
    if (ctx_ == nullptr) {
        return;
    }
    vkDeviceWaitIdle(ctx_->device());
    if (immediateFence_ != VK_NULL_HANDLE) {
        vkDestroyFence(ctx_->device(), immediateFence_, nullptr);
        immediateFence_ = VK_NULL_HANDLE;
    }
    if (commandPool_ != VK_NULL_HANDLE) {
        vkDestroyCommandPool(ctx_->device(), commandPool_, nullptr);
        commandPool_ = VK_NULL_HANDLE;
    }
    if (allocator_ != VK_NULL_HANDLE) {
        vmaDestroyAllocator(allocator_);
        allocator_ = VK_NULL_HANDLE;
    }
    ctx_ = nullptr;
}

GpuAllocator::Buffer GpuAllocator::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VmaMemoryUsage memoryUsage,
        VmaAllocationCreateFlags allocationFlags, bool map) {
    Buffer buffer;
    buffer.size = size;

    VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bufferInfo.size = size;
    bufferInfo.usage = usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocInfo{};
    allocInfo.usage = memoryUsage;
    allocInfo.flags = allocationFlags;
    if (map) {
        allocInfo.flags |= VMA_ALLOCATION_CREATE_MAPPED_BIT;
    }

    VmaAllocationInfo resultInfo{};
    VK_CHECK(vmaCreateBuffer(allocator_, &bufferInfo, &allocInfo, &buffer.handle, &buffer.allocation, &resultInfo));
    if (map) {
        buffer.mapped = resultInfo.pMappedData;
    }
    return buffer;
}

void GpuAllocator::destroyBuffer(Buffer& buffer) {
    if (buffer.handle != VK_NULL_HANDLE) {
        vmaDestroyBuffer(allocator_, buffer.handle, buffer.allocation);
    }
    buffer = Buffer{};
}

GpuAllocator::Buffer GpuAllocator::createHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool map) {
    return createBuffer(
            size, usage, VMA_MEMORY_USAGE_AUTO, VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT, map);
}

GpuAllocator::Buffer GpuAllocator::createDeviceBuffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage) {
    Buffer staging = createBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_AUTO,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT, true);
    if (size > 0) {
        std::memcpy(staging.mapped, data, static_cast<size_t>(size));
    }

    Buffer destination = createBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_AUTO, 0, false);

    submitImmediate([&](VkCommandBuffer cmd) {
        VkBufferCopy2 region{ VK_STRUCTURE_TYPE_BUFFER_COPY_2 };
        region.srcOffset = 0;
        region.dstOffset = 0;
        region.size = size;

        VkCopyBufferInfo2 copyInfo{ VK_STRUCTURE_TYPE_COPY_BUFFER_INFO_2 };
        copyInfo.srcBuffer = staging.handle;
        copyInfo.dstBuffer = destination.handle;
        copyInfo.regionCount = 1;
        copyInfo.pRegions = &region;
        vkCmdCopyBuffer2(cmd, &copyInfo);
    });

    destroyBuffer(staging);
    return destination;
}

GpuAllocator::Image GpuAllocator::createImage(VkFormat format, VkExtent2D extent, VkImageUsageFlags usage,
        VkImageAspectFlags aspect, uint32_t mipLevels, VkSampleCountFlagBits samples, VkImageTiling tiling) {
    Image image;
    image.format = format;
    image.extent = extent;
    image.mipLevels = mipLevels;
    image.usage = usage;
    image.aspect = aspect;

    VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent = { extent.width, extent.height, 1 };
    imageInfo.mipLevels = mipLevels;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = samples;
    imageInfo.tiling = tiling;
    imageInfo.usage = usage;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VmaAllocationCreateInfo allocInfo{};
    allocInfo.usage = VMA_MEMORY_USAGE_AUTO;
    VK_CHECK(vmaCreateImage(allocator_, &imageInfo, &allocInfo, &image.handle, &image.allocation, nullptr));

    VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    viewInfo.image = image.handle;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = aspect;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = mipLevels;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;
    VK_CHECK(vkCreateImageView(ctx_->device(), &viewInfo, nullptr, &image.view));

    return image;
}

GpuAllocator::Image GpuAllocator::createImageView(VkImage existingImage, VkFormat format, VkExtent2D extent,
        VkImageUsageFlags usage, VkImageAspectFlags aspect, uint32_t mipLevels, uint32_t baseMip) const {
    Image image;
    image.handle = existingImage;
    image.allocation = VK_NULL_HANDLE;
    image.format = format;
    image.extent = extent;
    image.mipLevels = mipLevels;
    image.usage = usage;
    image.aspect = aspect;

    VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    viewInfo.image = existingImage;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = aspect;
    viewInfo.subresourceRange.baseMipLevel = baseMip;
    viewInfo.subresourceRange.levelCount = mipLevels;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;
    VK_CHECK(vkCreateImageView(ctx_->device(), &viewInfo, nullptr, &image.view));
    return image;
}

void GpuAllocator::destroyImage(Image& image) {
    if (image.view != VK_NULL_HANDLE) {
        vkDestroyImageView(ctx_->device(), image.view, nullptr);
    }
    if (image.allocation != VK_NULL_HANDLE && image.handle != VK_NULL_HANDLE) {
        vmaDestroyImage(allocator_, image.handle, image.allocation);
    }
    image = Image{};
}

void GpuAllocator::transitionImage(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
        VkAccessFlags2 srcAccess, VkAccessFlags2 dstAccess, VkPipelineStageFlags2 srcStage,
        VkPipelineStageFlags2 dstStage, uint32_t baseMip, uint32_t levelCount) {
    VkImageMemoryBarrier2 barrier{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
    barrier.srcStageMask = srcStage;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = baseMip;
    barrier.subresourceRange.levelCount = levelCount;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;

    VkDependencyInfo dependency{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}

void GpuAllocator::generateMipmaps(VkCommandBuffer cmd, Image& image) {
    const uint32_t levels = image.mipLevels;
    for (uint32_t level = 1; level < levels; ++level) {
        const uint32_t srcWidth = std::max(1U, image.extent.width >> (level - 1));
        const uint32_t srcHeight = std::max(1U, image.extent.height >> (level - 1));
        const uint32_t dstWidth = std::max(1U, image.extent.width >> level);
        const uint32_t dstHeight = std::max(1U, image.extent.height >> level);

        transitionImage(cmd, image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                VK_PIPELINE_STAGE_2_TRANSFER_BIT, level - 1, 1);
        transitionImage(cmd, image.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                level, 1);

        VkImageBlit2 blit{ VK_STRUCTURE_TYPE_IMAGE_BLIT_2 };
        blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.srcSubresource.mipLevel = level - 1;
        blit.srcSubresource.baseArrayLayer = 0;
        blit.srcSubresource.layerCount = 1;
        blit.srcOffsets[1] = { static_cast<int32_t>(srcWidth), static_cast<int32_t>(srcHeight), 1 };
        blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.dstSubresource.mipLevel = level;
        blit.dstSubresource.baseArrayLayer = 0;
        blit.dstSubresource.layerCount = 1;
        blit.dstOffsets[1] = { static_cast<int32_t>(dstWidth), static_cast<int32_t>(dstHeight), 1 };

        VkBlitImageInfo2 blitInfo{ VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2 };
        blitInfo.srcImage = image.handle;
        blitInfo.srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        blitInfo.dstImage = image.handle;
        blitInfo.dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        blitInfo.regionCount = 1;
        blitInfo.pRegions = &blit;
        blitInfo.filter = VK_FILTER_LINEAR;
        vkCmdBlitImage2(cmd, &blitInfo);

        transitionImage(cmd, image.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_2_TRANSFER_READ_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, level - 1, 1);
    }
    transitionImage(cmd, image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_SHADER_READ_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, levels - 1, 1);
}

void GpuAllocator::uploadImage(Image& image, const void* data, VkDeviceSize dataSize) {
    Buffer staging = createBuffer(dataSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_AUTO,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT, true);
    std::memcpy(staging.mapped, data, static_cast<size_t>(dataSize));

    submitImmediate([&](VkCommandBuffer cmd) {
        transitionImage(cmd, image.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                0, image.mipLevels);

        VkBufferImageCopy2 region{ VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2 };
        region.bufferOffset = 0;
        region.bufferRowLength = 0;
        region.bufferImageHeight = 0;
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.mipLevel = 0;
        region.imageSubresource.baseArrayLayer = 0;
        region.imageSubresource.layerCount = 1;
        region.imageExtent = { image.extent.width, image.extent.height, 1 };

        VkCopyBufferToImageInfo2 copyInfo{ VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2 };
        copyInfo.srcBuffer = staging.handle;
        copyInfo.dstImage = image.handle;
        copyInfo.dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        copyInfo.regionCount = 1;
        copyInfo.pRegions = &region;
        vkCmdCopyBufferToImage2(cmd, &copyInfo);

        if (image.mipLevels > 1) {
            generateMipmaps(cmd, image);
        } else {
            transitionImage(cmd, image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_ACCESS_2_SHADER_READ_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, 1);
        }
    });

    destroyBuffer(staging);
}

void GpuAllocator::flushBuffer(const Buffer& buffer) const {
    if (allocator_ != VK_NULL_HANDLE && buffer.allocation != VK_NULL_HANDLE) {
        vmaFlushAllocation(allocator_, buffer.allocation, 0, VK_WHOLE_SIZE);
    }
}

void GpuAllocator::invalidateBuffer(const Buffer& buffer) const {
    if (allocator_ != VK_NULL_HANDLE && buffer.allocation != VK_NULL_HANDLE) {
        vmaInvalidateAllocation(allocator_, buffer.allocation, 0, VK_WHOLE_SIZE);
    }
}

GpuAllocator::MemoryStats GpuAllocator::memoryStats() const {
    MemoryStats stats;
    if (allocator_ == VK_NULL_HANDLE) {
        return stats;
    }
    VmaTotalStatistics total{};
    vmaCalculateStatistics(allocator_, &total);
    stats.blockCount = total.total.statistics.blockCount;
    stats.allocationCount = total.total.statistics.allocationCount;
    stats.blockBytes = total.total.statistics.blockBytes;
    stats.allocationBytes = total.total.statistics.allocationBytes;
    return stats;
}

void GpuAllocator::submitImmediate(const std::function<void(VkCommandBuffer)>& record) {
    VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    allocInfo.commandPool = commandPool_;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VK_CHECK(vkAllocateCommandBuffers(ctx_->device(), &allocInfo, &cmd));

    VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(cmd, &beginInfo));
    record(cmd);
    VK_CHECK(vkEndCommandBuffer(cmd));

    VkSubmitInfo submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &cmd;
    VK_CHECK(vkResetFences(ctx_->device(), 1, &immediateFence_));
    VK_CHECK(vkQueueSubmit(ctx_->graphicsQueue(), 1, &submitInfo, immediateFence_));
    VK_CHECK(vkWaitForFences(ctx_->device(), 1, &immediateFence_, VK_TRUE, UINT64_MAX));

    vkFreeCommandBuffers(ctx_->device(), commandPool_, 1, &cmd);
}
