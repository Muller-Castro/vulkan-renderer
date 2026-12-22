#pragma once

#include <volk.h>

#include <glm/glm.hpp>

#include <cstdint>

constexpr uint32_t kMaxTextures = 32;
constexpr uint32_t kMaxLightsPerTile = 64;
constexpr uint32_t kTileSize = 16;
constexpr uint32_t kMaxFramesInFlight = 2;
constexpr uint32_t kShadowMapSize = 2048;
constexpr uint32_t kBloomMipCount = 5;

// Mirrors shaders/common/frame.hlsli. Keep field order and alignment identical.
struct FrameUniforms {
    glm::mat4 viewProjection;
    glm::mat4 view;
    glm::mat4 lightViewProjection;
    glm::mat4 projection;
    glm::vec4 cameraPositionTime;
    glm::vec4 lightDirectionIntensity;
    glm::vec4 lightColorShadow;
    glm::vec4 ambientExposure;
    glm::vec4 screen;
    glm::uvec4 counts;
    glm::uvec4 tileGrid;
    glm::vec4 shadowParams;
    glm::vec4 bloomParams;
    glm::vec4 cullParams;
    glm::vec4 frustumPlanes[6];
    glm::vec4 shadowFrustumPlanes[6];
};
static_assert(sizeof(FrameUniforms) == 608, "FrameUniforms must match HLSL layout");

struct InstanceData {
    glm::mat4 model;
    glm::mat4 normalMatrix;
    glm::vec4 bounds; // xyz world-space center, w radius
    uint32_t meshIndex = 0;
    uint32_t materialIndex = 0;
    uint32_t padding0 = 0;
    uint32_t padding1 = 0;
};
static_assert(sizeof(InstanceData) == 160, "InstanceData must match HLSL layout");

struct MaterialData {
    glm::vec4 baseColorFactor{ 1.0F, 1.0F, 1.0F, 1.0F };
    glm::vec4 emissiveFactor{ 0.0F, 0.0F, 0.0F, 0.0F };
    float metallicFactor = 1.0F;
    float roughnessFactor = 1.0F;
    float normalScale = 1.0F;
    float occlusionStrength = 1.0F;
    uint32_t baseColorTex = 0;
    uint32_t normalTex = 1;
    uint32_t ormTex = 2;
    uint32_t flags = 0; // bit 0: normal map present
};
static_assert(sizeof(MaterialData) == 64, "MaterialData must match HLSL layout");

struct PointLight {
    glm::vec4 positionRadius{ 0.0F };
    glm::vec4 colorIntensity{ 0.0F };
};
static_assert(sizeof(PointLight) == 32, "PointLight must match HLSL layout");

struct MeshInfo {
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;
    uint32_t firstInstance = 0;
    uint32_t instanceCount = 0;
};
static_assert(sizeof(MeshInfo) == 16, "MeshInfo must match HLSL layout");

struct Vertex {
    glm::vec3 position{ 0.0F };
    glm::vec3 normal{ 0.0F, 1.0F, 0.0F };
    glm::vec2 uv{ 0.0F };
};
static_assert(sizeof(Vertex) == 32, "Vertex must match the pipeline vertex input layout");

constexpr uint32_t kMaterialFlagNormalMap = 1u << 0;
