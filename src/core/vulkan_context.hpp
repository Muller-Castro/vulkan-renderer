#pragma once

#include <volk.h>

#include "core/debug_utils.hpp"

#include <string>
#include <string_view>
#include <vector>

struct VulkanContextConfig {
    bool enableValidation = false;
    std::vector<const char*> instanceExtensions;
    std::string deviceFilter;
};

class VulkanContext {
public:
    VulkanContext() = default;
    ~VulkanContext();

    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    static bool isValidationLayerAvailable();

    void createInstance(const VulkanContextConfig& config);
    void setSurface(VkSurfaceKHR surface) { surface_ = surface; }
    void createDevice();
    void shutdown();

    VkInstance instance() const { return instance_; }
    VkPhysicalDevice physicalDevice() const { return physicalDevice_; }
    VkDevice device() const { return device_; }
    VkQueue graphicsQueue() const { return queue_; }
    uint32_t graphicsQueueFamily() const { return queueFamily_; }
    const VkPhysicalDeviceProperties& deviceProperties() const { return properties_; }
    const std::string& deviceName() const { return deviceName_; }
    const std::string& driverName() const { return driverName_; }
    const std::string& driverInfo() const { return driverInfo_; }
    bool validationEnabled() const { return validationEnabled_; }
    bool debugUtilsEnabled() const { return debugUtilsEnabled_; }
    DebugUtils& debug() { return debug_; }
    const DebugUtils& debug() const { return debug_; }

private:
    static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
            VkDebugUtilsMessageTypeFlagsEXT types, const VkDebugUtilsMessengerCallbackDataEXT* data, void* userData);

    bool validationLayerAvailable(std::string_view name) const;
    bool isInstanceExtensionAvailable(std::string_view name) const;
    void createDebugMessenger();

    VulkanContextConfig config_;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debugMessenger_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = 0;
    VkPhysicalDeviceProperties properties_{};
    std::string deviceName_;
    std::string driverName_;
    std::string driverInfo_;
    bool validationEnabled_ = false;
    bool debugUtilsEnabled_ = false;
    DebugUtils debug_;
};
