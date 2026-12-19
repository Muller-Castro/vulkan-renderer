#pragma once

#include <volk.h>

#include "util/log.hpp"

namespace util {
const char* vkResultName(VkResult result);
}

#define VK_CHECK(expr) \
    do { \
        const VkResult vr_check_result_ = (expr); \
        if (vr_check_result_ != VK_SUCCESS) { \
            ::util::fatal("Vulkan call failed: {} -> {} ({}:{})", #expr, ::util::vkResultName(vr_check_result_), \
                    __FILE__, __LINE__); \
        } \
    } while (false)
