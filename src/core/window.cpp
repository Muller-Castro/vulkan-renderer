#include "core/window.hpp"

#include "util/log.hpp"
#include "util/vk_check.hpp"

namespace {
void glfwErrorCallback(int errorCode, const char* description) {
    util::error("GLFW error {}: {}", errorCode, description != nullptr ? description : "(no description)");
}
} // namespace

Window::~Window() {
    shutdown();
}

void Window::init(const WindowConfig& config) {
    headless_ = config.headless;
    width_ = config.width;
    height_ = config.height;

    if (headless_) {
        return;
    }

    glfwSetErrorCallback(&glfwErrorCallback);
    if (glfwInit() != GLFW_TRUE) {
        util::fatal(
                "Failed to initialize GLFW (is a display server available? use --headless for offscreen rendering)");
    }
    glfwInitialized_ = true;

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    window_ = glfwCreateWindow(
            static_cast<int>(width_), static_cast<int>(height_), config.title.c_str(), nullptr, nullptr);
    if (window_ == nullptr) {
        util::fatal("Failed to create GLFW window");
    }
    glfwSetWindowUserPointer(window_, this);
    glfwSetFramebufferSizeCallback(window_, &Window::framebufferSizeCallback);
    glfwSetScrollCallback(window_, &Window::scrollCallback);
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window_, &width, &height);
    width_ = static_cast<uint32_t>(width);
    height_ = static_cast<uint32_t>(height);
    util::info("Window created: {}x{} ({})", width_, height_, glfwGetVersionString());
}

void Window::shutdown() {
    if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }
    if (window_ != nullptr) {
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
    if (glfwInitialized_) {
        glfwTerminate();
        glfwInitialized_ = false;
    }
    instance_ = VK_NULL_HANDLE;
}

bool Window::isOpen() const {
    if (headless_) {
        return false;
    }
    return window_ != nullptr && glfwWindowShouldClose(window_) == GLFW_FALSE;
}

void Window::pollEvents() const {
    if (!headless_) {
        glfwPollEvents();
    }
}

std::vector<const char*> Window::requiredInstanceExtensions() const {
    std::vector<const char*> result;
    if (headless_) {
        return result;
    }
    uint32_t count = 0;
    const char** extensions = glfwGetRequiredInstanceExtensions(&count);
    if (extensions != nullptr && count > 0) {
        result.assign(extensions, extensions + count);
        return result;
    }

    // Some capture layers (e.g. RenderDoc's implicit Vulkan layer) hide surface extensions
    // from GLFW's pre-instance enumeration. Fall back to the current platform's surface extension.
    const char* surfaceExtension = nullptr;
    const int platform = glfwGetPlatform();
    if (platform == GLFW_PLATFORM_WAYLAND) {
        surfaceExtension = "VK_KHR_wayland_surface";
    } else if (platform == GLFW_PLATFORM_X11) {
        surfaceExtension = "VK_KHR_xlib_surface";
    }
#ifdef _WIN32
    else if (platform == GLFW_PLATFORM_WIN32) {
        surfaceExtension = "VK_KHR_win32_surface";
    }
#endif
    if (surfaceExtension == nullptr) {
        util::fatal("GLFW could not determine required Vulkan surface extensions");
    }
    util::warn("GLFW Vulkan surface extension query returned nothing; falling back to {} + {}",
            VK_KHR_SURFACE_EXTENSION_NAME, surfaceExtension);
    result.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
    result.push_back(surfaceExtension);
    return result;
}

void Window::createSurface(VkInstance instance) {
    instance_ = instance;
    if (headless_) {
        return;
    }
    VK_CHECK(glfwCreateWindowSurface(instance, window_, nullptr, &surface_));
}

void Window::framebufferSize(uint32_t& width, uint32_t& height) const {
    width = width_;
    height = height_;
}

void Window::framebufferSizeCallback(GLFWwindow* window, int width, int height) {
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self == nullptr) {
        return;
    }
    self->width_ = static_cast<uint32_t>(width);
    self->height_ = static_cast<uint32_t>(height);
    self->resized_ = true;
}

void Window::scrollCallback(GLFWwindow* window, double /*xOffset*/, double yOffset) {
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self != nullptr) {
        self->scrollOffset_ += yOffset;
    }
}

double Window::consumeScrollOffset() {
    const double offset = scrollOffset_;
    scrollOffset_ = 0.0;
    return offset;
}
