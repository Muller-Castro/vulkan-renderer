#include "common/frame.hlsli"

[[vk::binding(0, 0)]] ConstantBuffer<FrameUniforms> frame;
[[vk::binding(1, 0)]] StructuredBuffer<PointLight> lights;
[[vk::binding(2, 0)]] RWStructuredBuffer<uint> tileCounts;
[[vk::binding(3, 0)]] RWStructuredBuffer<uint> tileIndices;

[numthreads(64, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint3 groupThread : SV_GroupThreadID) {
    const uint tilesX = frame.tileGrid.y;
    const uint tilesY = frame.tileGrid.z;
    const uint tileIndex = groupId.x;
    if (tileIndex >= tilesX * tilesY) {
        return;
    }

    const uint2 tileCoord = uint2(tileIndex % tilesX, tileIndex / tilesX);
    const float2 tileMin = float2(tileCoord * kTileSize);
    const float2 tileMax = tileMin + float2(kTileSize, kTileSize);
    const uint lightCount = frame.counts.z;

    for (uint lightIndex = groupThread.x; lightIndex < lightCount; lightIndex += 64) {
        PointLight light = lights[lightIndex];
        float4 clip = mul(frame.viewProjection, float4(light.positionRadius.xyz, 1.0));
        if (clip.w <= 0.001) {
            continue;
        }
        const float2 ndc = clip.xy / clip.w;
        const float2 pixel = (ndc * 0.5 + 0.5) * frame.screen.xy;
        const float radiusPixels = light.positionRadius.w * frame.cullParams.x * 0.5 * frame.screen.y / clip.w;
        const float2 closest = clamp(pixel, tileMin, tileMax);
        const float2 delta = closest - pixel;
        if (dot(delta, delta) <= radiusPixels * radiusPixels) {
            uint slot = 0;
            InterlockedAdd(tileCounts[tileIndex], 1u, slot);
            if (slot < frame.tileGrid.w) {
                tileIndices[tileIndex * frame.tileGrid.w + slot] = lightIndex;
            }
        }
    }
}
