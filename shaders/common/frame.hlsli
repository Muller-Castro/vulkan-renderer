#ifndef VR_COMMON_FRAME_HLSLI
#define VR_COMMON_FRAME_HLSLI

static const uint kMaxTextures = 32;
static const uint kMaxLightsPerTile = 64;
static const uint kTileSize = 16;
static const float kPi = 3.14159265359;

struct FrameUniforms {
    float4x4 viewProjection;
    float4x4 view;
    float4x4 lightViewProjection;
    float4x4 projection;
    float4 cameraPositionTime;      // xyz camera position, w elapsed time (s)
    float4 lightDirectionIntensity; // xyz light travel direction, w intensity
    float4 lightColorShadow;        // rgb directional light color
    float4 ambientExposure;         // rgb ambient color, w exposure
    float4 screen;                  // width, height, 1/width, 1/height
    uint4 counts;                   // instanceCount, meshCount, pointLightCount, unused
    uint4 tileGrid;                 // tileSize, tilesX, tilesY, maxLightsPerTile
    float4 shadowParams;            // x=1/shadowRes, y=normalBias, z=depthBias, w=bloomThreshold
    float4 bloomParams;             // x=bloomIntensity, y=bloomEnabled, z/w unused
    float4 cullParams;              // x=abs(projection[1][1]), y/z/w unused
    float4 frustumPlanes[6];        // xyz normal (inward), w offset
    float4 shadowFrustumPlanes[6];  // xyz normal (inward), w offset (light ortho frustum)
};

struct InstanceData {
    float4x4 model;
    float4x4 normalMatrix;
    float4 bounds;              // xyz world-space center, w radius
    uint meshIndex;
    uint materialIndex;
    uint padding0;
    uint padding1;
};

struct MaterialData {
    float4 baseColorFactor;
    float4 emissiveFactor;      // rgb + intensity
    float metallicFactor;
    float roughnessFactor;
    float normalScale;
    float occlusionStrength;
    uint baseColorTex;
    uint normalTex;
    uint ormTex;
    uint flags;                 // bit 0: normal map present
};

struct PointLight {
    float4 positionRadius;      // xyz world position, w radius
    float4 colorIntensity;      // rgb color, w intensity
};

struct MeshInfo {
    uint firstIndex;
    uint indexCount;
    uint firstInstance;
    uint instanceCount;
};

struct DrawIndexedIndirectCommand {
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};

// Push constant layouts (kept 4-byte sized).
struct DepthPushConstants {
    uint mode; // 0 = shadow pass (direct range), 1 = depth pre-pass (camera visible list),
               // 2 = shadow pass (culled shadow casters)
};

struct BloomPushConstants {
    uint mode; // 0 = threshold prefilter, 1 = box downsample
};

struct TonemapPushConstants {
    uint bloomEnabled;
};

#endif // VR_COMMON_FRAME_HLSLI
