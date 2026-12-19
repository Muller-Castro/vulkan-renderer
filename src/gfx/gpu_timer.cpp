#include "gfx/gpu_timer.hpp"

#include "core/vulkan_context.hpp"
#include "util/log.hpp"
#include "util/vk_check.hpp"

#include <algorithm>

void GpuTimer::init(VulkanContext& ctx, uint32_t maxQueries) {
    ctx_ = &ctx;
    maxQueries_ = maxQueries;
    used_ = 0;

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
    used_ = 0;
}

void GpuTimer::reset(VkCommandBuffer cmd) {
    used_ = 0;
    vkCmdResetQueryPool(cmd, pool_, 0, maxQueries_);
}

void GpuTimer::writeTimestamp(VkCommandBuffer cmd, VkPipelineStageFlags2 stage) {
    if (used_ >= maxQueries_) {
        return;
    }
    vkCmdWriteTimestamp2(cmd, stage, pool_, used_);
    ++used_;
}

std::vector<double> GpuTimer::collectMilliseconds() const {
    std::vector<double> result;
    if (ctx_ == nullptr || pool_ == VK_NULL_HANDLE || used_ == 0) {
        return result;
    }
    const uint64_t validBits = validBits_;
    const float periodNs = ctx_->deviceProperties().limits.timestampPeriod;
    std::vector<uint64_t> values(used_, 0);
    const VkResult resultCode = vkGetQueryPoolResults(ctx_->device(), pool_, 0, used_, values.size() * sizeof(uint64_t),
            values.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
    if (resultCode != VK_SUCCESS) {
        return result;
    }
    result.resize(used_, 0.0);
    const uint64_t mask = validBits >= 64 ? ~0ULL : ((1ULL << validBits) - 1ULL);
    for (size_t i = 0; i < used_; ++i) {
        const uint64_t ticks = values[i] & mask;
        result[i] = static_cast<double>(ticks) * static_cast<double>(periodNs) * 1e-6;
    }
    return result;
}
