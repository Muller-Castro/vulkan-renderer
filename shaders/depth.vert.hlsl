#include "common/frame.hlsli"

[[vk::binding(0, 0)]] ConstantBuffer<FrameUniforms> frame;
[[vk::binding(1, 0)]] StructuredBuffer<InstanceData> instances;
[[vk::binding(2, 0)]] StructuredBuffer<uint> visibleInstances;
[[vk::push_constant]] DepthPushConstants push;

struct VSInput {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

float4 main(VSInput input, uint instanceId : SV_InstanceID) : SV_POSITION {
    uint resolved = (push.mode == 0u) ? instanceId : visibleInstances[instanceId];
    InstanceData instance = instances[resolved];
    float4 worldPosition = mul(instance.model, float4(input.position, 1.0));
    float4x4 viewProjection = (push.mode == 0u) ? frame.lightViewProjection : frame.viewProjection;
    return mul(viewProjection, worldPosition);
}
