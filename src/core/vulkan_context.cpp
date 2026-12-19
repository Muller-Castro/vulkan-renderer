#include "core/vulkan_context.hpp"

#include "util/log.hpp"
#include "util/vk_check.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace {

std::string toLower(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

std::string versionString(uint32_t version) {
    return std::to_string(VK_VERSION_MAJOR(version)) + "." + std::to_string(VK_VERSION_MINOR(version)) + "." +
            std::to_string(VK_VERSION_PATCH(version));
}

const char* deviceTypeName(VkPhysicalDeviceType type) {
    switch (type) {
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
            return "integrated GPU";
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
            return "discrete GPU";
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
            return "virtual GPU";
        case VK_PHYSICAL_DEVICE_TYPE_CPU:
            return "CPU/software";
        default:
            return "other";
    }
}

int deviceTypeScore(VkPhysicalDeviceType type) {
    switch (type) {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
            return 3;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
            return 2;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
            return 1;
        default:
            return 0;
    }
}

struct DeviceFeatures {
    VkPhysicalDeviceFeatures2 features2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    VkPhysicalDeviceVulkan12Features features12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceVulkan13Features features13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
};

void queryDeviceFeatures(VkPhysicalDevice device, DeviceFeatures& out) {
    out.features2.pNext = &out.features12;
    out.features12.pNext = &out.features13;
    vkGetPhysicalDeviceFeatures2(device, &out.features2);
}

std::string missingRequiredFeatures(const DeviceFeatures& f) {
    std::string missing;
    const auto require = [&](const char* name, bool supported) {
        if (!supported) {
            if (!missing.empty()) {
                missing += ", ";
            }
            missing += name;
        }
    };
    require("shaderSampledImageArrayDynamicIndexing",
            f.features2.features.shaderSampledImageArrayDynamicIndexing == VK_TRUE);
    require("multiDrawIndirect", f.features2.features.multiDrawIndirect == VK_TRUE);
    require("timelineSemaphore", f.features12.timelineSemaphore == VK_TRUE);
    require("synchronization2", f.features13.synchronization2 == VK_TRUE);
    require("dynamicRendering", f.features13.dynamicRendering == VK_TRUE);
    return missing;
}

} // namespace

VulkanContext::~VulkanContext() {
    shutdown();
}

bool VulkanContext::isValidationLayerAvailable() {
    if (vkEnumerateInstanceLayerProperties == nullptr && volkInitialize() != VK_SUCCESS) {
        return false;
    }
    uint32_t count = 0;
    if (vkEnumerateInstanceLayerProperties(&count, nullptr) != VK_SUCCESS) {
        return false;
    }
    std::vector<VkLayerProperties> layers(count);
    if (vkEnumerateInstanceLayerProperties(&count, layers.data()) != VK_SUCCESS) {
        return false;
    }
    return std::any_of(layers.begin(), layers.end(), [](const VkLayerProperties& layer) {
        return std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0;
    });
}

bool VulkanContext::validationLayerAvailable(std::string_view name) const {
    uint32_t count = 0;
    if (vkEnumerateInstanceLayerProperties(&count, nullptr) != VK_SUCCESS) {
        return false;
    }
    std::vector<VkLayerProperties> layers(count);
    if (vkEnumerateInstanceLayerProperties(&count, layers.data()) != VK_SUCCESS) {
        return false;
    }
    const std::string wanted(name);
    return std::any_of(layers.begin(), layers.end(),
            [&wanted](const VkLayerProperties& layer) { return wanted == layer.layerName; });
}

bool VulkanContext::isInstanceExtensionAvailable(std::string_view name) const {
    uint32_t count = 0;
    if (vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr) != VK_SUCCESS) {
        return false;
    }
    std::vector<VkExtensionProperties> extensions(count);
    if (vkEnumerateInstanceExtensionProperties(nullptr, &count, extensions.data()) != VK_SUCCESS) {
        return false;
    }
    const std::string wanted(name);
    return std::any_of(extensions.begin(), extensions.end(),
            [&wanted](const VkExtensionProperties& ext) { return wanted == ext.extensionName; });
}

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanContext::debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
        VkDebugUtilsMessageTypeFlagsEXT /*types*/, const VkDebugUtilsMessengerCallbackDataEXT* data,
        void* /*userData*/) {
    if (data == nullptr || data->pMessage == nullptr) {
        return VK_FALSE;
    }
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        util::error("[validation] {}", data->pMessage);
    } else if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        util::warn("[validation] {}", data->pMessage);
    }
    return VK_FALSE;
}

void VulkanContext::createInstance(const VulkanContextConfig& config) {
    config_ = config;

    const VkResult initResult = volkInitialize();
    if (initResult != VK_SUCCESS) {
        util::fatal("Could not initialize the Vulkan loader (no Vulkan driver installed?): {}",
                util::vkResultName(initResult));
    }

    debugUtilsEnabled_ = isInstanceExtensionAvailable(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    validationEnabled_ = config_.enableValidation;
    if (validationEnabled_ && !validationLayerAvailable("VK_LAYER_KHRONOS_validation")) {
        util::fatal("Validation layers requested but VK_LAYER_KHRONOS_validation is not installed");
    }

    std::vector<const char*> extensions = config_.instanceExtensions;
    if (debugUtilsEnabled_ && std::none_of(extensions.begin(), extensions.end(), [](const char* ext) {
            return std::strcmp(ext, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0;
        })) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    std::vector<const char*> layers;
    if (validationEnabled_) {
        layers.push_back("VK_LAYER_KHRONOS_validation");
    }

    VkApplicationInfo appInfo{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
    appInfo.pApplicationName = "vulkan-renderer";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.pEngineName = "vulkan-renderer";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.apiVersion = VK_API_VERSION_1_3;

    VkInstanceCreateInfo createInfo{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    createInfo.pApplicationInfo = &appInfo;
    createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.empty() ? nullptr : extensions.data();
    createInfo.enabledLayerCount = static_cast<uint32_t>(layers.size());
    createInfo.ppEnabledLayerNames = layers.empty() ? nullptr : layers.data();

    VK_CHECK(vkCreateInstance(&createInfo, nullptr, &instance_));
    volkLoadInstance(instance_);

    if (validationEnabled_) {
        createDebugMessenger();
    }
    util::info("Vulkan instance: API {}, validation {}, debug utils {}", versionString(VK_API_VERSION_1_3),
            validationEnabled_ ? "on" : "off", debugUtilsEnabled_ ? "on" : "off");
}

void VulkanContext::createDebugMessenger() {
    VkDebugUtilsMessengerCreateInfoEXT createInfo{ VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
    createInfo.messageSeverity =
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    createInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    createInfo.pfnUserCallback = &VulkanContext::debugCallback;
    VK_CHECK(vkCreateDebugUtilsMessengerEXT(instance_, &createInfo, nullptr, &debugMessenger_));
}

void VulkanContext::createDevice() {
    uint32_t deviceCount = 0;
    VK_CHECK(vkEnumeratePhysicalDevices(instance_, &deviceCount, nullptr));
    if (deviceCount == 0) {
        util::fatal("No Vulkan-capable physical devices found");
    }
    std::vector<VkPhysicalDevice> devices(deviceCount);
    VK_CHECK(vkEnumeratePhysicalDevices(instance_, &deviceCount, devices.data()));

    const std::string filterLower = toLower(config_.deviceFilter);
    bool filterMatchedAny = config_.deviceFilter.empty();

    VkPhysicalDevice bestDevice = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties bestProperties{};
    std::string bestDriverName;
    std::string bestDriverInfo;
    uint32_t bestQueueFamily = 0;
    int bestScore = -1;
    int bestIndex = -1;

    for (uint32_t i = 0; i < deviceCount; ++i) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(devices[i], &props);
        const std::string name(props.deviceName);

        if (!config_.deviceFilter.empty()) {
            const std::string indexString = std::to_string(i);
            const bool indexMatch = indexString == config_.deviceFilter;
            const bool nameMatch = toLower(name).find(filterLower) != std::string::npos;
            if (!indexMatch && !nameMatch) {
                continue;
            }
            filterMatchedAny = true;
        }

        if (props.apiVersion < VK_API_VERSION_1_3) {
            if (!config_.deviceFilter.empty()) {
                util::warn("Device {} ({}): Vulkan {} < 1.3, skipped", i, name, versionString(props.apiVersion));
            }
            continue;
        }

        DeviceFeatures features;
        queryDeviceFeatures(devices[i], features);
        const std::string missing = missingRequiredFeatures(features);
        if (!missing.empty()) {
            util::warn("Device {} ({}): missing required Vulkan features [{}], skipped", i, name, missing);
            continue;
        }

        if (surface_ != VK_NULL_HANDLE) {
            uint32_t extCount = 0;
            vkEnumerateDeviceExtensionProperties(devices[i], nullptr, &extCount, nullptr);
            std::vector<VkExtensionProperties> extProps(extCount);
            vkEnumerateDeviceExtensionProperties(devices[i], nullptr, &extCount, extProps.data());
            const bool hasSwapchain = std::any_of(extProps.begin(), extProps.end(), [](const VkExtensionProperties& e) {
                return std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
            });
            if (!hasSwapchain) {
                continue;
            }
        }

        uint32_t queueFamilyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &queueFamilyCount, nullptr);
        std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &queueFamilyCount, queueFamilies.data());

        int selectedFamily = -1;
        for (uint32_t q = 0; q < queueFamilyCount; ++q) {
            const VkQueueFlags needed = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
            if ((queueFamilies[q].queueFlags & needed) != needed) {
                continue;
            }
            if (surface_ != VK_NULL_HANDLE) {
                VkBool32 presentSupported = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(devices[i], q, surface_, &presentSupported);
                if (presentSupported != VK_TRUE) {
                    continue;
                }
            }
            selectedFamily = static_cast<int>(q);
            break;
        }
        if (selectedFamily < 0) {
            continue;
        }

        VkPhysicalDeviceDriverProperties driverProps{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
        VkPhysicalDeviceProperties2 props2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
        props2.pNext = &driverProps;
        vkGetPhysicalDeviceProperties2(devices[i], &props2);

        const int score = deviceTypeScore(props.deviceType);
        util::info("Found device {}: {} ({}) - {} {}, Vulkan {}, driver {}", i, name, deviceTypeName(props.deviceType),
                driverProps.driverName, driverProps.driverInfo, versionString(props.apiVersion),
                versionString(props.driverVersion));
        if (score > bestScore) {
            bestScore = score;
            bestIndex = static_cast<int>(i);
            bestDevice = devices[i];
            bestProperties = props;
            bestDriverName = driverProps.driverName;
            bestDriverInfo = driverProps.driverInfo;
            bestQueueFamily = static_cast<uint32_t>(selectedFamily);
        }
    }

    if (bestDevice == VK_NULL_HANDLE) {
        if (!filterMatchedAny) {
            util::fatal("No Vulkan physical device matches --device '{}'", config_.deviceFilter);
        }
        util::fatal("No suitable Vulkan 1.3 device found (need a graphics+compute queue with "
                    "shaderSampledImageArrayDynamicIndexing, multiDrawIndirect, timelineSemaphore, "
                    "synchronization2, and dynamicRendering)");
    }

    DeviceFeatures enabled;
    DeviceFeatures supported;
    queryDeviceFeatures(bestDevice, supported);
    enabled.features2.features.samplerAnisotropy = supported.features2.features.samplerAnisotropy;
    enabled.features2.features.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
    enabled.features2.features.multiDrawIndirect = supported.features2.features.multiDrawIndirect;
    enabled.features12.timelineSemaphore = VK_TRUE;
    enabled.features13.synchronization2 = VK_TRUE;
    enabled.features13.dynamicRendering = VK_TRUE;
    enabled.features2.pNext = &enabled.features12;
    enabled.features12.pNext = &enabled.features13;
    enabled.features13.pNext = nullptr;

    std::vector<const char*> deviceExtensions;
    if (surface_ != VK_NULL_HANDLE) {
        deviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }

    const float queuePriority = 1.0F;
    VkDeviceQueueCreateInfo queueInfo{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    queueInfo.queueFamilyIndex = bestQueueFamily;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &queuePriority;

    VkDeviceCreateInfo deviceInfo{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    deviceInfo.pNext = &enabled.features2;
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    deviceInfo.enabledExtensionCount = static_cast<uint32_t>(deviceExtensions.size());
    deviceInfo.ppEnabledExtensionNames = deviceExtensions.empty() ? nullptr : deviceExtensions.data();

    VK_CHECK(vkCreateDevice(bestDevice, &deviceInfo, nullptr, &device_));
    volkLoadDevice(device_);

    physicalDevice_ = bestDevice;
    properties_ = bestProperties;
    queueFamily_ = bestQueueFamily;
    deviceName_ = bestProperties.deviceName;
    driverName_ = bestDriverName;
    driverInfo_ = bestDriverInfo;
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);

    debug_.init(device_, debugUtilsEnabled_);

    util::info("Using GPU {}: {} ({}) - Vulkan {}, driver {} {}", bestIndex, deviceName_,
            deviceTypeName(properties_.deviceType), versionString(properties_.apiVersion), driverName_, driverInfo_);
}

void VulkanContext::shutdown() {
    if (device_ != VK_NULL_HANDLE) {
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    if (debugMessenger_ != VK_NULL_HANDLE) {
        vkDestroyDebugUtilsMessengerEXT(instance_, debugMessenger_, nullptr);
        debugMessenger_ = VK_NULL_HANDLE;
    }
    if (instance_ != VK_NULL_HANDLE) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
    physicalDevice_ = VK_NULL_HANDLE;
    queue_ = VK_NULL_HANDLE;
    surface_ = VK_NULL_HANDLE;
    debug_ = DebugUtils{};
}
