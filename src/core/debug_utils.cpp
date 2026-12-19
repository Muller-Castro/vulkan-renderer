#include "core/debug_utils.hpp"

void DebugUtils::init(VkDevice device, bool enabled) {
    if (!enabled) {
        return;
    }
    device_ = device;
    pfnSetObjectName_ = reinterpret_cast<PFN_vkSetDebugUtilsObjectNameEXT>(
            vkGetDeviceProcAddr(device, "vkSetDebugUtilsObjectNameEXT"));
    pfnBeginLabel_ = reinterpret_cast<PFN_vkCmdBeginDebugUtilsLabelEXT>(
            vkGetDeviceProcAddr(device, "vkCmdBeginDebugUtilsLabelEXT"));
    pfnEndLabel_ =
            reinterpret_cast<PFN_vkCmdEndDebugUtilsLabelEXT>(vkGetDeviceProcAddr(device, "vkCmdEndDebugUtilsLabelEXT"));
}

void DebugUtils::setObjectName(VkObjectType type, uint64_t handle, const char* name) const {
    if (pfnSetObjectName_ == nullptr || handle == 0) {
        return;
    }
    VkDebugUtilsObjectNameInfoEXT info{ VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
    info.objectType = type;
    info.objectHandle = handle;
    info.pObjectName = name;
    pfnSetObjectName_(device_, &info);
}

void DebugUtils::beginLabel(VkCommandBuffer cmd, const char* name, std::array<float, 4> color) const {
    if (pfnBeginLabel_ == nullptr) {
        return;
    }
    VkDebugUtilsLabelEXT label{ VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT };
    label.pLabelName = name;
    for (int i = 0; i < 4; ++i) {
        label.color[i] = color[static_cast<size_t>(i)];
    }
    pfnBeginLabel_(cmd, &label);
}

void DebugUtils::endLabel(VkCommandBuffer cmd) const {
    if (pfnEndLabel_ == nullptr) {
        return;
    }
    pfnEndLabel_(cmd);
}
