#include "core/swapchain.hpp"

#include "core/vulkan_context.hpp"
#include "core/window.hpp"
#include "util/log.hpp"
#include "util/vk_check.hpp"

#include <algorithm>

namespace {

struct SurfaceFormatChoice {
    VkSurfaceFormatKHR format{};
    bool srgbConversion = false;
};

SurfaceFormatChoice chooseSurfaceFormat(const std::vector<VkSurfaceFormatKHR>& formats) {
    // A single VK_FORMAT_UNDEFINED entry means the surface has no preferred format or color
    // space; pick an sRGB format so shader output still receives automatic linear-to-sRGB
    // conversion during presentation.
    if (formats.size() == 1 && formats[0].format == VK_FORMAT_UNDEFINED) {
        return { { VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR }, true };
    }
    const VkFormat preferredFormats[] = { VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB };
    for (VkFormat preferred : preferredFormats) {
        for (const VkSurfaceFormatKHR& candidate : formats) {
            if (candidate.format == preferred && candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                return { candidate, true };
            }
        }
    }
    return { formats.front(), false };
}

VkPresentModeKHR choosePresentMode(const std::vector<VkPresentModeKHR>& presentModes, bool vsync) {
    if (vsync) {
        return VK_PRESENT_MODE_FIFO_KHR;
    }
    const VkPresentModeKHR candidates[] = { VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR };
    for (VkPresentModeKHR candidate : candidates) {
        if (std::find(presentModes.begin(), presentModes.end(), candidate) != presentModes.end()) {
            return candidate;
        }
    }
    util::warn("vsync is disabled but the surface supports neither IMMEDIATE nor MAILBOX present mode; using FIFO");
    return VK_PRESENT_MODE_FIFO_KHR;
}

VkCompositeAlphaFlagBitsKHR chooseCompositeAlpha(VkCompositeAlphaFlagsKHR supported) {
    // At least one of these bits is guaranteed to be set by the surface capabilities.
    const VkCompositeAlphaFlagBitsKHR candidates[] = {
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
    };
    for (VkCompositeAlphaFlagBitsKHR candidate : candidates) {
        if ((supported & candidate) != 0) {
            return candidate;
        }
    }
    return VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
}

void destroySwapchainResources(VkDevice device, VkSwapchainKHR& swapchain, std::vector<VkImageView>& views,
        std::vector<VkSemaphore>& semaphores) {
    for (VkSemaphore semaphore : semaphores) {
        vkDestroySemaphore(device, semaphore, nullptr);
    }
    semaphores.clear();
    for (VkImageView view : views) {
        vkDestroyImageView(device, view, nullptr);
    }
    views.clear();
    if (swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(device, swapchain, nullptr);
        swapchain = VK_NULL_HANDLE;
    }
}

} // namespace

Swapchain::~Swapchain() {
    shutdown();
}

void Swapchain::init(VulkanContext& ctx, Window& window, bool vsync) {
    ctx_ = &ctx;
    window_ = &window;
    vsync_ = vsync;
    createSwapchain();
}

void Swapchain::shutdown() {
    if (ctx_ == nullptr) {
        return;
    }
    destroySwapchainResources(ctx_->device(), swapchain_, views_, renderFinishedSemaphores_);
    images_.clear();
}

void Swapchain::recreate() {
    if (ctx_ == nullptr || window_ == nullptr) {
        return;
    }
    const VkDevice device = ctx_->device();
    vkDeviceWaitIdle(device);

    uint32_t width = 0;
    uint32_t height = 0;
    window_->framebufferSize(width, height);
    if (width == 0 || height == 0) {
        // Minimized: release the swapchain and wait until the window reports a valid size.
        destroySwapchainResources(device, swapchain_, views_, renderFinishedSemaphores_);
        images_.clear();
        extent_ = {};
        return;
    }
    createSwapchain();
}

void Swapchain::createSwapchain() {
    const VkDevice device = ctx_->device();
    const VkPhysicalDevice physicalDevice = ctx_->physicalDevice();
    const VkSurfaceKHR surface = window_->surface();

    VkSurfaceCapabilitiesKHR capabilities{};
    VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &capabilities));

    uint32_t formatCount = 0;
    VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount, nullptr));
    if (formatCount == 0) {
        util::fatal("Vulkan surface reports no supported swapchain formats");
    }
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount, formats.data()));
    formats.resize(formatCount);

    const SurfaceFormatChoice formatChoice = chooseSurfaceFormat(formats);
    if (!formatChoice.srgbConversion) {
        util::warn("Swapchain surface has no sRGB format; using format {} (tone-mapped output assumes sRGB conversion)",
                static_cast<int>(formatChoice.format.format));
    }

    uint32_t presentModeCount = 0;
    VK_CHECK(vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &presentModeCount, nullptr));
    if (presentModeCount == 0) {
        util::fatal("Vulkan surface reports no supported present modes");
    }
    std::vector<VkPresentModeKHR> presentModes(presentModeCount);
    VK_CHECK(
            vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &presentModeCount, presentModes.data()));
    presentModes.resize(presentModeCount);
    const VkPresentModeKHR presentMode = choosePresentMode(presentModes, vsync_);

    VkExtent2D extent{};
    uint32_t width = 0;
    uint32_t height = 0;
    window_->framebufferSize(width, height);
    if (capabilities.currentExtent.width != UINT32_MAX) {
        extent = capabilities.currentExtent;
    } else {
        extent.width = std::clamp(width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
        extent.height = std::clamp(height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    }

    uint32_t imageCount = capabilities.minImageCount + 1;
    if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount) {
        imageCount = capabilities.maxImageCount;
    }

    VkSwapchainCreateInfoKHR createInfo{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    createInfo.surface = surface;
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = formatChoice.format.format;
    createInfo.imageColorSpace = formatChoice.format.colorSpace;
    createInfo.imageExtent = extent;
    createInfo.imageArrayLayers = 1;
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    createInfo.preTransform = capabilities.currentTransform;
    createInfo.compositeAlpha = chooseCompositeAlpha(capabilities.supportedCompositeAlpha);
    createInfo.presentMode = presentMode;
    createInfo.clipped = VK_TRUE;
    createInfo.oldSwapchain = swapchain_;

    VkSwapchainKHR newSwapchain = VK_NULL_HANDLE;
    VK_CHECK(vkCreateSwapchainKHR(device, &createInfo, nullptr, &newSwapchain));

    uint32_t actualImageCount = 0;
    VK_CHECK(vkGetSwapchainImagesKHR(device, newSwapchain, &actualImageCount, nullptr));
    std::vector<VkImage> newImages(actualImageCount);
    VK_CHECK(vkGetSwapchainImagesKHR(device, newSwapchain, &actualImageCount, newImages.data()));
    newImages.resize(actualImageCount);

    std::vector<VkImageView> newViews(newImages.size(), VK_NULL_HANDLE);
    for (size_t i = 0; i < newImages.size(); ++i) {
        VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        viewInfo.image = newImages[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = formatChoice.format.format;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;
        VK_CHECK(vkCreateImageView(device, &viewInfo, nullptr, &newViews[i]));
        ctx_->debug().setObjectName(
                VK_OBJECT_TYPE_IMAGE_VIEW, reinterpret_cast<uint64_t>(newViews[i]), "swapchain image view");
    }

    std::vector<VkSemaphore> newSemaphores(newImages.size(), VK_NULL_HANDLE);
    VkSemaphoreCreateInfo semaphoreInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    for (VkSemaphore& semaphore : newSemaphores) {
        VK_CHECK(vkCreateSemaphore(device, &semaphoreInfo, nullptr, &semaphore));
    }

    // The old swapchain stays alive until the new one is created (passed as oldSwapchain) so
    // resizing does not leave the surface without a presentable image. All previous work has
    // been drained by recreate()'s vkDeviceWaitIdle.
    destroySwapchainResources(device, swapchain_, views_, renderFinishedSemaphores_);
    format_ = formatChoice.format.format;
    extent_ = extent;
    swapchain_ = newSwapchain;
    images_ = std::move(newImages);
    views_ = std::move(newViews);
    renderFinishedSemaphores_ = std::move(newSemaphores);

    util::info("Swapchain created: {}x{}, {} images, format {}, present mode {}", extent_.width, extent_.height,
            images_.size(), static_cast<int>(formatChoice.format.format), static_cast<int>(presentMode));
}

AcquireStatus Swapchain::acquire(VkSemaphore imageAvailable, uint32_t& imageIndex) const {
    const VkResult result =
            vkAcquireNextImageKHR(ctx_->device(), swapchain_, UINT64_MAX, imageAvailable, VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        return AcquireStatus::OutOfDate;
    }
    if (result == VK_SUBOPTIMAL_KHR) {
        return AcquireStatus::Suboptimal;
    }
    if (result != VK_SUCCESS) {
        util::fatal("vkAcquireNextImageKHR failed: {}", util::vkResultName(result));
    }
    return AcquireStatus::Ok;
}

bool Swapchain::present(uint32_t imageIndex) const {
    VkPresentInfoKHR presentInfo{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &renderFinishedSemaphores_[imageIndex];
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &swapchain_;
    presentInfo.pImageIndices = &imageIndex;

    const VkResult result = vkQueuePresentKHR(ctx_->graphicsQueue(), &presentInfo);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        return true;
    }
    if (result != VK_SUCCESS) {
        util::fatal("vkQueuePresentKHR failed: {}", util::vkResultName(result));
    }
    return false;
}
