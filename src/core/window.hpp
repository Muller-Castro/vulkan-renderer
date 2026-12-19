#pragma once

#define GLFW_INCLUDE_NONE
#include <volk.h>

#include <GLFW/glfw3.h>

#include <cstdint>
#include <string>
#include <vector>

struct WindowConfig {
    uint32_t width = 1280;
    uint32_t height = 720;
    std::string title = "vulkan-renderer";
    bool headless = false;
};

// GLFW window/input wrapper. In headless mode no window or display connection is created.
class Window {
public:
    Window() = default;
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void init(const WindowConfig& config);
    void shutdown();

    bool isHeadless() const { return headless_; }
    bool isOpen() const;
    void pollEvents() const;

    // Must be called after init() and before instance creation.
    std::vector<const char*> requiredInstanceExtensions() const;
    // Must be called after instance creation; no-op in headless mode.
    void createSurface(VkInstance instance);
    VkSurfaceKHR surface() const { return surface_; }

    GLFWwindow* handle() const { return window_; }
    uint32_t width() const { return width_; }
    uint32_t height() const { return height_; }
    void framebufferSize(uint32_t& width, uint32_t& height) const;

    bool wasResized() const { return resized_; }
    void clearResized() { resized_ = false; }
    double consumeScrollOffset();

private:
    static void framebufferSizeCallback(GLFWwindow* window, int width, int height);
    static void scrollCallback(GLFWwindow* window, double xOffset, double yOffset);

    bool headless_ = true;
    bool glfwInitialized_ = false;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    GLFWwindow* window_ = nullptr;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    bool resized_ = false;
    double scrollOffset_ = 0.0;
};
