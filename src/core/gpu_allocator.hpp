#pragma once

#include <volk.h>

#include <vk_mem_alloc.h>

#include <cstdint>
#include <functional>

class VulkanContext;

// Small RAII-ish wrapper around VMA plus an immediate-submission helper for uploads.
class GpuAllocator {
public:
    struct Buffer {
        VkBuffer handle = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        VkDeviceSize size = 0;
        void* mapped = nullptr;
    };

    struct Image {
        VkImage handle = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkExtent2D extent{};
        uint32_t mipLevels = 1;
        VkImageUsageFlags usage = 0;
        VkImageAspectFlags aspect = 0;
    };

    struct MemoryStats {
        uint64_t blockCount = 0;
        uint64_t allocationCount = 0;
        uint64_t blockBytes = 0;
        uint64_t allocationBytes = 0;
    };

    GpuAllocator() = default;
    ~GpuAllocator();

    GpuAllocator(const GpuAllocator&) = delete;
    GpuAllocator& operator=(const GpuAllocator&) = delete;

    void init(VulkanContext& ctx);
    void shutdown();

    Buffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VmaMemoryUsage memoryUsage = VMA_MEMORY_USAGE_AUTO,
            VmaAllocationCreateFlags allocationFlags = 0, bool map = false);
    void destroyBuffer(Buffer& buffer);

    // Uploads data into a new device-local buffer via a staging buffer.
    Buffer createDeviceBuffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage);
    // Host-visible, persistently mapped buffer (for per-frame UBOs / readback).
    Buffer createHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool map = true);

    Image createImage(VkFormat format, VkExtent2D extent, VkImageUsageFlags usage, VkImageAspectFlags aspect,
            uint32_t mipLevels = 1, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT,
            VkImageTiling tiling = VK_IMAGE_TILING_OPTIMAL);
    Image createImageView(VkImage existingImage, VkFormat format, VkExtent2D extent, VkImageUsageFlags usage,
            VkImageAspectFlags aspect, uint32_t mipLevels = 1, uint32_t baseMip = 0) const;
    void destroyImage(Image& image);

    // Uploads tightly packed base-mip pixel data and transitions the image to SHADER_READ_ONLY_OPTIMAL.
    // Generates the mip chain with blits when mipLevels > 1 (requires TRANSFER_SRC usage).
    void uploadImage(Image& image, const void* data, VkDeviceSize dataSize);

    void submitImmediate(const std::function<void(VkCommandBuffer)>& record);
    void flushBuffer(const Buffer& buffer) const;
    void invalidateBuffer(const Buffer& buffer) const;

    // VMA allocation/block totals; not thread-safe with concurrent allocations.
    MemoryStats memoryStats() const;

private:
    void transitionImage(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
            VkAccessFlags2 srcAccess, VkAccessFlags2 dstAccess, VkPipelineStageFlags2 srcStage,
            VkPipelineStageFlags2 dstStage, uint32_t baseMip, uint32_t levelCount);
    void generateMipmaps(VkCommandBuffer cmd, Image& image);

    VulkanContext* ctx_ = nullptr;
    VmaAllocator allocator_ = VK_NULL_HANDLE;
    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkFence immediateFence_ = VK_NULL_HANDLE;
};
