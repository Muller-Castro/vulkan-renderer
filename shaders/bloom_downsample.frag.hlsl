#include "common/frame.hlsli"

[[vk::binding(0, 0)]] ConstantBuffer<FrameUniforms> frame;
[[vk::binding(0, 1)]] Texture2D sourceTexture;
[[vk::binding(1, 1)]] Texture2D unusedTexture;
[[vk::binding(2, 1)]] SamplerState linearSampler;
[[vk::push_constant]] BloomPushConstants push;

struct PSInput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float3 ThresholdSample(float2 uv) {
    const float3 color = sourceTexture.Sample(linearSampler, uv).rgb;
    const float brightness = max(color.r, max(color.g, color.b));
    const float weight = max(brightness - frame.shadowParams.w, 0.0) / max(brightness, 1e-4);
    return color * weight;
}

float4 main(PSInput input) : SV_Target {
    uint width = 0;
    uint height = 0;
    sourceTexture.GetDimensions(width, height);
    const float2 texel = 1.0 / float2(width, height);
    const float2 offsets[4] = {float2(-1.0, -1.0), float2(1.0, -1.0), float2(-1.0, 1.0), float2(1.0, 1.0)};

    float3 result = float3(0.0, 0.0, 0.0);
    if (push.mode == 0u) {
        [unroll] for (int i = 0; i < 4; ++i) {
            result += ThresholdSample(input.uv + offsets[i] * texel);
        }
    } else {
        [unroll] for (int i = 0; i < 4; ++i) {
            result += sourceTexture.Sample(linearSampler, input.uv + offsets[i] * texel).rgb;
        }
    }
    return float4(result * 0.25, 1.0);
}
