#include "app/application.hpp"

#include "util/log.hpp"
#include "util/platform.hpp"
#include "util/vk_check.hpp"

#include <algorithm>
#include <cstring>

namespace {

void cmdImageBarrier(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, VkImageLayout oldLayout,
        VkImageLayout newLayout, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
        VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
    VkImageMemoryBarrier2 barrier{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
    barrier.srcStageMask = srcStage;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = aspect;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;

    VkDependencyInfo dependency{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}

void cmdBeginColorClear(VkCommandBuffer cmd, VkImageView view, VkExtent2D extent, VkClearColorValue clearColor) {
    VkRenderingAttachmentInfo colorAttachment{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
    colorAttachment.imageView = view;
    colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.clearValue.color = clearColor;

    VkRenderingInfo renderingInfo{ VK_STRUCTURE_TYPE_RENDERING_INFO };
    renderingInfo.renderArea = { { 0, 0 }, extent };
    renderingInfo.layerCount = 1;
    renderingInfo.colorAttachmentCount = 1;
    renderingInfo.pColorAttachments = &colorAttachment;

    vkCmdBeginRendering(cmd, &renderingInfo);
}

void cmdCopyImageToBuffer(VkCommandBuffer cmd, VkImage image, VkExtent2D extent, VkBuffer buffer) {
    VkBufferImageCopy2 region{ VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2 };
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = 0;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = { extent.width, extent.height, 1 };

    VkCopyImageToBufferInfo2 copyInfo{ VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2 };
    copyInfo.srcImage = image;
    copyInfo.srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    copyInfo.dstBuffer = buffer;
    copyInfo.regionCount = 1;
    copyInfo.pRegions = &region;
    vkCmdCopyImageToBuffer2(cmd, &copyInfo);
}

} // namespace

Application::Application(CliOptions options) : options_(std::move(options)) {}

Application::~Application() {
    shutdown();
}

int Application::run() {
    init();

    const uint32_t totalFrames = options_.frames != 0 ? options_.frames : (options_.headless ? 3U : 0U);
    const uint32_t captureFrame = totalFrames > 0 ? totalFrames - 1 : 1U;

    for (uint32_t frame = 0; totalFrames == 0 || frame < totalFrames; ++frame) {
        if (!options_.headless) {
            window_.pollEvents();
            if (!window_.isOpen()) {
                break;
            }
            if (window_.wasResized()) {
                window_.clearResized();
                uint32_t width = 0;
                uint32_t height = 0;
                window_.framebufferSize(width, height);
                if (width == 0 || height == 0) {
                    continue;
                }
                swapchain_.recreate();
                if (swapchain_.extent().width == 0 || swapchain_.extent().height == 0) {
                    continue;
                }
            }
        }
        const bool capture = !options_.screenshot.empty() && frame == captureFrame;
        if (options_.headless) {
            renderHeadlessFrame(frame, totalFrames, capture);
        } else {
            renderWindowedFrame(frame, totalFrames, capture);
        }
    }

    shutdown();
    return 0;
}

void Application::init() {
    WindowConfig windowConfig;
    windowConfig.width = options_.width;
    windowConfig.height = options_.height;
    windowConfig.headless = options_.headless;
    window_.init(windowConfig);

    VulkanContextConfig contextConfig;
    contextConfig.instanceExtensions = window_.requiredInstanceExtensions();
    contextConfig.deviceFilter = options_.device;
    contextConfig.enableValidation = options_.validation;
#ifndef NDEBUG
    if (!contextConfig.enableValidation && VulkanContext::isValidationLayerAvailable()) {
        contextConfig.enableValidation = true;
    }
#endif
    context_.createInstance(contextConfig);
    window_.createSurface(context_.instance());
    context_.setSurface(window_.surface());
    context_.createDevice();

    allocator_.init(context_);
    createCommandResources();

    readbackBuffer_ = allocator_.createBuffer(static_cast<VkDeviceSize>(options_.width) * options_.height * 4,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_AUTO, VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT,
            true);

    if (options_.headless) {
        VkExtent2D extent{ options_.width, options_.height };
        offscreenTarget_ = allocator_.createImage(VK_FORMAT_R8G8B8A8_SRGB, extent,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        context_.debug().setObjectName(
                VK_OBJECT_TYPE_IMAGE, reinterpret_cast<uint64_t>(offscreenTarget_.handle), "offscreen color target");
        useSwapchain_ = false;
        util::info("Headless offscreen target: {}x{} (sRGB RGBA8)", options_.width, options_.height);
    } else {
        swapchain_.init(context_, window_, options_.vsync);
        useSwapchain_ = true;
    }
}

void Application::shutdown() {
    if (context_.device() != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(context_.device());
    }
    if (imageAvailable_ != VK_NULL_HANDLE) {
        vkDestroySemaphore(context_.device(), imageAvailable_, nullptr);
        imageAvailable_ = VK_NULL_HANDLE;
    }
    if (frameFence_ != VK_NULL_HANDLE) {
        vkDestroyFence(context_.device(), frameFence_, nullptr);
        frameFence_ = VK_NULL_HANDLE;
    }
    if (commandPool_ != VK_NULL_HANDLE) {
        vkDestroyCommandPool(context_.device(), commandPool_, nullptr);
        commandPool_ = VK_NULL_HANDLE;
        commandBuffer_ = VK_NULL_HANDLE;
    }
    if (context_.device() != VK_NULL_HANDLE) {
        allocator_.destroyBuffer(readbackBuffer_);
        if (useSwapchain_) {
            swapchain_.shutdown();
        } else {
            allocator_.destroyImage(offscreenTarget_);
        }
    }
    allocator_.shutdown();
    window_.shutdown();
    context_.shutdown();
}

void Application::createCommandResources() {
    VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = context_.graphicsQueueFamily();
    VK_CHECK(vkCreateCommandPool(context_.device(), &poolInfo, nullptr, &commandPool_));

    VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    allocInfo.commandPool = commandPool_;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = 1;
    VK_CHECK(vkAllocateCommandBuffers(context_.device(), &allocInfo, &commandBuffer_));

    VkFenceCreateInfo fenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VK_CHECK(vkCreateFence(context_.device(), &fenceInfo, nullptr, &frameFence_));

    VkSemaphoreCreateInfo semaphoreInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VK_CHECK(vkCreateSemaphore(context_.device(), &semaphoreInfo, nullptr, &imageAvailable_));
}

void Application::renderHeadlessFrame(uint32_t /*frameIndex*/, uint32_t /*totalFrames*/, bool captureScreenshot) {
    VK_CHECK(vkWaitForFences(context_.device(), 1, &frameFence_, VK_TRUE, UINT64_MAX));
    VK_CHECK(vkResetFences(context_.device(), 1, &frameFence_));

    VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(commandBuffer_, &beginInfo));

    cmdImageBarrier(commandBuffer_, offscreenTarget_.handle, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

    VkClearColorValue clearColor{};
    clearColor.float32[0] = 0.05F;
    clearColor.float32[1] = 0.10F;
    clearColor.float32[2] = 0.20F;
    clearColor.float32[3] = 1.0F;
    cmdBeginColorClear(commandBuffer_, offscreenTarget_.view, offscreenTarget_.extent, clearColor);
    vkCmdEndRendering(commandBuffer_);

    if (captureScreenshot) {
        cmdImageBarrier(commandBuffer_, offscreenTarget_.handle, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        cmdCopyImageToBuffer(commandBuffer_, offscreenTarget_.handle, offscreenTarget_.extent, readbackBuffer_.handle);
    }

    VK_CHECK(vkEndCommandBuffer(commandBuffer_));

    VkSubmitInfo submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer_;
    VK_CHECK(vkQueueSubmit(context_.graphicsQueue(), 1, &submitInfo, frameFence_));
    if (captureScreenshot) {
        VK_CHECK(vkWaitForFences(context_.device(), 1, &frameFence_, VK_TRUE, UINT64_MAX));
        writeScreenshot(readbackBuffer_);
    }
}

void Application::renderWindowedFrame(uint32_t /*frameIndex*/, uint32_t /*totalFrames*/, bool captureScreenshot) {
    VK_CHECK(vkWaitForFences(context_.device(), 1, &frameFence_, VK_TRUE, UINT64_MAX));

    uint32_t imageIndex = 0;
    AcquireStatus status = swapchain_.acquire(imageAvailable_, imageIndex);
    if (status == AcquireStatus::OutOfDate) {
        swapchain_.recreate();
        return;
    }
    VK_CHECK(vkResetFences(context_.device(), 1, &frameFence_));

    VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(commandBuffer_, &beginInfo));

    const VkImage swapchainImage = swapchain_.image(imageIndex);
    cmdImageBarrier(commandBuffer_, swapchainImage, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

    VkClearColorValue clearColor{};
    clearColor.float32[0] = 0.05F;
    clearColor.float32[1] = 0.10F;
    clearColor.float32[2] = 0.20F;
    clearColor.float32[3] = 1.0F;
    cmdBeginColorClear(commandBuffer_, swapchain_.imageView(imageIndex), swapchain_.extent(), clearColor);
    vkCmdEndRendering(commandBuffer_);

    if (captureScreenshot) {
        cmdImageBarrier(commandBuffer_, swapchainImage, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        cmdCopyImageToBuffer(commandBuffer_, swapchainImage, swapchain_.extent(), readbackBuffer_.handle);
        cmdImageBarrier(commandBuffer_, swapchainImage, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    } else {
        cmdImageBarrier(commandBuffer_, swapchainImage, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    }

    VK_CHECK(vkEndCommandBuffer(commandBuffer_));

    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSemaphore renderFinished = swapchain_.renderFinishedSemaphore(imageIndex);
    VkSubmitInfo submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &imageAvailable_;
    submitInfo.pWaitDstStageMask = &waitStage;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer_;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = &renderFinished;
    VK_CHECK(vkQueueSubmit(context_.graphicsQueue(), 1, &submitInfo, frameFence_));

    const bool needsRecreate = swapchain_.present(imageIndex);
    if (captureScreenshot) {
        VK_CHECK(vkWaitForFences(context_.device(), 1, &frameFence_, VK_TRUE, UINT64_MAX));
        writeScreenshot(readbackBuffer_);
    }
    if (needsRecreate || status == AcquireStatus::Suboptimal) {
        swapchain_.recreate();
    }
}

void Application::writeScreenshot(const GpuAllocator::Buffer& readback) {
    util::writePng(options_.screenshot, options_.width, options_.height, static_cast<const uint8_t*>(readback.mapped));
}
