#include "renderer/renderer.hpp"

#include "core/debug_utils.hpp"
#include "core/pipeline.hpp"
#include "core/swapchain.hpp"
#include "core/vulkan_context.hpp"
#include "gfx/image_desc.hpp"
#include "util/log.hpp"
#include "util/platform.hpp"
#include "util/vk_check.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>

namespace {

VkVertexInputBindingDescription vertexBinding() {
    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(Vertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    return binding;
}

std::array<VkVertexInputAttributeDescription, 3> vertexAttributes() {
    return { {
            { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(Vertex, position)) },
            { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(Vertex, normal)) },
            { 2, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(Vertex, uv)) },
    } };
}

VkClearColorValue blackClearColor() {
    VkClearColorValue value{};
    value.float32[0] = 0.0F;
    value.float32[1] = 0.0F;
    value.float32[2] = 0.0F;
    value.float32[3] = 1.0F;
    return value;
}

VkClearColorValue skyClearColor() {
    VkClearColorValue value{};
    value.float32[0] = 0.020F;
    value.float32[1] = 0.032F;
    value.float32[2] = 0.058F;
    value.float32[3] = 1.0F;
    return value;
}

} // namespace

Renderer::~Renderer() {
    shutdown();
}

void Renderer::init(Config config) {
    context_ = config.context;
    allocator_ = config.allocator;
    swapchain_ = config.swapchain;
    options_ = config.options;
    scene_ = std::move(config.scene);

    instanceCount_ = static_cast<uint32_t>(scene_.instances.size());
    meshCount_ = static_cast<uint32_t>(scene_.meshes.size());
    lightCount_ = static_cast<uint32_t>(scene_.lights.size());

    const uint32_t workers = options_.singleThreaded ? 0U : std::max(1U, std::thread::hardware_concurrency());
    jobs_ = std::make_unique<JobSystem>(workers);

    shadowFit_ = fitDirectionalShadowMap(scene_.lightDirection, scene_.shadowBounds, kShadowMapSize);

    if (swapchain_ != nullptr) {
        targetFormat_ = swapchain_->format();
        targetExtent_ = swapchain_->extent();
    } else {
        targetFormat_ = VK_FORMAT_R8G8B8A8_SRGB;
        targetExtent_ = { config.width, config.height };
    }

    // Headless extents come straight from the CLI, so reject anything the device cannot
    // allocate before creating images and per-tile buffers (a huge extent otherwise stalls
    // inside the allocator instead of failing fast).
    const uint32_t maxDimension = context_->deviceProperties().limits.maxImageDimension2D;
    if (targetExtent_.width == 0 || targetExtent_.height == 0 || targetExtent_.width > maxDimension ||
            targetExtent_.height > maxDimension) {
        util::fatal("Render resolution {}x{} is outside the device limit of {}x{} (maxImageDimension2D)",
                targetExtent_.width, targetExtent_.height, maxDimension, maxDimension);
    }

    uploadScene();
    createShadowMap();

    // Samplers.
    auto createSampler = [&](VkFilter filter, VkSamplerAddressMode addressMode) {
        VkSamplerCreateInfo samplerInfo{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        samplerInfo.magFilter = filter;
        samplerInfo.minFilter = filter;
        samplerInfo.mipmapMode =
                filter == VK_FILTER_LINEAR ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        samplerInfo.addressModeU = addressMode;
        samplerInfo.addressModeV = addressMode;
        samplerInfo.addressModeW = addressMode;
        samplerInfo.maxLod = VK_LOD_CLAMP_NONE;
        VkSampler sampler = VK_NULL_HANDLE;
        VK_CHECK(vkCreateSampler(context_->device(), &samplerInfo, nullptr, &sampler));
        return sampler;
    };
    linearRepeatSampler_ = createSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT);
    linearClampSampler_ = createSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);

    VkFormatProperties shadowFormatProperties{};
    vkGetPhysicalDeviceFormatProperties(context_->physicalDevice(), shadowMap_.format, &shadowFormatProperties);
    const VkFilter shadowFilter =
            (shadowFormatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0
            ? VK_FILTER_LINEAR
            : VK_FILTER_NEAREST;
    shadowSampler_ = createSampler(shadowFilter, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);

    pipelineCache_.init(*context_, options_.pipelineCache);
    createDescriptorLayouts();
    const auto pipelineStart = std::chrono::steady_clock::now();
    createPipelines();
    const double pipelineMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - pipelineStart).count();
    util::info("Pipelines created in {:.2f} ms", pipelineMs);
    createFrameSlots();

    if (swapchain_ == nullptr) {
        offscreenTarget_ = allocator_->createImage(VK_FORMAT_R8G8B8A8_SRGB, targetExtent_,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        context_->debug().setObjectName(
                VK_OBJECT_TYPE_IMAGE, reinterpret_cast<uint64_t>(offscreenTarget_.handle), "offscreen color target");
        targetFormat_ = VK_FORMAT_R8G8B8A8_SRGB;
    }

    util::info("Renderer initialized: {} instances, {} meshes, {} point lights, {} textures", instanceCount_,
            meshCount_, lightCount_, textures_.size());
}

void Renderer::shutdown() {
    if (context_ == nullptr || context_->device() == VK_NULL_HANDLE) {
        return;
    }
    const VkDevice device = context_->device();
    vkDeviceWaitIdle(device);

    auto destroyPipeline = [&](VkPipeline& pipeline) {
        if (pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
        }
    };
    destroyPipeline(shadowPipeline_);
    destroyPipeline(prepassPipeline_);
    destroyPipeline(forwardWithPrepassPipeline_);
    destroyPipeline(forwardNoPrepassPipeline_);
    destroyPipeline(bloomDownPipeline_);
    destroyPipeline(bloomUpPipeline_);
    destroyPipeline(tonemapPipeline_);
    destroyPipeline(meshCullPipeline_);
    destroyPipeline(buildIndirectPipeline_);
    destroyPipeline(shadowCullPipeline_);
    destroyPipeline(lightCullPipeline_);
    pipelineCache_.shutdown();

    auto destroyPipelineLayout = [&](VkPipelineLayout& layout) {
        if (layout != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(device, layout, nullptr);
            layout = VK_NULL_HANDLE;
        }
    };
    destroyPipelineLayout(depthPipelineLayout_);
    destroyPipelineLayout(meshCullPipelineLayout_);
    destroyPipelineLayout(lightCullPipelineLayout_);
    destroyPipelineLayout(forwardPipelineLayout_);
    destroyPipelineLayout(postPipelineLayout_);

    auto destroySetLayout = [&](VkDescriptorSetLayout& layout) {
        if (layout != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(device, layout, nullptr);
            layout = VK_NULL_HANDLE;
        }
    };
    destroySetLayout(geometrySetLayout_);
    destroySetLayout(meshCullSetLayout_);
    destroySetLayout(lightCullSetLayout_);
    destroySetLayout(forwardSet0Layout_);
    destroySetLayout(forwardSet1Layout_);
    destroySetLayout(postSet0Layout_);
    destroySetLayout(postSet1Layout_);

    for (FrameSlot& slot : slots_) {
        slot.timer.shutdown();
        slot.transientPool.shutdown();
        if (slot.descriptorPool != VK_NULL_HANDLE) {
            vkDestroyDescriptorPool(device, slot.descriptorPool, nullptr);
            slot.descriptorPool = VK_NULL_HANDLE;
        }
        if (slot.imageAvailable != VK_NULL_HANDLE) {
            vkDestroySemaphore(device, slot.imageAvailable, nullptr);
            slot.imageAvailable = VK_NULL_HANDLE;
        }
        if (slot.fence != VK_NULL_HANDLE) {
            vkDestroyFence(device, slot.fence, nullptr);
            slot.fence = VK_NULL_HANDLE;
        }
        for (VkCommandPool pool : slot.passCommandPools) {
            vkDestroyCommandPool(device, pool, nullptr);
        }
        slot.passCommandPools.clear();
        slot.passCommandBuffers.clear();
        if (slot.commandPool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(device, slot.commandPool, nullptr);
            slot.commandPool = VK_NULL_HANDLE;
            slot.commandBuffer = VK_NULL_HANDLE;
        }
        destroySlotBuffers(slot);
    }

    allocator_->destroyBuffer(readbackBuffer_);
    readbackBuffer_ = GpuAllocator::Buffer{};
    readbackExtent_ = {};

    for (GpuAllocator::Image& texture : textures_) {
        allocator_->destroyImage(texture);
    }
    textures_.clear();
    allocator_->destroyImage(shadowMap_);
    allocator_->destroyImage(offscreenTarget_);
    allocator_->destroyBuffer(vertexBuffer_);
    allocator_->destroyBuffer(indexBuffer_);
    allocator_->destroyBuffer(instanceBuffer_);
    allocator_->destroyBuffer(materialBuffer_);
    allocator_->destroyBuffer(lightBuffer_);
    allocator_->destroyBuffer(meshInfoBuffer_);
    allocator_->destroyBuffer(shadowIndirectBuffer_);

    if (linearRepeatSampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, linearRepeatSampler_, nullptr);
        linearRepeatSampler_ = VK_NULL_HANDLE;
    }
    if (linearClampSampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, linearClampSampler_, nullptr);
        linearClampSampler_ = VK_NULL_HANDLE;
    }
    if (shadowSampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, shadowSampler_, nullptr);
        shadowSampler_ = VK_NULL_HANDLE;
    }

    jobs_.reset();
    context_ = nullptr;
    allocator_ = nullptr;
    swapchain_ = nullptr;
}

void Renderer::createDescriptorLayouts() {
    const VkDevice device = context_->device();
    const VkShaderStageFlags allGraphics = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    auto binding = [](uint32_t index, VkDescriptorType type, uint32_t count, VkShaderStageFlags stages) {
        VkDescriptorSetLayoutBinding result{};
        result.binding = index;
        result.descriptorType = type;
        result.descriptorCount = count;
        result.stageFlags = stages;
        return result;
    };

    {
        const VkDescriptorSetLayoutBinding bindings[] = {
            binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT),
            binding(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT),
            binding(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT),
        };
        geometrySetLayout_ = createDescriptorSetLayout(device, bindings);
    }
    {
        const VkDescriptorSetLayoutBinding bindings[] = {
            binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
            binding(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
            binding(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
            binding(3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
            binding(4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
            binding(5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
        };
        meshCullSetLayout_ = createDescriptorSetLayout(device, bindings);
    }
    {
        const VkDescriptorSetLayoutBinding bindings[] = {
            binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
            binding(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
            binding(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
            binding(3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT),
        };
        lightCullSetLayout_ = createDescriptorSetLayout(device, bindings);
    }
    {
        const VkDescriptorSetLayoutBinding bindings[] = {
            binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, allGraphics),
            binding(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT),
            binding(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT),
            binding(3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
            binding(4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
            binding(5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
            binding(6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
        };
        forwardSet0Layout_ = createDescriptorSetLayout(device, bindings);
    }
    {
        const VkDescriptorSetLayoutBinding bindings[] = {
            binding(0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kMaxTextures, VK_SHADER_STAGE_FRAGMENT_BIT),
            binding(1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
            binding(2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
            binding(3, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
        };
        forwardSet1Layout_ = createDescriptorSetLayout(device, bindings);
    }
    {
        const VkDescriptorSetLayoutBinding bindings[] = {
            binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
        };
        postSet0Layout_ = createDescriptorSetLayout(device, bindings);
    }
    {
        const VkDescriptorSetLayoutBinding bindings[] = {
            binding(0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
            binding(1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
            binding(2, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT),
        };
        postSet1Layout_ = createDescriptorSetLayout(device, bindings);
    }

    const VkPushConstantRange depthPush{ VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(uint32_t) };
    const VkPushConstantRange postPush{ VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(uint32_t) };
    {
        const VkDescriptorSetLayout sets[] = { geometrySetLayout_ };
        const VkPushConstantRange pushes[] = { depthPush };
        depthPipelineLayout_ = createPipelineLayout(device, sets, pushes);
    }
    {
        const VkDescriptorSetLayout sets[] = { meshCullSetLayout_ };
        meshCullPipelineLayout_ = createPipelineLayout(device, sets);
    }
    {
        const VkDescriptorSetLayout sets[] = { lightCullSetLayout_ };
        lightCullPipelineLayout_ = createPipelineLayout(device, sets);
    }
    {
        const VkDescriptorSetLayout sets[] = { forwardSet0Layout_, forwardSet1Layout_ };
        forwardPipelineLayout_ = createPipelineLayout(device, sets);
    }
    {
        const VkDescriptorSetLayout sets[] = { postSet0Layout_, postSet1Layout_ };
        const VkPushConstantRange pushes[] = { postPush };
        postPipelineLayout_ = createPipelineLayout(device, sets, pushes);
    }
}

void Renderer::createPipelines() {
    const VkDevice device = context_->device();
    const VkPipelineCache cache = pipelineCache_.handle();
    const VkVertexInputBindingDescription binding = vertexBinding();
    const auto attributes = vertexAttributes();

    auto createGraphics = [&](GraphicsPipelineDesc desc) {
        desc.pipelineCache = cache;
        return createGraphicsPipeline(device, desc);
    };

    auto destroyModule = [&](VkShaderModule& module) {
        if (module != VK_NULL_HANDLE) {
            vkDestroyShaderModule(device, module, nullptr);
            module = VK_NULL_HANDLE;
        }
    };

    // Depth-only pipelines (shadow + depth pre-pass share the shader/layout).
    {
        VkShaderModule vert = loadShaderModule(device, "depth.vert.spv");
        GraphicsPipelineDesc depthDesc;
        depthDesc.layout = depthPipelineLayout_;
        depthDesc.vertexShader = vert;
        depthDesc.colorAttachmentCount = 0;
        depthDesc.depthFormat = VK_FORMAT_D32_SFLOAT;
        depthDesc.vertexBindings = &binding;
        depthDesc.vertexBindingCount = 1;
        depthDesc.vertexAttributes = attributes.data();
        depthDesc.vertexAttributeCount = 1; // only POSITION is consumed by depth.vert
        depthDesc.depthTest = true;
        depthDesc.depthWrite = true;
        depthDesc.depthCompareOp = VK_COMPARE_OP_LESS;
        depthDesc.cullMode = VK_CULL_MODE_NONE;

        depthDesc.depthBias = true;
        depthDesc.depthBiasConstant = 1.25F;
        depthDesc.depthBiasSlope = 1.75F;
        shadowPipeline_ = createGraphics(depthDesc);

        depthDesc.depthBias = false;
        depthDesc.depthBiasConstant = 0.0F;
        depthDesc.depthBiasSlope = 0.0F;
        prepassPipeline_ = createGraphics(depthDesc);
        destroyModule(vert);
    }

    // Forward PBR pipelines.
    {
        VkShaderModule vert = loadShaderModule(device, "forward.vert.spv");
        VkShaderModule frag = loadShaderModule(device, "forward.frag.spv");
        const VkFormat hdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
        GraphicsPipelineDesc forwardDesc;
        forwardDesc.layout = forwardPipelineLayout_;
        forwardDesc.vertexShader = vert;
        forwardDesc.fragmentShader = frag;
        forwardDesc.colorAttachmentCount = 1;
        forwardDesc.colorFormats = &hdrFormat;
        forwardDesc.depthFormat = VK_FORMAT_D32_SFLOAT;
        forwardDesc.vertexBindings = &binding;
        forwardDesc.vertexBindingCount = 1;
        forwardDesc.vertexAttributes = attributes.data();
        forwardDesc.vertexAttributeCount = static_cast<uint32_t>(attributes.size());
        forwardDesc.depthTest = true;
        forwardDesc.depthWrite = false;
        forwardDesc.depthCompareOp = VK_COMPARE_OP_EQUAL;
        forwardDesc.cullMode = VK_CULL_MODE_NONE;
        forwardWithPrepassPipeline_ = createGraphics(forwardDesc);

        forwardDesc.depthWrite = true;
        forwardDesc.depthCompareOp = VK_COMPARE_OP_LESS;
        forwardNoPrepassPipeline_ = createGraphics(forwardDesc);
        destroyModule(vert);
        destroyModule(frag);
    }

    // Fullscreen post-processing pipelines.
    {
        VkShaderModule vert = loadShaderModule(device, "fullscreen.vert.spv");
        VkShaderModule bloomDownFrag = loadShaderModule(device, "bloom_downsample.frag.spv");
        VkShaderModule bloomUpFrag = loadShaderModule(device, "bloom_upsample.frag.spv");
        VkShaderModule tonemapFrag = loadShaderModule(device, "tonemap.frag.spv");
        const VkFormat hdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

        GraphicsPipelineDesc postDesc;
        postDesc.layout = postPipelineLayout_;
        postDesc.vertexShader = vert;
        postDesc.colorAttachmentCount = 1;
        postDesc.colorFormats = &hdrFormat;
        postDesc.cullMode = VK_CULL_MODE_NONE;

        postDesc.fragmentShader = bloomDownFrag;
        bloomDownPipeline_ = createGraphics(postDesc);
        postDesc.fragmentShader = bloomUpFrag;
        bloomUpPipeline_ = createGraphics(postDesc);

        postDesc.fragmentShader = tonemapFrag;
        postDesc.colorFormats = &targetFormat_;
        tonemapPipeline_ = createGraphics(postDesc);

        destroyModule(vert);
        destroyModule(bloomDownFrag);
        destroyModule(bloomUpFrag);
        destroyModule(tonemapFrag);
    }

    // Compute pipelines.
    {
        VkShaderModule meshCullShader = loadShaderModule(device, "mesh_cull.comp.spv");
        meshCullPipeline_ = createComputePipeline(device, meshCullPipelineLayout_, meshCullShader, cache);
        destroyModule(meshCullShader);

        VkShaderModule buildIndirectShader = loadShaderModule(device, "build_indirect.comp.spv");
        buildIndirectPipeline_ = createComputePipeline(device, meshCullPipelineLayout_, buildIndirectShader, cache);
        destroyModule(buildIndirectShader);

        VkShaderModule shadowCullShader = loadShaderModule(device, "shadow_cull.comp.spv");
        shadowCullPipeline_ = createComputePipeline(device, meshCullPipelineLayout_, shadowCullShader, cache);
        destroyModule(shadowCullShader);

        VkShaderModule lightCullShader = loadShaderModule(device, "light_cull.comp.spv");
        lightCullPipeline_ = createComputePipeline(device, lightCullPipelineLayout_, lightCullShader, cache);
        destroyModule(lightCullShader);
    }
}

GpuAllocator::Image Renderer::uploadTexture(const TextureData& texture) {
    const uint32_t maxDimension = std::max(texture.width, texture.height);
    uint32_t mipLevels = 1;
    for (uint32_t size = maxDimension; size > 1; size >>= 1) {
        ++mipLevels;
    }
    VkFormat format = texture.sRGB ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (mipLevels > 1) {
        usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }
    GpuAllocator::Image image = allocator_->createImage(
            format, { texture.width, texture.height }, usage, VK_IMAGE_ASPECT_COLOR_BIT, mipLevels);
    allocator_->uploadImage(image, texture.pixels.data(), texture.pixels.size());
    return image;
}

void Renderer::uploadScene() {
    if (scene_.textures.empty()) {
        util::fatal("Scene has no textures; the forward pass requires at least one");
    }
    if (scene_.textures.size() > kMaxTextures) {
        util::fatal(
                "Scene uses {} textures, exceeding the {} texture slot limit", scene_.textures.size(), kMaxTextures);
    }
    for (const TextureData& texture : scene_.textures) {
        textures_.push_back(uploadTexture(texture));
    }

    vertexBuffer_ = allocator_->createDeviceBuffer(
            scene_.vertices.data(), scene_.vertices.size() * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    indexBuffer_ = allocator_->createDeviceBuffer(
            scene_.indices.data(), scene_.indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    instanceBuffer_ = allocator_->createDeviceBuffer(scene_.instances.data(),
            scene_.instances.size() * sizeof(InstanceData), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    materialBuffer_ = allocator_->createDeviceBuffer(scene_.materials.data(),
            scene_.materials.size() * sizeof(MaterialData), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    lightBuffer_ = allocator_->createDeviceBuffer(
            scene_.lights.data(), scene_.lights.size() * sizeof(PointLight), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    meshInfoBuffer_ = allocator_->createDeviceBuffer(
            scene_.meshes.data(), scene_.meshes.size() * sizeof(MeshInfo), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);

    std::vector<VkDrawIndexedIndirectCommand> shadowCommands;
    shadowCommands.reserve(meshCount_);
    for (const MeshInfo& mesh : scene_.meshes) {
        VkDrawIndexedIndirectCommand command{};
        command.indexCount = mesh.indexCount;
        command.instanceCount = mesh.instanceCount;
        command.firstIndex = mesh.firstIndex;
        command.vertexOffset = 0;
        command.firstInstance = mesh.firstInstance;
        shadowCommands.push_back(command);
    }
    shadowIndirectBuffer_ = allocator_->createDeviceBuffer(shadowCommands.data(),
            shadowCommands.size() * sizeof(VkDrawIndexedIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
}

void Renderer::createShadowMap() {
    shadowMap_ = allocator_->createImage(VK_FORMAT_D32_SFLOAT, { kShadowMapSize, kShadowMapSize },
            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    context_->debug().setObjectName(
            VK_OBJECT_TYPE_IMAGE, reinterpret_cast<uint64_t>(shadowMap_.handle), "shadow map 2048");
}

void Renderer::createSlotTileBuffers(FrameSlot& slot, VkExtent2D extent) {
    const uint32_t tilesX = (extent.width + kTileSize - 1) / kTileSize;
    const uint32_t tilesY = (extent.height + kTileSize - 1) / kTileSize;
    const uint32_t tileCount = tilesX * tilesY;
    slot.tileCounts = allocator_->createBuffer(static_cast<VkDeviceSize>(tileCount) * sizeof(uint32_t),
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_AUTO);
    slot.tileIndices =
            allocator_->createBuffer(static_cast<VkDeviceSize>(tileCount) * kMaxLightsPerTile * sizeof(uint32_t),
                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VMA_MEMORY_USAGE_AUTO);
}

void Renderer::destroySlotBuffers(FrameSlot& slot) {
    allocator_->destroyBuffer(slot.frameUbo);
    allocator_->destroyBuffer(slot.visibleInstances);
    allocator_->destroyBuffer(slot.indirect);
    allocator_->destroyBuffer(slot.meshCounters);
    allocator_->destroyBuffer(slot.cullStats);
    allocator_->destroyBuffer(slot.shadowVisibleInstances);
    allocator_->destroyBuffer(slot.shadowIndirect);
    allocator_->destroyBuffer(slot.shadowMeshCounters);
    allocator_->destroyBuffer(slot.shadowCullStats);
    allocator_->destroyBuffer(slot.tileCounts);
    allocator_->destroyBuffer(slot.tileIndices);
    slot.uboMapped = nullptr;
    slot.visibleMapped = nullptr;
    slot.indirectMapped = nullptr;
    slot.statsMapped = nullptr;
    slot.shadowVisibleMapped = nullptr;
    slot.shadowIndirectMapped = nullptr;
    slot.shadowStatsMapped = nullptr;
}

void Renderer::createFrameSlots() {
    const VkDevice device = context_->device();
    for (FrameSlot& slot : slots_) {
        VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = context_->graphicsQueueFamily();
        VK_CHECK(vkCreateCommandPool(device, &poolInfo, nullptr, &slot.commandPool));

        VkCommandBufferAllocateInfo cmdInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        cmdInfo.commandPool = slot.commandPool;
        cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cmdInfo.commandBufferCount = 1;
        VK_CHECK(vkAllocateCommandBuffers(device, &cmdInfo, &slot.commandBuffer));

        // Each parallel-recorded pass owns its command pool so the validation layer's
        // threading checks never see concurrent use of a shared pool object.
        slot.passCommandPools.resize(kMaxRecordedPasses);
        slot.passCommandBuffers.resize(kMaxRecordedPasses);
        for (uint32_t i = 0; i < kMaxRecordedPasses; ++i) {
            VkCommandPoolCreateInfo passPoolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
            passPoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            passPoolInfo.queueFamilyIndex = context_->graphicsQueueFamily();
            VK_CHECK(vkCreateCommandPool(device, &passPoolInfo, nullptr, &slot.passCommandPools[i]));
            VkCommandBufferAllocateInfo passCmdInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
            passCmdInfo.commandPool = slot.passCommandPools[i];
            passCmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            passCmdInfo.commandBufferCount = 1;
            VK_CHECK(vkAllocateCommandBuffers(device, &passCmdInfo, &slot.passCommandBuffers[i]));
        }

        VkFenceCreateInfo fenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        VK_CHECK(vkCreateFence(device, &fenceInfo, nullptr, &slot.fence));

        VkSemaphoreCreateInfo semaphoreInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        VK_CHECK(vkCreateSemaphore(device, &semaphoreInfo, nullptr, &slot.imageAvailable));

        const VkDescriptorPoolSize poolSizes[] = {
            { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 24 },
            { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 40 },
            { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 80 },
            { VK_DESCRIPTOR_TYPE_SAMPLER, 20 },
        };
        VkDescriptorPoolCreateInfo descriptorPoolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
        descriptorPoolInfo.maxSets = 32;
        descriptorPoolInfo.poolSizeCount = static_cast<uint32_t>(std::size(poolSizes));
        descriptorPoolInfo.pPoolSizes = poolSizes;
        VK_CHECK(vkCreateDescriptorPool(device, &descriptorPoolInfo, nullptr, &slot.descriptorPool));

        slot.timer.init(*context_, 66);
        slot.transientPool.init(*allocator_);

        slot.frameUbo = allocator_->createHostBuffer(sizeof(FrameUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true);
        slot.uboMapped = static_cast<FrameUniforms*>(slot.frameUbo.mapped);

        slot.visibleInstances =
                allocator_->createHostBuffer(static_cast<VkDeviceSize>(std::max(instanceCount_, 1U)) * sizeof(uint32_t),
                        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
        slot.visibleMapped = static_cast<uint32_t*>(slot.visibleInstances.mapped);

        slot.indirect = allocator_->createHostBuffer(
                static_cast<VkDeviceSize>(std::max(meshCount_, 1U)) * sizeof(VkDrawIndexedIndirectCommand),
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, true);
        slot.indirectMapped = static_cast<VkDrawIndexedIndirectCommand*>(slot.indirect.mapped);

        slot.meshCounters =
                allocator_->createBuffer(static_cast<VkDeviceSize>(std::max(meshCount_, 1U)) * sizeof(uint32_t),
                        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_AUTO);
        // Written by the cull compute shader (or the CPU fallback) and read back by the host.
        slot.cullStats = allocator_->createBuffer(2 * sizeof(uint32_t),
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_AUTO,
                VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT, true);
        slot.statsMapped = static_cast<uint32_t*>(slot.cullStats.mapped);

        slot.shadowVisibleInstances =
                allocator_->createHostBuffer(static_cast<VkDeviceSize>(std::max(instanceCount_, 1U)) * sizeof(uint32_t),
                        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
        slot.shadowVisibleMapped = static_cast<uint32_t*>(slot.shadowVisibleInstances.mapped);

        slot.shadowIndirect = allocator_->createHostBuffer(
                static_cast<VkDeviceSize>(std::max(meshCount_, 1U)) * sizeof(VkDrawIndexedIndirectCommand),
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, true);
        slot.shadowIndirectMapped = static_cast<VkDrawIndexedIndirectCommand*>(slot.shadowIndirect.mapped);

        slot.shadowMeshCounters =
                allocator_->createBuffer(static_cast<VkDeviceSize>(std::max(meshCount_, 1U)) * sizeof(uint32_t),
                        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_AUTO);
        slot.shadowCullStats = allocator_->createBuffer(2 * sizeof(uint32_t),
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_AUTO,
                VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT, true);
        slot.shadowStatsMapped = static_cast<uint32_t*>(slot.shadowCullStats.mapped);

        createSlotTileBuffers(slot, targetExtent_);
    }
}

void Renderer::resetTransientPools(VkExtent2D extent) {
    targetExtent_ = extent;
    for (FrameSlot& slot : slots_) {
        slot.transientPool.shutdown();
        slot.transientPool.init(*allocator_);
        allocator_->destroyBuffer(slot.tileCounts);
        allocator_->destroyBuffer(slot.tileIndices);
        slot.tileCounts = GpuAllocator::Buffer{};
        slot.tileIndices = GpuAllocator::Buffer{};
        createSlotTileBuffers(slot, extent);
    }
    releaseReadbackBuffer();
}

void Renderer::ensureReadbackBuffer(VkExtent2D extent) {
    if (readbackBuffer_.handle != VK_NULL_HANDLE && readbackExtent_.width == extent.width &&
            readbackExtent_.height == extent.height) {
        return;
    }
    releaseReadbackBuffer();
    readbackBuffer_ = allocator_->createBuffer(static_cast<VkDeviceSize>(extent.width) * extent.height * 4,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_AUTO,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT, true);
    readbackExtent_ = extent;
}

void Renderer::releaseReadbackBuffer() {
    if (readbackBuffer_.handle != VK_NULL_HANDLE) {
        allocator_->destroyBuffer(readbackBuffer_);
    }
    readbackBuffer_ = GpuAllocator::Buffer{};
    readbackExtent_ = {};
}

void Renderer::collectTimerResults(FrameSlot& slot) {
    const std::vector<double> values = slot.timer.collectMilliseconds();
    const auto& names = slot.graph.compiledPasses();
    stats_.passTimings.clear();
    stats_.gpuTotalMs = 0.0;
    if (values.size() >= 2) {
        const uint32_t passCount = static_cast<uint32_t>((values.size() - 2) / 2);
        stats_.gpuTotalMs = std::max(0.0, values.back() - values.front());
        for (uint32_t i = 0; i < passCount; ++i) {
            const double start = values[1 + 2 * i];
            const double end = values[2 + 2 * i];
            stats_.passTimings.push_back(
                    { i < names.size() ? names[i].name : std::string("pass"), std::max(0.0, end - start) });
        }
    }
    stats_.cpuFrameMs = slot.pendingCpuFrameMs;
    allocator_->invalidateBuffer(slot.cullStats);
    stats_.visibleInstances = slot.statsMapped != nullptr ? slot.statsMapped[0] : 0;
    if (options_.shadowCull) {
        allocator_->invalidateBuffer(slot.shadowCullStats);
        stats_.shadowVisibleInstances = slot.shadowStatsMapped != nullptr ? slot.shadowStatsMapped[0] : 0;
    } else {
        stats_.shadowVisibleInstances = instanceCount_;
    }
    stats_.totalInstances = instanceCount_;
    stats_.transientRequestedBytes = slot.graph.transientRequestedBytes();
    stats_.transientPooledBytes = slot.transientPool.pooledBytes();
}

VkDescriptorSet Renderer::allocateDescriptorSet(FrameSlot& slot, VkDescriptorSetLayout layout) {
    std::lock_guard<std::mutex> lock(descriptorMutex_);
    VkDescriptorSetAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    allocInfo.descriptorPool = slot.descriptorPool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &layout;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VK_CHECK(vkAllocateDescriptorSets(context_->device(), &allocInfo, &set));
    return set;
}

void Renderer::writeBufferDescriptor(VkDescriptorSet set, uint32_t binding, VkDescriptorType type, VkBuffer buffer,
        VkDeviceSize offset, VkDeviceSize range) {
    std::lock_guard<std::mutex> lock(descriptorMutex_);
    VkDescriptorBufferInfo bufferInfo{};
    bufferInfo.buffer = buffer;
    bufferInfo.offset = offset;
    bufferInfo.range = range;
    VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = type;
    write.pBufferInfo = &bufferInfo;
    vkUpdateDescriptorSets(context_->device(), 1, &write, 0, nullptr);
}

void Renderer::writeImageDescriptor(VkDescriptorSet set, uint32_t binding, VkDescriptorType type, VkImageView view,
        VkImageLayout layout, VkSampler sampler) {
    std::lock_guard<std::mutex> lock(descriptorMutex_);
    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = sampler;
    imageInfo.imageView = view;
    imageInfo.imageLayout = layout;
    VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = type;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(context_->device(), 1, &write, 0, nullptr);
}

void Renderer::writeImageArrayDescriptor(
        VkDescriptorSet set, uint32_t binding, VkDescriptorType type, const std::vector<VkDescriptorImageInfo>& infos) {
    std::lock_guard<std::mutex> lock(descriptorMutex_);
    VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = static_cast<uint32_t>(infos.size());
    write.descriptorType = type;
    write.pImageInfo = infos.data();
    vkUpdateDescriptorSets(context_->device(), 1, &write, 0, nullptr);
}

void Renderer::cpuCullInstances(
        FrameSlot& slot, const Frustum& frustum, const Frustum& shadowFrustum, bool shadowCull) {
    const uint32_t count = instanceCount_;
    std::vector<uint8_t> visible(count, 0);
    std::vector<uint8_t> shadowVisible(shadowCull ? count : 0, 0);
    jobs_->parallelFor(count, 128, [&](uint32_t index) {
        const InstanceData& instance = scene_.instances[index];
        const glm::vec3 center(instance.bounds);
        visible[index] = frustum.intersectsSphere(center, instance.bounds.w) ? 1 : 0;
        if (shadowCull) {
            shadowVisible[index] = shadowFrustum.intersectsSphere(center, instance.bounds.w) ? 1 : 0;
        }
    });

    std::vector<uint32_t> meshVisible(meshCount_, 0);
    std::vector<uint32_t> shadowMeshVisible(shadowCull ? meshCount_ : 0, 0);
    for (uint32_t i = 0; i < count; ++i) {
        const InstanceData& instance = scene_.instances[i];
        const MeshInfo& mesh = scene_.meshes[instance.meshIndex];
        if (visible[i] != 0) {
            const uint32_t slotIndex = meshVisible[instance.meshIndex]++;
            if (slotIndex < mesh.instanceCount) {
                slot.visibleMapped[mesh.firstInstance + slotIndex] = i;
            }
        }
        if (shadowCull && shadowVisible[i] != 0) {
            const uint32_t slotIndex = shadowMeshVisible[instance.meshIndex]++;
            if (slotIndex < mesh.instanceCount) {
                slot.shadowVisibleMapped[mesh.firstInstance + slotIndex] = i;
            }
        }
    }
    uint32_t totalVisible = 0;
    uint32_t totalShadowVisible = 0;
    for (uint32_t m = 0; m < meshCount_; ++m) {
        const MeshInfo& mesh = scene_.meshes[m];
        const uint32_t visibleCount = std::min(meshVisible[m], mesh.instanceCount);
        totalVisible += visibleCount;
        VkDrawIndexedIndirectCommand& command = slot.indirectMapped[m];
        command.indexCount = mesh.indexCount;
        command.instanceCount = visibleCount;
        command.firstIndex = mesh.firstIndex;
        command.vertexOffset = 0;
        command.firstInstance = mesh.firstInstance;

        if (shadowCull) {
            const uint32_t shadowVisibleCount = std::min(shadowMeshVisible[m], mesh.instanceCount);
            totalShadowVisible += shadowVisibleCount;
            VkDrawIndexedIndirectCommand& shadowCommand = slot.shadowIndirectMapped[m];
            shadowCommand.indexCount = mesh.indexCount;
            shadowCommand.instanceCount = shadowVisibleCount;
            shadowCommand.firstIndex = mesh.firstIndex;
            shadowCommand.vertexOffset = 0;
            shadowCommand.firstInstance = mesh.firstInstance;
        }
    }
    slot.statsMapped[0] = totalVisible;
    slot.statsMapped[1] = count;
    allocator_->flushBuffer(slot.visibleInstances);
    allocator_->flushBuffer(slot.indirect);
    allocator_->flushBuffer(slot.cullStats);
    if (shadowCull) {
        slot.shadowStatsMapped[0] = totalShadowVisible;
        slot.shadowStatsMapped[1] = count;
        allocator_->flushBuffer(slot.shadowVisibleInstances);
        allocator_->flushBuffer(slot.shadowIndirect);
        allocator_->flushBuffer(slot.shadowCullStats);
    }
}

bool Renderer::renderFrame(
        const Camera& camera, float timeSeconds, bool captureScreenshot, const std::string& screenshotPath) {
    const VkDevice device = context_->device();
    FrameSlot& slot = slots_[frameCounter_ % kMaxFramesInFlight];

    VK_CHECK(vkWaitForFences(device, 1, &slot.fence, VK_TRUE, UINT64_MAX));
    if (slot.hasPendingTimings) {
        collectTimerResults(slot);
        slot.hasPendingTimings = false;
    }
    const auto frameStart = std::chrono::steady_clock::now();

    if (swapchain_ != nullptr) {
        const VkExtent2D extent = swapchain_->extent();
        if (extent.width != targetExtent_.width || extent.height != targetExtent_.height) {
            vkDeviceWaitIdle(device);
            resetTransientPools(extent);
        }
    }

    bool isWindowed = swapchain_ != nullptr;
    uint32_t swapchainImageIndex = 0;
    VkImage targetImage = VK_NULL_HANDLE;
    VkImageView targetView = VK_NULL_HANDLE;
    VkFormat targetFormat = targetFormat_;
    if (isWindowed) {
        const AcquireStatus status = swapchain_->acquire(slot.imageAvailable, swapchainImageIndex);
        if (status == AcquireStatus::OutOfDate) {
            return false;
        }
        targetImage = swapchain_->image(swapchainImageIndex);
        targetView = swapchain_->imageView(swapchainImageIndex);
        targetFormat = swapchain_->format();
    } else {
        targetImage = offscreenTarget_.handle;
        targetView = offscreenTarget_.view;
    }

    if (captureScreenshot) {
        ensureReadbackBuffer(targetExtent_);
    }

    VK_CHECK(vkResetDescriptorPool(device, slot.descriptorPool, 0));

    Camera frameCamera = camera;
    frameCamera.aspect = static_cast<float>(targetExtent_.width) / static_cast<float>(targetExtent_.height);
    const glm::mat4 viewProjection = frameCamera.viewProjection();
    const glm::mat4 projection = frameCamera.projection();
    const Frustum frustum = Frustum::fromViewProjection(viewProjection);
    const Frustum shadowFrustum = Frustum::fromViewProjection(shadowFit_.lightViewProjection);

    if (!options_.gpuCull) {
        cpuCullInstances(slot, frustum, shadowFrustum, options_.shadowCull);
    }

    const uint32_t tilesX = (targetExtent_.width + kTileSize - 1) / kTileSize;
    const uint32_t tilesY = (targetExtent_.height + kTileSize - 1) / kTileSize;
    const uint32_t tileCount = tilesX * tilesY;

    FrameUniforms uniforms{};
    uniforms.viewProjection = viewProjection;
    uniforms.view = frameCamera.view();
    uniforms.lightViewProjection = shadowFit_.lightViewProjection;
    uniforms.projection = projection;
    uniforms.cameraPositionTime = { frameCamera.position, timeSeconds };
    uniforms.lightDirectionIntensity = { glm::normalize(scene_.lightDirection), scene_.lightIntensity };
    uniforms.lightColorShadow = { scene_.lightColor, 0.0F };
    uniforms.ambientExposure = { scene_.ambientColor, scene_.exposure };
    uniforms.screen = { static_cast<float>(targetExtent_.width), static_cast<float>(targetExtent_.height),
        1.0F / static_cast<float>(targetExtent_.width), 1.0F / static_cast<float>(targetExtent_.height) };
    uniforms.counts = { instanceCount_, meshCount_, lightCount_, 0 };
    uniforms.tileGrid = { kTileSize, tilesX, tilesY, kMaxLightsPerTile };
    uniforms.shadowParams = { 1.0F / static_cast<float>(kShadowMapSize), 0.035F, 0.0015F, 1.15F };
    uniforms.bloomParams = { 0.45F, options_.bloom ? 1.0F : 0.0F, 0.0F, 0.0F };
    uniforms.cullParams = { std::abs(projection[1][1]), 0.0F, 0.0F, 0.0F };
    for (size_t i = 0; i < 6; ++i) {
        uniforms.frustumPlanes[i] = frustum.planes[i];
        uniforms.shadowFrustumPlanes[i] = shadowFrustum.planes[i];
    }
    std::memcpy(slot.uboMapped, &uniforms, sizeof(uniforms));
    allocator_->flushBuffer(slot.frameUbo);

    RenderGraph& graph = slot.graph;
    graph.reset();

    const auto shadowH = graph.importImage("shadow_map", shadowMap_.handle, shadowMap_.view, shadowMap_.format,
            shadowMap_.extent, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED);
    const auto targetH = graph.importImage("target", targetImage, targetView, targetFormat, targetExtent_,
            VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            isWindowed ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : VK_IMAGE_LAYOUT_UNDEFINED);
    const auto uboH = graph.importBuffer("frame_ubo", slot.frameUbo.handle, sizeof(FrameUniforms));
    const auto instancesH =
            graph.importBuffer("instances", instanceBuffer_.handle, instanceCount_ * sizeof(InstanceData));
    const auto materialsH =
            graph.importBuffer("materials", materialBuffer_.handle, scene_.materials.size() * sizeof(MaterialData));
    const auto lightsH = graph.importBuffer("lights", lightBuffer_.handle, lightCount_ * sizeof(PointLight));
    const auto meshInfosH = graph.importBuffer("mesh_infos", meshInfoBuffer_.handle, meshCount_ * sizeof(MeshInfo));
    const auto shadowDirectH = graph.importBuffer(
            "shadow_direct_indirect", shadowIndirectBuffer_.handle, meshCount_ * sizeof(VkDrawIndexedIndirectCommand));
    const auto shadowVisibleH = graph.importBuffer(
            "shadow_visible_instances", slot.shadowVisibleInstances.handle, instanceCount_ * sizeof(uint32_t));
    const auto shadowIndirectH = graph.importBuffer(
            "shadow_indirect", slot.shadowIndirect.handle, meshCount_ * sizeof(VkDrawIndexedIndirectCommand));
    const auto shadowMeshCountersH =
            graph.importBuffer("shadow_mesh_counters", slot.shadowMeshCounters.handle, meshCount_ * sizeof(uint32_t));
    const auto shadowCullStatsH =
            graph.importBuffer("shadow_cull_stats", slot.shadowCullStats.handle, 2 * sizeof(uint32_t));
    const auto vertexH = graph.importBuffer("vertices", vertexBuffer_.handle, scene_.vertices.size() * sizeof(Vertex));
    const auto indexH = graph.importBuffer("indices", indexBuffer_.handle, scene_.indices.size() * sizeof(uint32_t));
    const auto visibleH =
            graph.importBuffer("visible_instances", slot.visibleInstances.handle, instanceCount_ * sizeof(uint32_t));
    const auto indirectH = graph.importBuffer(
            "indirect_commands", slot.indirect.handle, meshCount_ * sizeof(VkDrawIndexedIndirectCommand));
    const auto meshCountersH =
            graph.importBuffer("mesh_counters", slot.meshCounters.handle, meshCount_ * sizeof(uint32_t));
    const auto cullStatsH = graph.importBuffer("cull_stats", slot.cullStats.handle, 2 * sizeof(uint32_t));
    const auto tileCountsH = graph.importBuffer("tile_counts", slot.tileCounts.handle, tileCount * sizeof(uint32_t));
    const auto tileIndicesH = graph.importBuffer("tile_indices", slot.tileIndices.handle,
            static_cast<uint64_t>(tileCount) * kMaxLightsPerTile * sizeof(uint32_t));

    const ImageDesc hdrDesc{ VK_FORMAT_R16G16B16A16_SFLOAT, targetExtent_,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1,
        VK_SAMPLE_COUNT_1_BIT };
    const ImageDesc depthDesc{ VK_FORMAT_D32_SFLOAT, targetExtent_, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
        VK_IMAGE_ASPECT_DEPTH_BIT, 1, VK_SAMPLE_COUNT_1_BIT };
    const auto hdrH = graph.createImage("hdr_color", hdrDesc);
    const auto depthH = graph.createImage("depth_buffer", depthDesc);

    // 1) Reset per-frame GPU culling/light-grid buffers.
    graph.addComputePass(
            "reset_buffers",
            [&](RenderGraph::PassBuilder& builder) {
                if (options_.gpuCull) {
                    builder.writeBuffer(meshCountersH, BufferUsage::TransferDst);
                    builder.writeBuffer(cullStatsH, BufferUsage::TransferDst);
                    if (options_.shadowCull) {
                        builder.writeBuffer(shadowMeshCountersH, BufferUsage::TransferDst);
                        builder.writeBuffer(shadowCullStatsH, BufferUsage::TransferDst);
                    }
                }
                builder.writeBuffer(tileCountsH, BufferUsage::TransferDst);
            },
            [&](VkCommandBuffer cmd, const RenderGraph&) {
                if (options_.gpuCull) {
                    vkCmdFillBuffer(cmd, slot.meshCounters.handle, 0,
                            static_cast<VkDeviceSize>(meshCount_) * sizeof(uint32_t), 0);
                    vkCmdFillBuffer(cmd, slot.cullStats.handle, 0, 2 * sizeof(uint32_t), 0);
                    if (options_.shadowCull) {
                        vkCmdFillBuffer(cmd, slot.shadowMeshCounters.handle, 0,
                                static_cast<VkDeviceSize>(meshCount_) * sizeof(uint32_t), 0);
                        vkCmdFillBuffer(cmd, slot.shadowCullStats.handle, 0, 2 * sizeof(uint32_t), 0);
                    }
                }
                vkCmdFillBuffer(
                        cmd, slot.tileCounts.handle, 0, static_cast<VkDeviceSize>(tileCount) * sizeof(uint32_t), 0);
            });

    // 2) GPU mesh culling + indirect command generation (camera frustum).
    if (options_.gpuCull) {
        graph.addComputePass(
                "mesh_cull",
                [&](RenderGraph::PassBuilder& builder) {
                    builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    builder.readBuffer(instancesH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    builder.readBuffer(meshInfosH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    builder.writeBuffer(visibleH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    builder.writeBuffer(
                            meshCountersH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    builder.writeBuffer(cullStatsH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                },
                [&](VkCommandBuffer cmd, const RenderGraph&) {
                    VkDescriptorSet set = allocateDescriptorSet(slot, meshCullSetLayout_);
                    writeBufferDescriptor(set, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                    writeBufferDescriptor(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, instanceBuffer_.handle);
                    writeBufferDescriptor(set, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, meshInfoBuffer_.handle);
                    writeBufferDescriptor(set, 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.visibleInstances.handle);
                    writeBufferDescriptor(set, 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.meshCounters.handle);
                    writeBufferDescriptor(set, 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.cullStats.handle);
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, meshCullPipeline_);
                    vkCmdBindDescriptorSets(
                            cmd, VK_PIPELINE_BIND_POINT_COMPUTE, meshCullPipelineLayout_, 0, 1, &set, 0, nullptr);
                    vkCmdDispatch(cmd, (instanceCount_ + 63) / 64, 1, 1);
                });

        graph.addComputePass(
                "build_indirect",
                [&](RenderGraph::PassBuilder& builder) {
                    builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    builder.readBuffer(meshInfosH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    builder.readBuffer(meshCountersH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    builder.writeBuffer(indirectH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                },
                [&](VkCommandBuffer cmd, const RenderGraph&) {
                    VkDescriptorSet set = allocateDescriptorSet(slot, meshCullSetLayout_);
                    writeBufferDescriptor(set, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                    writeBufferDescriptor(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, meshInfoBuffer_.handle);
                    writeBufferDescriptor(set, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.meshCounters.handle);
                    writeBufferDescriptor(set, 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.indirect.handle);
                    writeBufferDescriptor(set, 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.meshCounters.handle);
                    writeBufferDescriptor(set, 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.cullStats.handle);
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, buildIndirectPipeline_);
                    vkCmdBindDescriptorSets(
                            cmd, VK_PIPELINE_BIND_POINT_COMPUTE, meshCullPipelineLayout_, 0, 1, &set, 0, nullptr);
                    vkCmdDispatch(cmd, (meshCount_ + 63) / 64, 1, 1);
                });

        // 3) GPU shadow-caster culling + shadow indirect commands (light frustum).
        if (options_.shadowCull) {
            graph.addComputePass(
                    "shadow_cull",
                    [&](RenderGraph::PassBuilder& builder) {
                        builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                        builder.readBuffer(
                                instancesH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                        builder.readBuffer(
                                meshInfosH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                        builder.writeBuffer(
                                shadowVisibleH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                        builder.writeBuffer(
                                shadowMeshCountersH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                        builder.writeBuffer(
                                shadowCullStatsH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    },
                    [&](VkCommandBuffer cmd, const RenderGraph&) {
                        VkDescriptorSet set = allocateDescriptorSet(slot, meshCullSetLayout_);
                        writeBufferDescriptor(set, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                        writeBufferDescriptor(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, instanceBuffer_.handle);
                        writeBufferDescriptor(set, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, meshInfoBuffer_.handle);
                        writeBufferDescriptor(
                                set, 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.shadowVisibleInstances.handle);
                        writeBufferDescriptor(
                                set, 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.shadowMeshCounters.handle);
                        writeBufferDescriptor(set, 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.shadowCullStats.handle);
                        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, shadowCullPipeline_);
                        vkCmdBindDescriptorSets(
                                cmd, VK_PIPELINE_BIND_POINT_COMPUTE, meshCullPipelineLayout_, 0, 1, &set, 0, nullptr);
                        vkCmdDispatch(cmd, (instanceCount_ + 63) / 64, 1, 1);
                    });

            graph.addComputePass(
                    "build_shadow_indirect",
                    [&](RenderGraph::PassBuilder& builder) {
                        builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                        builder.readBuffer(
                                meshInfosH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                        builder.readBuffer(
                                shadowMeshCountersH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                        builder.writeBuffer(
                                shadowIndirectH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                    },
                    [&](VkCommandBuffer cmd, const RenderGraph&) {
                        VkDescriptorSet set = allocateDescriptorSet(slot, meshCullSetLayout_);
                        writeBufferDescriptor(set, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                        writeBufferDescriptor(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, meshInfoBuffer_.handle);
                        writeBufferDescriptor(
                                set, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.shadowMeshCounters.handle);
                        writeBufferDescriptor(set, 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.shadowIndirect.handle);
                        writeBufferDescriptor(
                                set, 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.shadowMeshCounters.handle);
                        writeBufferDescriptor(set, 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.shadowCullStats.handle);
                        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, buildIndirectPipeline_);
                        vkCmdBindDescriptorSets(
                                cmd, VK_PIPELINE_BIND_POINT_COMPUTE, meshCullPipelineLayout_, 0, 1, &set, 0, nullptr);
                        vkCmdDispatch(cmd, (meshCount_ + 63) / 64, 1, 1);
                    });
        }
    }

    // 4) Directional shadow map pass.
    {
        const bool cullShadowCasters = options_.shadowCull;
        RenderGraph::GraphicsPassDesc desc;
        desc.name = "shadow_pass";
        desc.depthAttachment = shadowH;
        desc.clearDepth = true;
        desc.clearDepthValue = 1.0F;
        desc.renderArea = { kShadowMapSize, kShadowMapSize };
        graph.addGraphicsPass(
                desc,
                [&, cullShadowCasters](RenderGraph::PassBuilder& builder) {
                    builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);
                    builder.readBuffer(instancesH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);
                    if (cullShadowCasters) {
                        builder.readBuffer(
                                shadowVisibleH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);
                        builder.readBuffer(shadowIndirectH, BufferUsage::IndirectRead);
                    } else {
                        builder.readBuffer(shadowDirectH, BufferUsage::IndirectRead);
                    }
                    builder.readBuffer(vertexH, BufferUsage::VertexRead);
                    builder.readBuffer(indexH, BufferUsage::IndexRead);
                },
                [&, cullShadowCasters](VkCommandBuffer cmd, const RenderGraph&) {
                    VkDescriptorSet set = allocateDescriptorSet(slot, geometrySetLayout_);
                    writeBufferDescriptor(set, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                    writeBufferDescriptor(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, instanceBuffer_.handle);
                    writeBufferDescriptor(set, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                            cullShadowCasters ? slot.shadowVisibleInstances.handle : slot.visibleInstances.handle);
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline_);
                    vkCmdBindDescriptorSets(
                            cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, depthPipelineLayout_, 0, 1, &set, 0, nullptr);
                    const uint32_t mode = cullShadowCasters ? 2u : 0u;
                    vkCmdPushConstants(cmd, depthPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(mode), &mode);
                    const VkBuffer vertexBuffer = vertexBuffer_.handle;
                    const VkDeviceSize offset = 0;
                    vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &offset);
                    vkCmdBindIndexBuffer(cmd, indexBuffer_.handle, 0, VK_INDEX_TYPE_UINT32);
                    const VkBuffer indirectBuffer =
                            cullShadowCasters ? slot.shadowIndirect.handle : shadowIndirectBuffer_.handle;
                    vkCmdDrawIndexedIndirect(cmd, indirectBuffer, 0, meshCount_, sizeof(VkDrawIndexedIndirectCommand));
                });
    }

    // 5) Forward+ tile light culling compute.
    graph.addComputePass(
            "light_cull",
            [&](RenderGraph::PassBuilder& builder) {
                builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                builder.readBuffer(lightsH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                builder.writeBuffer(tileCountsH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
                builder.writeBuffer(tileIndicesH, BufferUsage::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
            },
            [&](VkCommandBuffer cmd, const RenderGraph&) {
                VkDescriptorSet set = allocateDescriptorSet(slot, lightCullSetLayout_);
                writeBufferDescriptor(set, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                writeBufferDescriptor(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, lightBuffer_.handle);
                writeBufferDescriptor(set, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.tileCounts.handle);
                writeBufferDescriptor(set, 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.tileIndices.handle);
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, lightCullPipeline_);
                vkCmdBindDescriptorSets(
                        cmd, VK_PIPELINE_BIND_POINT_COMPUTE, lightCullPipelineLayout_, 0, 1, &set, 0, nullptr);
                vkCmdDispatch(cmd, tileCount, 1, 1);
            });

    // 6) Depth pre-pass.
    if (options_.depthPrepass) {
        RenderGraph::GraphicsPassDesc desc;
        desc.name = "depth_prepass";
        desc.depthAttachment = depthH;
        desc.clearDepth = true;
        desc.clearDepthValue = 1.0F;
        graph.addGraphicsPass(
                desc,
                [&](RenderGraph::PassBuilder& builder) {
                    builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);
                    builder.readBuffer(instancesH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);
                    builder.readBuffer(visibleH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);
                    builder.readBuffer(vertexH, BufferUsage::VertexRead);
                    builder.readBuffer(indexH, BufferUsage::IndexRead);
                    builder.readBuffer(indirectH, BufferUsage::IndirectRead);
                },
                [&](VkCommandBuffer cmd, const RenderGraph&) {
                    VkDescriptorSet set = allocateDescriptorSet(slot, geometrySetLayout_);
                    writeBufferDescriptor(set, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                    writeBufferDescriptor(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, instanceBuffer_.handle);
                    writeBufferDescriptor(set, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.visibleInstances.handle);
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, prepassPipeline_);
                    vkCmdBindDescriptorSets(
                            cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, depthPipelineLayout_, 0, 1, &set, 0, nullptr);
                    const uint32_t mode = 1;
                    vkCmdPushConstants(cmd, depthPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(mode), &mode);
                    const VkBuffer vertexBuffer = vertexBuffer_.handle;
                    const VkDeviceSize offset = 0;
                    vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &offset);
                    vkCmdBindIndexBuffer(cmd, indexBuffer_.handle, 0, VK_INDEX_TYPE_UINT32);
                    vkCmdDrawIndexedIndirect(
                            cmd, slot.indirect.handle, 0, meshCount_, sizeof(VkDrawIndexedIndirectCommand));
                });
    }

    // 7) Forward PBR pass (HDR).
    {
        RenderGraph::GraphicsPassDesc desc;
        desc.name = "forward_pbr";
        desc.colorAttachments = { hdrH };
        desc.clearColor = true;
        desc.clearColorValue = skyClearColor();
        desc.depthAttachment = depthH;
        desc.depthReadOnly = options_.depthPrepass;
        desc.clearDepth = !options_.depthPrepass;
        desc.clearDepthValue = 1.0F;
        graph.addGraphicsPass(
                desc,
                [&](RenderGraph::PassBuilder& builder) {
                    builder.readBuffer(uboH, BufferUsage::UniformRead,
                            VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    builder.readBuffer(instancesH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);
                    builder.readBuffer(visibleH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);
                    builder.readBuffer(lightsH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    builder.readBuffer(tileCountsH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    builder.readBuffer(tileIndicesH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    builder.readBuffer(materialsH, BufferUsage::StorageRead, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    builder.readImage(shadowH, ImageUsage::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    builder.readBuffer(vertexH, BufferUsage::VertexRead);
                    builder.readBuffer(indexH, BufferUsage::IndexRead);
                    builder.readBuffer(indirectH, BufferUsage::IndirectRead);
                },
                [&](VkCommandBuffer cmd, const RenderGraph& resources) {
                    VkDescriptorSet set0 = allocateDescriptorSet(slot, forwardSet0Layout_);
                    writeBufferDescriptor(set0, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                    writeBufferDescriptor(set0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, instanceBuffer_.handle);
                    writeBufferDescriptor(set0, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.visibleInstances.handle);
                    writeBufferDescriptor(set0, 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, lightBuffer_.handle);
                    writeBufferDescriptor(set0, 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.tileCounts.handle);
                    writeBufferDescriptor(set0, 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, slot.tileIndices.handle);
                    writeBufferDescriptor(set0, 6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, materialBuffer_.handle);

                    VkDescriptorSet set1 = allocateDescriptorSet(slot, forwardSet1Layout_);
                    std::vector<VkDescriptorImageInfo> textureInfos(kMaxTextures);
                    for (uint32_t i = 0; i < kMaxTextures; ++i) {
                        const GpuAllocator::Image& texture = textures_[std::min<size_t>(i, textures_.size() - 1)];
                        textureInfos[i] = { VK_NULL_HANDLE, texture.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
                    }
                    writeImageArrayDescriptor(set1, 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, textureInfos);
                    writeImageDescriptor(set1, 1, VK_DESCRIPTOR_TYPE_SAMPLER, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED,
                            linearRepeatSampler_);
                    writeImageDescriptor(set1, 2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, resources.view(shadowH),
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    writeImageDescriptor(set1, 3, VK_DESCRIPTOR_TYPE_SAMPLER, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED,
                            shadowSampler_);

                    const VkDescriptorSet sets[] = { set0, set1 };
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                            options_.depthPrepass ? forwardWithPrepassPipeline_ : forwardNoPrepassPipeline_);
                    vkCmdBindDescriptorSets(
                            cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, forwardPipelineLayout_, 0, 2, sets, 0, nullptr);
                    const VkBuffer vertexBuffer = vertexBuffer_.handle;
                    const VkDeviceSize offset = 0;
                    vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &offset);
                    vkCmdBindIndexBuffer(cmd, indexBuffer_.handle, 0, VK_INDEX_TYPE_UINT32);
                    vkCmdDrawIndexedIndirect(
                            cmd, slot.indirect.handle, 0, meshCount_, sizeof(VkDrawIndexedIndirectCommand));
                });
    }

    // 8) Bloom chain (downsample then upsample).
    RenderGraph::ImageHandle bloomResult{};
    if (options_.bloom) {
        std::array<RenderGraph::ImageHandle, kBloomMipCount> down{};
        std::array<RenderGraph::ImageHandle, kBloomMipCount - 1> up{};
        for (uint32_t i = 0; i < kBloomMipCount; ++i) {
            ImageDesc bloomDesc = hdrDesc;
            bloomDesc.extent.width = std::max(1U, targetExtent_.width >> (i + 1));
            bloomDesc.extent.height = std::max(1U, targetExtent_.height >> (i + 1));
            bloomDesc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            down[i] = graph.createImage("bloom_down_" + std::to_string(i), bloomDesc);
        }
        for (uint32_t i = 0; i < kBloomMipCount - 1; ++i) {
            ImageDesc bloomDesc = hdrDesc;
            bloomDesc.extent.width = std::max(1U, targetExtent_.width >> (i + 1));
            bloomDesc.extent.height = std::max(1U, targetExtent_.height >> (i + 1));
            bloomDesc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            up[i] = graph.createImage("bloom_up_" + std::to_string(i), bloomDesc);
        }

        for (uint32_t i = 0; i < kBloomMipCount; ++i) {
            const RenderGraph::ImageHandle source = (i == 0) ? hdrH : down[i - 1];
            RenderGraph::GraphicsPassDesc desc;
            desc.name = "bloom_down_" + std::to_string(i);
            desc.colorAttachments = { down[i] };
            desc.clearColor = true;
            desc.clearColorValue = blackClearColor();
            graph.addGraphicsPass(
                    desc,
                    [&, source](RenderGraph::PassBuilder& builder) {
                        builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                        builder.readImage(source, ImageUsage::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    },
                    [&, source, i](VkCommandBuffer cmd, const RenderGraph& resources) {
                        VkDescriptorSet set0 = allocateDescriptorSet(slot, postSet0Layout_);
                        writeBufferDescriptor(set0, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                        VkDescriptorSet set1 = allocateDescriptorSet(slot, postSet1Layout_);
                        writeImageDescriptor(set1, 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, resources.view(source),
                                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                        writeImageDescriptor(set1, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, resources.view(source),
                                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                        writeImageDescriptor(set1, 2, VK_DESCRIPTOR_TYPE_SAMPLER, VK_NULL_HANDLE,
                                VK_IMAGE_LAYOUT_UNDEFINED, linearClampSampler_);
                        const VkDescriptorSet sets[] = { set0, set1 };
                        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bloomDownPipeline_);
                        vkCmdBindDescriptorSets(
                                cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, postPipelineLayout_, 0, 2, sets, 0, nullptr);
                        const uint32_t mode = (i == 0) ? 0U : 1U;
                        vkCmdPushConstants(
                                cmd, postPipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(mode), &mode);
                        vkCmdDraw(cmd, 3, 1, 0, 0);
                    });
        }

        for (int j = static_cast<int>(kBloomMipCount) - 2; j >= 0; --j) {
            const RenderGraph::ImageHandle base = down[static_cast<size_t>(j)];
            const RenderGraph::ImageHandle lower =
                    (j == static_cast<int>(kBloomMipCount) - 2) ? down.back() : up[static_cast<size_t>(j) + 1];
            RenderGraph::GraphicsPassDesc desc;
            desc.name = "bloom_up_" + std::to_string(j);
            desc.colorAttachments = { up[static_cast<size_t>(j)] };
            desc.clearColor = true;
            desc.clearColorValue = blackClearColor();
            graph.addGraphicsPass(
                    desc,
                    [&, base, lower](RenderGraph::PassBuilder& builder) {
                        builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                        builder.readImage(base, ImageUsage::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                        builder.readImage(lower, ImageUsage::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    },
                    [&, base, lower](VkCommandBuffer cmd, const RenderGraph& resources) {
                        VkDescriptorSet set0 = allocateDescriptorSet(slot, postSet0Layout_);
                        writeBufferDescriptor(set0, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                        VkDescriptorSet set1 = allocateDescriptorSet(slot, postSet1Layout_);
                        writeImageDescriptor(set1, 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, resources.view(base),
                                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                        writeImageDescriptor(set1, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, resources.view(lower),
                                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                        writeImageDescriptor(set1, 2, VK_DESCRIPTOR_TYPE_SAMPLER, VK_NULL_HANDLE,
                                VK_IMAGE_LAYOUT_UNDEFINED, linearClampSampler_);
                        const VkDescriptorSet sets[] = { set0, set1 };
                        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bloomUpPipeline_);
                        vkCmdBindDescriptorSets(
                                cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, postPipelineLayout_, 0, 2, sets, 0, nullptr);
                        vkCmdDraw(cmd, 3, 1, 0, 0);
                    });
        }
        bloomResult = up[0];
    }

    // 9) Tonemap + composite to the swapchain/offscreen target.
    {
        RenderGraph::GraphicsPassDesc desc;
        desc.name = "tonemap";
        desc.colorAttachments = { targetH };
        desc.clearColor = true;
        desc.clearColorValue = blackClearColor();
        graph.addGraphicsPass(
                desc,
                [&](RenderGraph::PassBuilder& builder) {
                    builder.readBuffer(uboH, BufferUsage::UniformRead, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    builder.readImage(hdrH, ImageUsage::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    if (options_.bloom) {
                        builder.readImage(bloomResult, ImageUsage::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
                    }
                },
                [&](VkCommandBuffer cmd, const RenderGraph& resources) {
                    VkDescriptorSet set0 = allocateDescriptorSet(slot, postSet0Layout_);
                    writeBufferDescriptor(set0, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, slot.frameUbo.handle);
                    VkDescriptorSet set1 = allocateDescriptorSet(slot, postSet1Layout_);
                    writeImageDescriptor(set1, 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, resources.view(hdrH),
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    const RenderGraph::ImageHandle bloomInput = options_.bloom ? bloomResult : hdrH;
                    writeImageDescriptor(set1, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, resources.view(bloomInput),
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    writeImageDescriptor(set1, 2, VK_DESCRIPTOR_TYPE_SAMPLER, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED,
                            linearClampSampler_);
                    const VkDescriptorSet sets[] = { set0, set1 };
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, tonemapPipeline_);
                    vkCmdBindDescriptorSets(
                            cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, postPipelineLayout_, 0, 2, sets, 0, nullptr);
                    const uint32_t bloomEnabled = options_.bloom ? 1U : 0U;
                    vkCmdPushConstants(cmd, postPipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(bloomEnabled),
                            &bloomEnabled);
                    vkCmdDraw(cmd, 3, 1, 0, 0);
                });
    }

    // 10) Screenshot readback copy (inside the same frame before present).
    if (captureScreenshot) {
        const RenderGraph::BufferHandle readbackH = graph.importBuffer("readback", readbackBuffer_.handle,
                static_cast<VkDeviceSize>(targetExtent_.width) * targetExtent_.height * 4);
        graph.addComputePass(
                "screenshot_copy",
                [&, readbackH](RenderGraph::PassBuilder& builder) {
                    builder.readImage(targetH, ImageUsage::TransferSrc);
                    builder.writeBuffer(readbackH, BufferUsage::TransferDst);
                },
                [&, readbackH](VkCommandBuffer cmd, const RenderGraph& resources) {
                    VkBufferImageCopy2 region{ VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2 };
                    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                    region.imageSubresource.layerCount = 1;
                    region.imageExtent = { targetExtent_.width, targetExtent_.height, 1 };
                    VkCopyImageToBufferInfo2 copyInfo{ VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2 };
                    copyInfo.srcImage = resources.image(targetH);
                    copyInfo.srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                    copyInfo.dstBuffer = resources.buffer(readbackH);
                    copyInfo.regionCount = 1;
                    copyInfo.pRegions = &region;
                    vkCmdCopyImageToBuffer2(cmd, &copyInfo);
                });
    }

    graph.compile();

    std::vector<VkCommandBuffer> submitBuffers;
    if (options_.singleThreaded) {
        VK_CHECK(vkResetCommandPool(device, slot.commandPool, 0));
        VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK(vkBeginCommandBuffer(slot.commandBuffer, &beginInfo));
        graph.execute(slot.commandBuffer, slot.transientPool, &context_->debug(), &slot.timer);
        VK_CHECK(vkEndCommandBuffer(slot.commandBuffer));
        submitBuffers.push_back(slot.commandBuffer);
    } else {
        graph.resolveResources(slot.transientPool);
        const size_t passCount = graph.passCount();
        const size_t taskCount = passCount + 1; // last command buffer holds final barriers + total end timestamp
        if (taskCount > slot.passCommandBuffers.size()) {
            util::fatal("Render graph recorded {} passes, exceeding the per-slot limit of {}", passCount,
                    kMaxRecordedPasses);
        }
        for (size_t i = 0; i < taskCount; ++i) {
            VK_CHECK(vkResetCommandPool(device, slot.passCommandPools[i], 0));
        }
        slot.timer.resetCounter();
        jobs_->parallelFor(static_cast<uint32_t>(taskCount), 1, [&](uint32_t task) {
            VkCommandBuffer cmd = slot.passCommandBuffers[task];
            VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
            beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            VK_CHECK(vkBeginCommandBuffer(cmd, &beginInfo));
            if (task < passCount) {
                if (task == 0) {
                    slot.timer.recordPoolReset(cmd);
                    slot.timer.writeTimestampAt(cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0);
                }
                graph.recordPass(cmd, task, &context_->debug(), &slot.timer);
            } else {
                graph.recordFinal(cmd, &slot.timer);
            }
            VK_CHECK(vkEndCommandBuffer(cmd));
        });
        graph.releaseResources(slot.transientPool);
        submitBuffers.reserve(taskCount);
        for (size_t i = 0; i < taskCount; ++i) {
            submitBuffers.push_back(slot.passCommandBuffers[i]);
        }
    }

    VkSubmitInfo submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    submitInfo.commandBufferCount = static_cast<uint32_t>(submitBuffers.size());
    submitInfo.pCommandBuffers = submitBuffers.data();
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSemaphore renderFinished = VK_NULL_HANDLE;
    if (isWindowed) {
        renderFinished = swapchain_->renderFinishedSemaphore(swapchainImageIndex);
        submitInfo.waitSemaphoreCount = 1;
        submitInfo.pWaitSemaphores = &slot.imageAvailable;
        submitInfo.pWaitDstStageMask = &waitStage;
        submitInfo.signalSemaphoreCount = 1;
        submitInfo.pSignalSemaphores = &renderFinished;
    }
    VK_CHECK(vkResetFences(device, 1, &slot.fence));
    VK_CHECK(vkQueueSubmit(context_->graphicsQueue(), 1, &submitInfo, slot.fence));
    const auto frameEnd = std::chrono::steady_clock::now();
    slot.pendingCpuFrameMs = std::chrono::duration<double, std::milli>(frameEnd - frameStart).count();

    ++frameCounter_;

    if (isWindowed) {
        const bool needsRecreate = swapchain_->present(swapchainImageIndex);
        if (captureScreenshot) {
            VK_CHECK(vkWaitForFences(device, 1, &slot.fence, VK_TRUE, UINT64_MAX));
            collectTimerResults(slot);
            writeScreenshot(screenshotPath);
        } else {
            slot.hasPendingTimings = true;
        }
        return !needsRecreate;
    }

    VK_CHECK(vkWaitForFences(device, 1, &slot.fence, VK_TRUE, UINT64_MAX));
    collectTimerResults(slot);
    if (captureScreenshot) {
        writeScreenshot(screenshotPath);
    }
    return true;
}

void Renderer::writeScreenshot(const std::string& path) {
    if (path.empty() || readbackBuffer_.mapped == nullptr) {
        return;
    }
    allocator_->invalidateBuffer(readbackBuffer_);
    const auto* source = static_cast<const uint8_t*>(readbackBuffer_.mapped);
    const size_t pixelCount = static_cast<size_t>(readbackExtent_.width) * readbackExtent_.height;
    std::vector<uint8_t> rgba(pixelCount * 4);
    const bool bgrOrder = targetFormat_ == VK_FORMAT_B8G8R8A8_SRGB || targetFormat_ == VK_FORMAT_B8G8R8A8_UNORM;
    for (size_t i = 0; i < pixelCount; ++i) {
        const uint8_t* pixel = source + i * 4;
        if (bgrOrder) {
            rgba[i * 4 + 0] = pixel[2];
            rgba[i * 4 + 1] = pixel[1];
            rgba[i * 4 + 2] = pixel[0];
            rgba[i * 4 + 3] = pixel[3];
        } else {
            std::memcpy(&rgba[i * 4], pixel, 4);
        }
    }
    util::writePng(path, readbackExtent_.width, readbackExtent_.height, rgba.data());
}
