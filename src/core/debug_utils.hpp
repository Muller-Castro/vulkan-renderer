#pragma once

#include <volk.h>

#include <array>
#include <cstdint>

// Wrapper around VK_EXT_debug_utils object names and command-buffer labels. Every method is
// a no-op when the extension is unavailable.
class DebugUtils {
public:
    void init(VkDevice device, bool enabled);

    bool enabled() const { return pfnSetObjectName_ != nullptr; }
    void setObjectName(VkObjectType type, uint64_t handle, const char* name) const;
    void beginLabel(
            VkCommandBuffer cmd, const char* name, std::array<float, 4> color = { 1.0F, 1.0F, 1.0F, 1.0F }) const;
    void endLabel(VkCommandBuffer cmd) const;

private:
    VkDevice device_ = VK_NULL_HANDLE;
    PFN_vkSetDebugUtilsObjectNameEXT pfnSetObjectName_ = nullptr;
    PFN_vkCmdBeginDebugUtilsLabelEXT pfnBeginLabel_ = nullptr;
    PFN_vkCmdEndDebugUtilsLabelEXT pfnEndLabel_ = nullptr;
};
