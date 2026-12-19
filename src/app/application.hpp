#pragma once

#include <volk.h>

#include "core/gpu_allocator.hpp"
#include "core/swapchain.hpp"
#include "core/vulkan_context.hpp"
#include "core/window.hpp"
#include "math/camera.hpp"
#include "renderer/renderer.hpp"
#include "util/cli.hpp"

#include <glm/glm.hpp>

#include <memory>

// Owns the application lifetime: window/surface (or headless), Vulkan device, allocator,
// swapchain, scene, renderer, interactive camera, and the main frame loop.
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
    void updateInteractiveCamera(float deltaSeconds);
    void resetOrbitFromCamera();

    CliOptions options_;
    Window window_;
    VulkanContext context_;
    GpuAllocator allocator_;
    Swapchain swapchain_;
    std::unique_ptr<Renderer> renderer_;
    Camera camera_;
    Camera initialCamera_;
    glm::vec3 orbitTarget_{ 0.0F };
    float orbitYaw_ = 0.0F;
    float orbitPitch_ = 0.4F;
    float orbitDistance_ = 20.0F;
    double lastMouseX_ = 0.0;
    double lastMouseY_ = 0.0;
    bool mouseDragging_ = false;
};
