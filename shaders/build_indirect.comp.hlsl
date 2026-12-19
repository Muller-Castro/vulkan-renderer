#include "common/frame.hlsli"

[[vk::binding(0, 0)]] ConstantBuffer<FrameUniforms> frame;
[[vk::binding(1, 0)]] StructuredBuffer<MeshInfo> meshInfos;
[[vk::binding(2, 0)]] StructuredBuffer<uint> meshCounters;
[[vk::binding(3, 0)]] RWStructuredBuffer<DrawIndexedIndirectCommand> indirectCommands;

[numthreads(64, 1, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID) {
    uint meshIndex = dispatchId.x;
    if (meshIndex >= frame.counts.y) {
        return;
    }

    MeshInfo mesh = meshInfos[meshIndex];
    uint visibleCount = min(meshCounters[meshIndex], mesh.instanceCount);

    DrawIndexedIndirectCommand command;
    command.indexCount = mesh.indexCount;
    command.instanceCount = visibleCount;
    command.firstIndex = mesh.firstIndex;
    command.vertexOffset = 0;
    command.firstInstance = mesh.firstInstance;
    indirectCommands[meshIndex] = command;
}
