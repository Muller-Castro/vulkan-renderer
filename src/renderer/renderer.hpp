#pragma once

#include <volk.h>

#include "core/gpu_allocator.hpp"
#include "core/pipeline_cache.hpp"
#include "gfx/gpu_timer.hpp"
#include "gfx/render_graph.hpp"
#include "gfx/transient_pool.hpp"
#include "jobs/job_system.hpp"
#include "math/camera.hpp"
#include "math/frustum.hpp"
#include "math/shadow_fit.hpp"
#include "scene/scene.hpp"
#include "util/cli.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class Swapchain;
class VulkanContext;

// Owns GPU scene resources, pipelines, descriptor layouts, per-frame-in-flight resources and
// records the full forward+ frame through the render graph.
class Renderer {
public:
    struct Config {
        VulkanContext* context = nullptr;
        GpuAllocator* allocator = nullptr;
        Swapchain* swapchain = nullptr; // nullptr in headless mode
        CliOptions options;
        Scene scene;
        uint32_t width = 1280;
        uint32_t height = 720;
    };

    struct PassTiming {
        std::string name;
        double milliseconds = 0.0;
    };

    struct Stats {
        double gpuTotalMs = 0.0;
        double cpuFrameMs = 0.0;
        std::vector<PassTiming> passTimings;
        uint32_t visibleInstances = 0;
        uint32_t shadowVisibleInstances = 0;
        uint32_t totalInstances = 0;
        uint64_t transientRequestedBytes = 0;
        uint64_t transientPooledBytes = 0;
    };

    Renderer() = default;
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void init(Config config);
    void shutdown();

    // Returns false when the swapchain is out of date and the caller must recreate it.
    bool renderFrame(
            const Camera& camera, float timeSeconds, bool captureScreenshot, const std::string& screenshotPath);

    const Stats& stats() const { return stats_; }
    VkFormat targetFormat() const { return targetFormat_; }
    uint32_t instanceCount() const { return instanceCount_; }
    uint32_t lightCount() const { return lightCount_; }

private:
    struct FrameSlot {
        VkCommandPool commandPool = VK_NULL_HANDLE;
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        std::vector<VkCommandPool> passCommandPools;
        std::vector<VkCommandBuffer> passCommandBuffers;
        VkFence fence = VK_NULL_HANDLE;
        VkSemaphore imageAvailable = VK_NULL_HANDLE;
        VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
        TransientPool transientPool;
        GpuTimer timer;
        GpuAllocator::Buffer frameUbo;
        FrameUniforms* uboMapped = nullptr;
        GpuAllocator::Buffer visibleInstances;
        uint32_t* visibleMapped = nullptr;
        GpuAllocator::Buffer indirect;
        VkDrawIndexedIndirectCommand* indirectMapped = nullptr;
        GpuAllocator::Buffer meshCounters;
        GpuAllocator::Buffer cullStats;
        uint32_t* statsMapped = nullptr;
        GpuAllocator::Buffer shadowVisibleInstances;
        uint32_t* shadowVisibleMapped = nullptr;
        GpuAllocator::Buffer shadowIndirect;
        VkDrawIndexedIndirectCommand* shadowIndirectMapped = nullptr;
        GpuAllocator::Buffer shadowMeshCounters;
        GpuAllocator::Buffer shadowCullStats;
        uint32_t* shadowStatsMapped = nullptr;
        GpuAllocator::Buffer tileCounts;
        GpuAllocator::Buffer tileIndices;
        RenderGraph graph;
        bool hasPendingTimings = false;
        double pendingCpuFrameMs = 0.0;
    };

    void createDescriptorLayouts();
    void createPipelines();
    void uploadScene();
    GpuAllocator::Image uploadTexture(const TextureData& texture);
    void createShadowMap();
    void createFrameSlots();
    void createSlotTileBuffers(FrameSlot& slot, VkExtent2D extent);
    void destroySlotBuffers(FrameSlot& slot);
    void resetTransientPools(VkExtent2D extent);
    void ensureReadbackBuffer(VkExtent2D extent);
    void releaseReadbackBuffer();
    void collectTimerResults(FrameSlot& slot);
    void writeScreenshot(const std::string& path);
    void cpuCullInstances(FrameSlot& slot, const Frustum& frustum, const Frustum& shadowFrustum, bool shadowCull);

    VkDescriptorSet allocateDescriptorSet(FrameSlot& slot, VkDescriptorSetLayout layout);
    void writeBufferDescriptor(VkDescriptorSet set, uint32_t binding, VkDescriptorType type, VkBuffer buffer,
            VkDeviceSize offset = 0, VkDeviceSize range = VK_WHOLE_SIZE);
    void writeImageDescriptor(VkDescriptorSet set, uint32_t binding, VkDescriptorType type, VkImageView view,
            VkImageLayout layout, VkSampler sampler = VK_NULL_HANDLE);
    void writeImageArrayDescriptor(VkDescriptorSet set, uint32_t binding, VkDescriptorType type,
            const std::vector<VkDescriptorImageInfo>& infos);

    VulkanContext* context_ = nullptr;
    GpuAllocator* allocator_ = nullptr;
    Swapchain* swapchain_ = nullptr;
    PipelineCache pipelineCache_;
    CliOptions options_;
    Scene scene_;
    std::unique_ptr<JobSystem> jobs_;

    VkFormat targetFormat_ = VK_FORMAT_UNDEFINED;
    VkExtent2D targetExtent_{};
    GpuAllocator::Image offscreenTarget_;
    GpuAllocator::Buffer readbackBuffer_;
    VkExtent2D readbackExtent_{};
    DirectionalShadowFit shadowFit_{};

    uint32_t instanceCount_ = 0;
    uint32_t meshCount_ = 0;
    uint32_t lightCount_ = 0;

    GpuAllocator::Buffer vertexBuffer_;
    GpuAllocator::Buffer indexBuffer_;
    GpuAllocator::Buffer instanceBuffer_;
    GpuAllocator::Buffer materialBuffer_;
    GpuAllocator::Buffer lightBuffer_;
    GpuAllocator::Buffer meshInfoBuffer_;
    GpuAllocator::Buffer shadowIndirectBuffer_;
    std::vector<GpuAllocator::Image> textures_;
    GpuAllocator::Image shadowMap_;

    VkSampler linearRepeatSampler_ = VK_NULL_HANDLE;
    VkSampler linearClampSampler_ = VK_NULL_HANDLE;
    VkSampler shadowSampler_ = VK_NULL_HANDLE;

    VkDescriptorSetLayout geometrySetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout meshCullSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout lightCullSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout forwardSet0Layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout forwardSet1Layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout postSet0Layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout postSet1Layout_ = VK_NULL_HANDLE;

    VkPipelineLayout depthPipelineLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout meshCullPipelineLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout lightCullPipelineLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout forwardPipelineLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout postPipelineLayout_ = VK_NULL_HANDLE;

    VkPipeline shadowPipeline_ = VK_NULL_HANDLE;
    VkPipeline prepassPipeline_ = VK_NULL_HANDLE;
    VkPipeline forwardWithPrepassPipeline_ = VK_NULL_HANDLE;
    VkPipeline forwardNoPrepassPipeline_ = VK_NULL_HANDLE;
    VkPipeline bloomDownPipeline_ = VK_NULL_HANDLE;
    VkPipeline bloomUpPipeline_ = VK_NULL_HANDLE;
    VkPipeline tonemapPipeline_ = VK_NULL_HANDLE;
    VkPipeline meshCullPipeline_ = VK_NULL_HANDLE;
    VkPipeline buildIndirectPipeline_ = VK_NULL_HANDLE;
    VkPipeline shadowCullPipeline_ = VK_NULL_HANDLE;
    VkPipeline lightCullPipeline_ = VK_NULL_HANDLE;

    std::array<FrameSlot, kMaxFramesInFlight> slots_{};
    uint32_t frameCounter_ = 0;
    Stats stats_;
    std::mutex descriptorMutex_;
    static constexpr uint32_t kMaxRecordedPasses = 32;
};
