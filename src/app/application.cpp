#include "app/application.hpp"

#include "profiling/benchmark.hpp"
#include "scene/scene.hpp"
#include "util/log.hpp"
#include "util/platform.hpp"
#include "util/renderdoc.hpp"
#include "util/vk_check.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>

Application::Application(CliOptions options) : options_(std::move(options)) {}

Application::~Application() {
    shutdown();
}

int Application::run() {
    init();

    const bool benchmark = options_.benchmark;
    const uint32_t warmupFrames = benchmark ? options_.warmup : 0U;
    const uint32_t measuredFrames = benchmark ? (options_.frames != 0 ? options_.frames : 300U) : 0U;
    const uint32_t totalFrames = benchmark ? (warmupFrames + measuredFrames)
                                           : (options_.frames != 0 ? options_.frames : (options_.headless ? 3U : 0U));
    const uint32_t captureFrame = totalFrames > 0 ? totalFrames - 1 : 1U;
    const auto startTime = std::chrono::steady_clock::now();
    auto lastFrameTime = startTime;

    RenderDocCapture renderDoc;
    bool renderDocActive = false;
    if (!options_.renderdoc.empty()) {
        renderDocActive = renderDoc.init();
        if (renderDocActive) {
            renderDoc.setCapturePathTemplate(std::filesystem::absolute(options_.renderdoc).string());
            util::info("RenderDoc in-app capture enabled (path template '{}')", options_.renderdoc);
        } else {
            util::warn("RenderDoc capture requested but the RenderDoc in-app API is not loaded; "
                       "launch under renderdoccmd or the RenderDoc UI");
        }
    }

    BenchmarkRunner runner;
    if (benchmark) {
        const VkPhysicalDeviceProperties& properties = context_.deviceProperties();
        BenchmarkMetadata metadata;
        metadata.deviceName = context_.deviceName();
        metadata.driverName = context_.driverName();
        metadata.driverInfo = context_.driverInfo();
        metadata.apiVersion = std::to_string(VK_VERSION_MAJOR(properties.apiVersion)) + "." +
                std::to_string(VK_VERSION_MINOR(properties.apiVersion)) + "." +
                std::to_string(VK_VERSION_PATCH(properties.apiVersion));
        metadata.width = options_.width;
        metadata.height = options_.height;
        metadata.warmupFrames = warmupFrames;
        metadata.measuredFrames = measuredFrames;
        metadata.instances = renderer_->instanceCount();
        metadata.pointLights = renderer_->lightCount();
        metadata.gpuCull = options_.gpuCull;
        metadata.shadowCull = options_.shadowCull;
        metadata.depthPrepass = options_.depthPrepass;
        metadata.bloom = options_.bloom;
        metadata.multiThreaded = !options_.singleThreaded;
        metadata.scene = options_.scene;
        runner.setMetadata(std::move(metadata));
    }

    uint32_t frame = 0;
    while (totalFrames == 0 || frame < totalFrames) {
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
            uint32_t currentWidth = 0;
            uint32_t currentHeight = 0;
            window_.framebufferSize(currentWidth, currentHeight);
            if (currentWidth == 0 || currentHeight == 0) {
                continue; // minimized
            }
        }

        const auto now = std::chrono::steady_clock::now();
        const float deltaSeconds = std::chrono::duration<float>(now - lastFrameTime).count();
        lastFrameTime = now;
        const float timeSeconds = std::chrono::duration<float>(now - startTime).count();

        if (!options_.headless) {
            updateInteractiveCamera(deltaSeconds);
        }

        const bool captureScreenshot = !options_.screenshot.empty() && frame == captureFrame;
        const bool captureRenderDoc = renderDocActive && frame == captureFrame;
        if (captureRenderDoc) {
            renderDoc.beginFrame();
        }
        const bool rendered = renderer_->renderFrame(
                camera_, timeSeconds, captureScreenshot, captureScreenshot ? options_.screenshot : std::string());
        if (captureRenderDoc) {
            renderDoc.endFrame();
            if (rendered) {
                const std::string capturePath = renderDoc.lastCapturePath();
                util::info("RenderDoc capture written: {}", capturePath.empty() ? options_.renderdoc : capturePath);
            }
        }
        if (!rendered) {
            if (!options_.headless) {
                swapchain_.recreate();
            }
            continue;
        }

        const Renderer::Stats& stats = renderer_->stats();
        if (benchmark) {
            if (frame >= warmupFrames) {
                BenchmarkFrame collected;
                collected.cpuMs = stats.cpuFrameMs;
                collected.gpuTotalMs = stats.gpuTotalMs;
                collected.visibleInstances = stats.visibleInstances;
                collected.shadowVisibleInstances = stats.shadowVisibleInstances;
                collected.passMilliseconds.reserve(stats.passTimings.size());
                for (const Renderer::PassTiming& timing : stats.passTimings) {
                    collected.passMilliseconds.emplace_back(timing.name, timing.milliseconds);
                }
                runner.addFrame(std::move(collected));
            }
        } else if (options_.stats) {
            util::info("frame {}: gpu {:.3f} ms, cpu {:.3f} ms, visible {}/{}, shadow casters {}/{}", frame,
                    stats.gpuTotalMs, stats.cpuFrameMs, stats.visibleInstances, stats.totalInstances,
                    stats.shadowVisibleInstances, stats.totalInstances);
            for (const Renderer::PassTiming& timing : stats.passTimings) {
                util::info("    {:<18} {:7.3f} ms", timing.name, timing.milliseconds);
            }
            const GpuAllocator::MemoryStats memory = allocator_.memoryStats();
            util::info("    gpu memory: {:.2f} MiB allocated in {} allocations ({:.2f} MiB reserved in {} blocks)",
                    static_cast<double>(memory.allocationBytes) / (1024.0 * 1024.0), memory.allocationCount,
                    static_cast<double>(memory.blockBytes) / (1024.0 * 1024.0), memory.blockCount);
        }
        ++frame;
    }

    if (benchmark) {
        runner.finish(options_.csv);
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

    if (!options_.headless) {
        swapchain_.init(context_, window_, options_.vsync);
    }

    SceneBuildOptions sceneOptions;
    sceneOptions.instancesOverride = options_.instances;
    sceneOptions.preset = options_.scene;
    Scene scene = buildDemoScene(sceneOptions);
    camera_ = scene.camera;
    initialCamera_ = camera_;
    resetOrbitFromCamera();

    Renderer::Config rendererConfig;
    rendererConfig.context = &context_;
    rendererConfig.allocator = &allocator_;
    rendererConfig.swapchain = options_.headless ? nullptr : &swapchain_;
    rendererConfig.options = options_;
    rendererConfig.scene = std::move(scene);
    rendererConfig.width = options_.width;
    rendererConfig.height = options_.height;

    renderer_ = std::make_unique<Renderer>();
    renderer_->init(std::move(rendererConfig));
}

void Application::shutdown() {
    if (renderer_) {
        renderer_->shutdown();
        renderer_.reset();
    }
    if (!options_.headless) {
        swapchain_.shutdown();
    }
    allocator_.shutdown();
    window_.shutdown();
    context_.shutdown();
}

void Application::resetOrbitFromCamera() {
    orbitTarget_ = camera_.target;
    const glm::vec3 offset = camera_.position - camera_.target;
    orbitDistance_ = glm::length(offset);
    orbitYaw_ = std::atan2(offset.x, offset.z);
    orbitPitch_ = std::asin(std::clamp(offset.y / std::max(orbitDistance_, 0.001F), -1.0F, 1.0F));
}

void Application::updateInteractiveCamera(float deltaSeconds) {
    GLFWwindow* window = window_.handle();
    if (window == nullptr) {
        return;
    }

    const double scroll = window_.consumeScrollOffset();
    if (scroll != 0.0) {
        orbitDistance_ = std::clamp(orbitDistance_ * static_cast<float>(std::pow(0.88F, scroll)), 2.0F, 90.0F);
    }

    double mouseX = 0.0;
    double mouseY = 0.0;
    glfwGetCursorPos(window, &mouseX, &mouseY);
    const bool leftDown = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    if (leftDown) {
        if (mouseDragging_) {
            const double deltaX = mouseX - lastMouseX_;
            const double deltaY = mouseY - lastMouseY_;
            orbitYaw_ -= static_cast<float>(deltaX) * 0.005F;
            orbitPitch_ = std::clamp(orbitPitch_ + static_cast<float>(deltaY) * 0.005F, -1.35F, 1.35F);
        }
        mouseDragging_ = true;
    } else {
        mouseDragging_ = false;
    }
    lastMouseX_ = mouseX;
    lastMouseY_ = mouseY;

    const float panSpeed = 14.0F * std::clamp(deltaSeconds, 0.0F, 0.1F);
    const glm::vec3 forward = glm::normalize(camera_.forward());
    const glm::vec3 forwardGround = glm::length(glm::vec2(forward.x, forward.z)) > 0.001F
            ? glm::normalize(glm::vec3(forward.x, 0.0F, forward.z))
            : glm::vec3(0.0F, 0.0F, -1.0F);
    const glm::vec3 right = glm::normalize(glm::cross(forwardGround, glm::vec3(0.0F, 1.0F, 0.0F)));

    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) {
        orbitTarget_ += forwardGround * panSpeed;
    }
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) {
        orbitTarget_ -= forwardGround * panSpeed;
    }
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) {
        orbitTarget_ += right * panSpeed;
    }
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) {
        orbitTarget_ -= right * panSpeed;
    }
    if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) {
        orbitTarget_.y += panSpeed;
    }
    if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) {
        orbitTarget_.y -= panSpeed;
    }
    if (glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS) {
        camera_ = initialCamera_;
        resetOrbitFromCamera();
    }
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
        glfwSetWindowShouldClose(window, GLFW_TRUE);
    }

    const glm::vec3 offset(std::cos(orbitPitch_) * std::sin(orbitYaw_) * orbitDistance_,
            std::sin(orbitPitch_) * orbitDistance_, std::cos(orbitPitch_) * std::cos(orbitYaw_) * orbitDistance_);
    camera_.target = orbitTarget_;
    camera_.position = orbitTarget_ + offset;
}
