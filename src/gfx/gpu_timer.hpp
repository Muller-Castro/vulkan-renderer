#pragma once

#include <volk.h>

#include <cstdint>
#include <vector>

class VulkanContext;

// GPU timestamp query wrapper for one frame slot. Record timestamps in command order via
// writeTimestamp() after reset(); read absolute millisecond values after the frame fence
// completes via collectMilliseconds().
class GpuTimer {
public:
    void init(VulkanContext& ctx, uint32_t maxQueries);
    void shutdown();

    void reset(VkCommandBuffer cmd);
    void writeTimestamp(VkCommandBuffer cmd, VkPipelineStageFlags2 stage);
    uint32_t usedQueries() const { return used_; }

    // Returns one millisecond value per recorded timestamp (absolute, monotonic within frame).
    std::vector<double> collectMilliseconds() const;

private:
    VulkanContext* ctx_ = nullptr;
    VkQueryPool pool_ = VK_NULL_HANDLE;
    uint32_t maxQueries_ = 0;
    uint32_t used_ = 0;
    uint32_t validBits_ = 64;
};
