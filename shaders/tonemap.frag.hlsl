#include "common/frame.hlsli"

[[vk::binding(0, 0)]] ConstantBuffer<FrameUniforms> frame;
[[vk::binding(0, 1)]] Texture2D hdrTexture;
[[vk::binding(1, 1)]] Texture2D bloomTexture;
[[vk::binding(2, 1)]] SamplerState linearSampler;
[[vk::push_constant]] TonemapPushConstants push;

struct PSInput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float3 AcesToneMap(float3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float4 main(PSInput input) : SV_Target {
    float3 color = hdrTexture.Sample(linearSampler, input.uv).rgb;
    if (push.bloomEnabled != 0u) {
        color += bloomTexture.Sample(linearSampler, input.uv).rgb * frame.bloomParams.x;
    }
    color *= frame.ambientExposure.w;
    color = AcesToneMap(max(color, 0.0));
    return float4(color, 1.0);
}
