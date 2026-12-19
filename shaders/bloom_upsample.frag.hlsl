#include "common/frame.hlsli"

[[vk::binding(0, 0)]] ConstantBuffer<FrameUniforms> frame;
[[vk::binding(0, 1)]] Texture2D baseTexture;
[[vk::binding(1, 1)]] Texture2D lowerMipTexture;
[[vk::binding(2, 1)]] SamplerState linearSampler;

struct PSInput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float4 main(PSInput input) : SV_Target {
    uint width = 0;
    uint height = 0;
    lowerMipTexture.GetDimensions(width, height);
    const float2 texel = 1.0 / float2(width, height);
    const float2 offsets[4] = {float2(-1.0, -1.0), float2(1.0, -1.0), float2(-1.0, 1.0), float2(1.0, 1.0)};

    float3 upsampled = float3(0.0, 0.0, 0.0);
    [unroll] for (int i = 0; i < 4; ++i) {
        upsampled += lowerMipTexture.Sample(linearSampler, input.uv + offsets[i] * texel).rgb;
    }
    upsampled *= 0.25;

    const float3 baseColor = baseTexture.Sample(linearSampler, input.uv).rgb;
    return float4(baseColor + upsampled * 0.75, 1.0);
}
