#include "common/frame.hlsli"

[[vk::binding(0, 0)]] ConstantBuffer<FrameUniforms> frame;
[[vk::binding(1, 0)]] StructuredBuffer<InstanceData> instances;
[[vk::binding(2, 0)]] StructuredBuffer<uint> visibleInstances;

struct VSInput {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

struct VSOutput {
    float4 position : SV_POSITION;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    nointerpolation uint materialIndex : TEXCOORD3;
};

VSOutput main(VSInput input, uint instanceId : SV_InstanceID) {
    uint visibleId = visibleInstances[instanceId];
    InstanceData instance = instances[visibleId];
    float4 worldPosition = mul(instance.model, float4(input.position, 1.0));

    VSOutput output;
    output.position = mul(frame.viewProjection, worldPosition);
    output.worldPosition = worldPosition.xyz;
    output.worldNormal = normalize(mul((float3x3)instance.normalMatrix, input.normal));
    output.uv = input.uv;
    output.materialIndex = instance.materialIndex;
    return output;
}
