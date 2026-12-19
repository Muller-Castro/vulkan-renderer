#pragma once

#include <volk.h>

#include "gfx/image_desc.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

class DebugUtils;
class GpuAllocator;
class GpuTimer;
class TransientPool;

enum class ImageUsage {
    Sampled,
    StorageRead,
    StorageWrite,
    TransferSrc,
    TransferDst,
    ColorAttachmentWrite,
    DepthAttachmentWrite,
    DepthAttachmentRead,
};

enum class BufferUsage {
    UniformRead,
    StorageRead,
    StorageWrite,
    VertexRead,
    IndexRead,
    IndirectRead,
    TransferSrc,
    TransferDst,
};

struct ImageAccess {
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access = VK_ACCESS_2_NONE;
    bool write = false;
};

struct BufferAccess {
    VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access = VK_ACCESS_2_NONE;
    bool write = false;
};

ImageAccess makeImageAccess(ImageUsage usage, VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE);
BufferAccess makeBufferAccess(BufferUsage usage, VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE);

// Declarative frame render graph: passes declare resource reads/writes, the graph infers
// dependencies, topologically orders passes, inserts synchronization2 barriers with layout
// transitions, and manages transient images from a per-frame-slot pool.
//
// Dependency contract: per resource, writer passes are ordered in declaration order
// (write-after-write) and every reader is ordered after all writers (read-after-write).
// Resources are expected to have a single writer per frame; multiple writers are supported
// only for sequential overwrites without an intervening reader.
class RenderGraph {
public:
    static constexpr uint32_t kInvalid = 0xFFFFFFFFu;

    struct ImageHandle {
        uint32_t index = kInvalid;
        bool valid() const { return index != kInvalid; }
    };
    struct BufferHandle {
        uint32_t index = kInvalid;
        bool valid() const { return index != kInvalid; }
    };

    struct GraphicsPassDesc {
        std::string name;
        std::vector<ImageHandle> colorAttachments;
        bool clearColor = false;
        VkClearColorValue clearColorValue{};
        ImageHandle depthAttachment{};
        bool clearDepth = false;
        float clearDepthValue = 1.0F;
        bool depthReadOnly = false;
        VkExtent2D renderArea{}; // zero means the extent of the first color/depth attachment
    };

    struct ImageBarrier {
        uint32_t imageIndex = 0;
        VkImageLayout oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkImageLayout newLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkPipelineStageFlags2 srcStage = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 srcAccess = VK_ACCESS_2_NONE;
        VkPipelineStageFlags2 dstStage = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 dstAccess = VK_ACCESS_2_NONE;
        VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    };

    struct BufferBarrier {
        uint32_t bufferIndex = 0;
        VkPipelineStageFlags2 srcStage = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 srcAccess = VK_ACCESS_2_NONE;
        VkPipelineStageFlags2 dstStage = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 dstAccess = VK_ACCESS_2_NONE;
    };

    struct CompiledPassInfo {
        std::string name;
        bool graphics = false;
        std::vector<ImageBarrier> imageBarriers;
        std::vector<BufferBarrier> bufferBarriers;
    };

    struct PassBuilder {
        RenderGraph* graph = nullptr;
        size_t passIndex = 0;

        void readImage(ImageHandle handle, ImageUsage usage, VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE);
        void writeImage(ImageHandle handle, ImageUsage usage, VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE);
        void readImage(ImageHandle handle, ImageAccess access);
        void writeImage(ImageHandle handle, ImageAccess access);
        void readBuffer(BufferHandle handle, BufferUsage usage, VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE);
        void writeBuffer(
                BufferHandle handle, BufferUsage usage, VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE);
        void readBuffer(BufferHandle handle, BufferAccess access);
        void writeBuffer(BufferHandle handle, BufferAccess access);
    };

    using SetupFn = std::function<void(PassBuilder&)>;
    using ExecuteFn = std::function<void(VkCommandBuffer, const RenderGraph&)>;

    RenderGraph() = default;

    void reset();

    ImageHandle importImage(std::string name, VkImage image, VkImageView view, VkFormat format, VkExtent2D extent,
            VkImageAspectFlags aspect, VkImageLayout initialLayout,
            VkImageLayout finalLayout = VK_IMAGE_LAYOUT_UNDEFINED);
    ImageHandle createImage(std::string name, const ImageDesc& desc);
    BufferHandle importBuffer(std::string name, VkBuffer buffer, VkDeviceSize size, VkDeviceSize offset = 0,
            VkDeviceSize range = VK_WHOLE_SIZE);

    void addGraphicsPass(GraphicsPassDesc desc, SetupFn setup, ExecuteFn execute);
    void addComputePass(std::string name, SetupFn setup, ExecuteFn execute);

    void compile();
    void execute(
            VkCommandBuffer cmd, TransientPool& pool, const DebugUtils* debug = nullptr, GpuTimer* timer = nullptr);

    // Split execution for parallel command-buffer recording: resolve resources once, record
    // each pass into its own command buffer (in execution order), then final barriers and
    // release the transient pool.
    size_t passCount() const { return executionOrder_.size(); }
    void resolveResources(TransientPool& pool);
    void recordPass(VkCommandBuffer cmd, size_t orderIndex, const DebugUtils* debug, GpuTimer* timer);
    void recordFinal(VkCommandBuffer cmd, GpuTimer* timer);
    void releaseResources(TransientPool& pool);

    // Resolved physical resources; valid only while an execute() callback is running.
    VkImage image(ImageHandle handle) const { return resolvedImages_[handle.index].image; }
    VkImageView view(ImageHandle handle) const { return resolvedImages_[handle.index].view; }
    VkExtent2D extent(ImageHandle handle) const { return resolvedImages_[handle.index].extent; }
    VkFormat format(ImageHandle handle) const { return resolvedImages_[handle.index].format; }
    VkBuffer buffer(BufferHandle handle) const { return resolvedBuffers_[handle.index]; }

    const std::vector<CompiledPassInfo>& compiledPasses() const { return compiledPassInfo_; }
    const std::vector<ImageBarrier>& finalImageBarriers() const { return finalImageBarriers_; }
    uint64_t transientRequestedBytes() const { return transientRequestedBytes_; }
    uint32_t transientImageCount() const { return transientImageCount_; }

private:
    struct ImageResource {
        std::string name;
        bool imported = false;
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkExtent2D extent{};
        VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
        VkImageLayout initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkImageLayout finalLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        ImageDesc transientDesc{};

        // Synchronization state used during compile().
        VkImageLayout stateLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkPipelineStageFlags2 lastStage = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 lastAccess = VK_ACCESS_2_NONE;
        VkPipelineStageFlags2 writeStage = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 writeAccess = VK_ACCESS_2_NONE;
        bool prevWasWrite = false;
        bool hasPreviousAccess = false;
        int lastPass = -1;
    };

    struct BufferResource {
        std::string name;
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceSize size = 0;
        VkDeviceSize offset = 0;
        VkDeviceSize range = VK_WHOLE_SIZE;

        VkPipelineStageFlags2 lastStage = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 lastAccess = VK_ACCESS_2_NONE;
        VkPipelineStageFlags2 writeStage = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 writeAccess = VK_ACCESS_2_NONE;
        bool prevWasWrite = false;
        bool hasPreviousAccess = false;
    };

    struct Pass {
        std::string name;
        bool graphics = false;
        GraphicsPassDesc graphicsDesc;
        SetupFn setup;
        ExecuteFn execute;
        std::vector<std::pair<ImageHandle, ImageAccess>> imageAccesses;
        std::vector<std::pair<BufferHandle, BufferAccess>> bufferAccesses;
        std::vector<ImageBarrier> imageBarriers;
        std::vector<BufferBarrier> bufferBarriers;
        VkExtent2D renderArea{};
    };

    struct ResolvedImage {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkExtent2D extent{};
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    };

    void compileAccesses();
    std::vector<uint32_t> sortPasses() const;
    void compileBarriers(const std::vector<uint32_t>& order);
    void emitBarriers(VkCommandBuffer cmd, const Pass& pass) const;
    void emitFinalBarriers(VkCommandBuffer cmd) const;

    std::vector<ImageResource> images_;
    std::vector<BufferResource> buffers_;
    std::vector<Pass> passes_;
    std::vector<uint32_t> executionOrder_;
    std::vector<ImageBarrier> finalImageBarriers_;
    std::vector<CompiledPassInfo> compiledPassInfo_;
    std::vector<ResolvedImage> resolvedImages_;
    std::vector<VkBuffer> resolvedBuffers_;
    uint64_t transientRequestedBytes_ = 0;
    uint32_t transientImageCount_ = 0;
};
