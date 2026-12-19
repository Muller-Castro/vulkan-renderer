#pragma once

#include <volk.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

class VulkanContext;

struct PipelineCacheIdentity {
    uint32_t vendorId = 0;
    uint32_t deviceId = 0;
    uint32_t driverVersion = 0;
    std::array<uint8_t, VK_UUID_SIZE> pipelineCacheUuid{};
};

// Outer header/checksum validation for persisted Vulkan pipeline cache blobs. The payload is
// still validated by the driver (it checks its own header UUID/version), but this rejects
// truncated, corrupt, or wrong-device files before handing them to the driver.
std::string unwrapPipelineCacheBlob(
        const std::vector<uint8_t>& blob, const PipelineCacheIdentity& identity, std::vector<uint8_t>& outData);
std::vector<uint8_t> wrapPipelineCacheBlob(const PipelineCacheIdentity& identity, const std::vector<uint8_t>& data);

// Optional persistent VkPipelineCache. Pipeline cache blobs are driver/device specific, so a
// mismatched or corrupt file is ignored and a fresh cache is created instead of failing startup.
class PipelineCache {
public:
    PipelineCache() = default;
    ~PipelineCache();

    PipelineCache(const PipelineCache&) = delete;
    PipelineCache& operator=(const PipelineCache&) = delete;

    void init(VulkanContext& context, const std::filesystem::path& diskPath);
    void shutdown();

    VkPipelineCache handle() const { return cache_; }
    bool enabled() const { return cache_ != VK_NULL_HANDLE; }

private:
    VkDevice device_ = VK_NULL_HANDLE;
    VkPipelineCache cache_ = VK_NULL_HANDLE;
    std::filesystem::path diskPath_;
    PipelineCacheIdentity identity_{};
};
