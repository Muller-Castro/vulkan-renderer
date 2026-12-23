#pragma once

#include <volk.h>

#include <atomic>
#include <cstdint>
#include <vector>

class VulkanContext;

// GPU timestamp query wrapper for one frame slot. Timestamps are written at deterministic
// query indices so multiple command buffers can record in parallel; call
// collectMilliseconds() after the frame fence completes.
class GpuTimer {
public:
    void init(VulkanContext& ctx, uint32_t maxQueries);
    void shutdown();

    void reset(VkCommandBuffer cmd);
    // Splits reset() into its host and command-buffer halves so the host-side query counter
    // can be cleared before parallel recording begins; otherwise a late reset would race with
    // concurrent writeTimestampAt() updates and undercount the recorded queries.
    void resetCounter();
    void recordPoolReset(VkCommandBuffer cmd);
    void writeTimestamp(VkCommandBuffer cmd, VkPipelineStageFlags2 stage);
    void writeTimestampAt(VkCommandBuffer cmd, VkPipelineStageFlags2 stage, uint32_t queryIndex);
    uint32_t usedQueries() const { return used_.load(std::memory_order_acquire); }

    // Returns one millisecond value per recorded timestamp (absolute, monotonic within frame).
    std::vector<double> collectMilliseconds() const;

private:
    VulkanContext* ctx_ = nullptr;
    VkQueryPool pool_ = VK_NULL_HANDLE;
    uint32_t maxQueries_ = 0;
    std::atomic<uint32_t> used_{ 0 };
    uint32_t validBits_ = 64;
};
