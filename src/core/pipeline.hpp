#pragma once

#include <volk.h>

#include <span>
#include <string_view>

VkShaderModule loadShaderModule(VkDevice device, std::string_view filename);

struct GraphicsPipelineDesc {
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkShaderModule vertexShader = VK_NULL_HANDLE;
    VkShaderModule fragmentShader = VK_NULL_HANDLE;
    uint32_t colorAttachmentCount = 0;
    const VkFormat* colorFormats = nullptr;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    const VkVertexInputBindingDescription* vertexBindings = nullptr;
    uint32_t vertexBindingCount = 0;
    const VkVertexInputAttributeDescription* vertexAttributes = nullptr;
    uint32_t vertexAttributeCount = 0;
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkCullModeFlags cullMode = VK_CULL_MODE_NONE;
    VkFrontFace frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    bool depthTest = false;
    bool depthWrite = false;
    VkCompareOp depthCompareOp = VK_COMPARE_OP_LESS;
    bool depthBias = false;
    float depthBiasConstant = 0.0F;
    float depthBiasSlope = 0.0F;
    bool additiveBlend = false;
    VkPipelineCache pipelineCache = VK_NULL_HANDLE;
};

VkPipeline createGraphicsPipeline(VkDevice device, const GraphicsPipelineDesc& desc);
VkPipeline createComputePipeline(VkDevice device, VkPipelineLayout layout, VkShaderModule shader,
        VkPipelineCache pipelineCache = VK_NULL_HANDLE);

VkDescriptorSetLayout createDescriptorSetLayout(
        VkDevice device, std::span<const VkDescriptorSetLayoutBinding> bindings);
VkPipelineLayout createPipelineLayout(VkDevice device, std::span<const VkDescriptorSetLayout> setLayouts,
        std::span<const VkPushConstantRange> pushConstants = {});
