#pragma once

#include <volk.h>

#include "core/gpu_allocator.hpp"
#include "core/swapchain.hpp"
#include "core/vulkan_context.hpp"
#include "core/window.hpp"
#include "util/cli.hpp"

// Owns the application lifetime: window/surface (or headless), Vulkan device, allocator,
// swapchain/offscreen target, and the main frame loop.
class Application {
public:
    explicit Application(CliOptions options);
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    int run();

private:
    void init();
    void shutdown();
    void createCommandResources();
    void renderHeadlessFrame(uint32_t frameIndex, uint32_t totalFrames, bool captureScreenshot);
    void renderWindowedFrame(uint32_t frameIndex, uint32_t totalFrames, bool captureScreenshot);
    void writeScreenshot(const GpuAllocator::Buffer& readback);

    CliOptions options_;
    Window window_;
    VulkanContext context_;
    GpuAllocator allocator_;
    Swapchain swapchain_;
    bool useSwapchain_ = false;
    GpuAllocator::Image offscreenTarget_{};
    GpuAllocator::Buffer readbackBuffer_{};

    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkCommandBuffer commandBuffer_ = VK_NULL_HANDLE;
    VkFence frameFence_ = VK_NULL_HANDLE;
    VkSemaphore imageAvailable_ = VK_NULL_HANDLE;
};
