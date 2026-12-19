#pragma once

#include <volk.h>

#include <cstdint>
#include <vector>

class VulkanContext;
class Window;

enum class AcquireStatus { Ok, OutOfDate, Suboptimal };

class Swapchain {
public:
    Swapchain() = default;
    ~Swapchain();

    Swapchain(const Swapchain&) = delete;
    Swapchain& operator=(const Swapchain&) = delete;

    void init(VulkanContext& ctx, Window& window, bool vsync);
    void shutdown();
    void recreate();

    AcquireStatus acquire(VkSemaphore imageAvailable, uint32_t& imageIndex) const;
    // Returns true when the swapchain is out of date and must be recreated.
    bool present(uint32_t imageIndex) const;

    VkFormat format() const { return format_; }
    VkExtent2D extent() const { return extent_; }
    uint32_t imageCount() const { return static_cast<uint32_t>(images_.size()); }
    VkImage image(uint32_t index) const { return images_[index]; }
    VkImageView imageView(uint32_t index) const { return views_[index]; }
    VkSemaphore renderFinishedSemaphore(uint32_t imageIndex) const { return renderFinishedSemaphores_[imageIndex]; }

private:
    void createSwapchain();

    VulkanContext* ctx_ = nullptr;
    Window* window_ = nullptr;
    bool vsync_ = true;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    VkExtent2D extent_{};
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;
    std::vector<VkSemaphore> renderFinishedSemaphores_;
};
