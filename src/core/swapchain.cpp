#include "core/swapchain.hpp"

#include "core/vulkan_context.hpp"
#include "core/window.hpp"
#include "util/log.hpp"
#include "util/vk_check.hpp"

#include <algorithm>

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
    const VkDevice device = ctx_->device();
    for (VkSemaphore semaphore : renderFinishedSemaphores_) {
        vkDestroySemaphore(device, semaphore, nullptr);
    }
    renderFinishedSemaphores_.clear();
    for (VkImageView view : views_) {
        vkDestroyImageView(device, view, nullptr);
    }
    views_.clear();
    images_.clear();
    if (swapchain_ != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(device, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
}

void Swapchain::recreate() {
    if (ctx_ == nullptr || window_ == nullptr) {
        return;
    }
    vkDeviceWaitIdle(ctx_->device());
    shutdown();
    uint32_t width = 0;
    uint32_t height = 0;
    window_->framebufferSize(width, height);
    if (width == 0 || height == 0) {
        return; // minimized; caller skips frames until a valid size is reported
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
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount, formats.data()));

    VkSurfaceFormatKHR chosenFormat = formats.front();
    for (const auto& candidate : formats) {
        if ((candidate.format == VK_FORMAT_B8G8R8A8_SRGB || candidate.format == VK_FORMAT_R8G8B8A8_SRGB) &&
                candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosenFormat = candidate;
            break;
        }
    }
    format_ = chosenFormat.format;

    uint32_t presentModeCount = 0;
    VK_CHECK(vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &presentModeCount, nullptr));
    std::vector<VkPresentModeKHR> presentModes(presentModeCount);
    VK_CHECK(
            vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &presentModeCount, presentModes.data()));

    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    if (!vsync_) {
        for (VkPresentModeKHR candidate : presentModes) {
            if (candidate == VK_PRESENT_MODE_IMMEDIATE_KHR) {
                presentMode = candidate;
                break;
            }
            if (candidate == VK_PRESENT_MODE_MAILBOX_KHR) {
                presentMode = candidate;
            }
        }
    }

    uint32_t width = 0;
    uint32_t height = 0;
    window_->framebufferSize(width, height);
    if (capabilities.currentExtent.width != UINT32_MAX) {
        extent_ = capabilities.currentExtent;
    } else {
        extent_.width = std::clamp(width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
        extent_.height = std::clamp(height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    }

    uint32_t imageCount = capabilities.minImageCount + 1;
    if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount) {
        imageCount = capabilities.maxImageCount;
    }

    VkSwapchainCreateInfoKHR createInfo{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    createInfo.surface = surface;
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = chosenFormat.format;
    createInfo.imageColorSpace = chosenFormat.colorSpace;
    createInfo.imageExtent = extent_;
    createInfo.imageArrayLayers = 1;
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    createInfo.preTransform = capabilities.currentTransform;
    createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    createInfo.presentMode = presentMode;
    createInfo.clipped = VK_TRUE;

    VK_CHECK(vkCreateSwapchainKHR(device, &createInfo, nullptr, &swapchain_));

    uint32_t actualImageCount = 0;
    VK_CHECK(vkGetSwapchainImagesKHR(device, swapchain_, &actualImageCount, nullptr));
    images_.resize(actualImageCount);
    VK_CHECK(vkGetSwapchainImagesKHR(device, swapchain_, &actualImageCount, images_.data()));

    views_.resize(images_.size());
    for (size_t i = 0; i < images_.size(); ++i) {
        VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        viewInfo.image = images_[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format_;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;
        VK_CHECK(vkCreateImageView(device, &viewInfo, nullptr, &views_[i]));
        ctx_->debug().setObjectName(
                VK_OBJECT_TYPE_IMAGE_VIEW, reinterpret_cast<uint64_t>(views_[i]), "swapchain image view");
    }

    renderFinishedSemaphores_.resize(images_.size());
    VkSemaphoreCreateInfo semaphoreInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    for (VkSemaphore& semaphore : renderFinishedSemaphores_) {
        VK_CHECK(vkCreateSemaphore(device, &semaphoreInfo, nullptr, &semaphore));
    }

    util::info("Swapchain created: {}x{}, {} images, format {}, present mode {}", extent_.width, extent_.height,
            actualImageCount, static_cast<int>(format_), static_cast<int>(presentMode));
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
