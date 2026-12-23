#include "gfx/gpu_timer.hpp"

#include "core/vulkan_context.hpp"
#include "util/log.hpp"
#include "util/vk_check.hpp"

#include <algorithm>

void GpuTimer::init(VulkanContext& ctx, uint32_t maxQueries) {
    ctx_ = &ctx;
    maxQueries_ = maxQueries;
    used_.store(0, std::memory_order_relaxed);

    VkQueryPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
    poolInfo.queryType = VK_QUERY_TYPE_TIMESTAMP;
    poolInfo.queryCount = maxQueries_;
    VK_CHECK(vkCreateQueryPool(ctx_->device(), &poolInfo, nullptr, &pool_));

    uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(ctx_->physicalDevice(), &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(ctx_->physicalDevice(), &familyCount, families.data());
    validBits_ =
            ctx_->graphicsQueueFamily() < familyCount ? families[ctx_->graphicsQueueFamily()].timestampValidBits : 64;
    if (validBits_ == 0) {
        validBits_ = 64;
    }
}

void GpuTimer::shutdown() {
    if (ctx_ != nullptr && pool_ != VK_NULL_HANDLE) {
        vkDestroyQueryPool(ctx_->device(), pool_, nullptr);
    }
    pool_ = VK_NULL_HANDLE;
    ctx_ = nullptr;
    used_.store(0, std::memory_order_relaxed);
}

void GpuTimer::reset(VkCommandBuffer cmd) {
    resetCounter();
    recordPoolReset(cmd);
}

void GpuTimer::resetCounter() {
    used_.store(0, std::memory_order_relaxed);
}

void GpuTimer::recordPoolReset(VkCommandBuffer cmd) {
    vkCmdResetQueryPool(cmd, pool_, 0, maxQueries_);
}

void GpuTimer::writeTimestamp(VkCommandBuffer cmd, VkPipelineStageFlags2 stage) {
    const uint32_t index = used_.load(std::memory_order_relaxed);
    writeTimestampAt(cmd, stage, index);
}

void GpuTimer::writeTimestampAt(VkCommandBuffer cmd, VkPipelineStageFlags2 stage, uint32_t queryIndex) {
    if (queryIndex >= maxQueries_) {
        return;
    }
    vkCmdWriteTimestamp2(cmd, stage, pool_, queryIndex);
    uint32_t current = used_.load(std::memory_order_relaxed);
    while (queryIndex + 1 > current &&
            !used_.compare_exchange_weak(current, queryIndex + 1, std::memory_order_acq_rel)) {
    }
}

std::vector<double> GpuTimer::collectMilliseconds() const {
    std::vector<double> result;
    const uint32_t queryCount = used_.load(std::memory_order_acquire);
    if (ctx_ == nullptr || pool_ == VK_NULL_HANDLE || queryCount == 0) {
        return result;
    }
    const uint64_t validBits = validBits_;
    const float periodNs = ctx_->deviceProperties().limits.timestampPeriod;
    std::vector<uint64_t> values(queryCount, 0);
    const VkResult resultCode =
            vkGetQueryPoolResults(ctx_->device(), pool_, 0, queryCount, values.size() * sizeof(uint64_t), values.data(),
                    sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
    if (resultCode != VK_SUCCESS) {
        return result;
    }
    result.resize(queryCount, 0.0);
    const uint64_t mask = validBits >= 64 ? ~0ULL : ((1ULL << validBits) - 1ULL);
    for (size_t i = 0; i < queryCount; ++i) {
        const uint64_t ticks = values[i] & mask;
        result[i] = static_cast<double>(ticks) * static_cast<double>(periodNs) * 1e-6;
    }
    return result;
}
