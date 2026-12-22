#include "common/frame.hlsli"

[[vk::binding(0, 0)]] ConstantBuffer<FrameUniforms> frame;
[[vk::binding(1, 0)]] StructuredBuffer<InstanceData> instances;
[[vk::binding(2, 0)]] StructuredBuffer<MeshInfo> meshInfos;
[[vk::binding(3, 0)]] RWStructuredBuffer<uint> shadowVisibleInstances;
[[vk::binding(4, 0)]] RWStructuredBuffer<uint> shadowMeshCounters;
[[vk::binding(5, 0)]] RWStructuredBuffer<uint> shadowCullStats;

[numthreads(64, 1, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID) {
    uint instanceIndex = dispatchId.x;
    if (instanceIndex >= frame.counts.x) {
        return;
    }

    InstanceData instance = instances[instanceIndex];
    float3 center = instance.bounds.xyz;
    float radius = instance.bounds.w;

    for (int planeIndex = 0; planeIndex < 6; ++planeIndex) {
        float4 plane = frame.shadowFrustumPlanes[planeIndex];
        if (dot(plane.xyz, center) + plane.w < -radius) {
            return;
        }
    }

    MeshInfo mesh = meshInfos[instance.meshIndex];
    uint slot = 0;
    InterlockedAdd(shadowMeshCounters[instance.meshIndex], 1u, slot);
    if (slot < mesh.instanceCount) {
        shadowVisibleInstances[mesh.firstInstance + slot] = instanceIndex;
    }
    InterlockedAdd(shadowCullStats[0], 1u);
}
