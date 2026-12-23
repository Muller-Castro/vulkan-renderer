#include "test_framework.hpp"

#include "gfx/render_graph.hpp"

using BufferBarrier = RenderGraph::BufferBarrier;
using ImageBarrier = RenderGraph::ImageBarrier;

TEST_CASE(render_graph_orders_producer_before_consumer) {
    RenderGraph graph;
    const auto buffer = graph.importBuffer("indirect", reinterpret_cast<VkBuffer>(0x1), 256);

    // Declared out of dependency order on purpose: consumer first, producer second.
    graph.addGraphicsPass(
            { "draw", {}, false, {}, {}, false, 1.0F, false, {} },
            [&](RenderGraph::PassBuilder& builder) { builder.readBuffer(buffer, BufferUsage::IndirectRead); },
            [](VkCommandBuffer, const RenderGraph&) {});
    graph.addComputePass(
            "cull", [&](RenderGraph::PassBuilder& builder) { builder.writeBuffer(buffer, BufferUsage::StorageWrite); },
            [](VkCommandBuffer, const RenderGraph&) {});

    graph.compile();
    const auto& passes = graph.compiledPasses();
    CHECK(passes.size() == 2);
    CHECK(passes[0].name == "cull");
    CHECK(passes[1].name == "draw");

    // The consumer pass must synchronize the compute write against the indirect read.
    CHECK(passes[1].bufferBarriers.size() == 1);
    if (!passes[1].bufferBarriers.empty()) {
        const BufferBarrier& barrier = passes[1].bufferBarriers.front();
        CHECK(barrier.bufferIndex == buffer.index);
        CHECK(barrier.srcStage == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
        CHECK(barrier.srcAccess == VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        CHECK(barrier.dstStage == VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT);
        CHECK(barrier.dstAccess == VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
    }
}

TEST_CASE(render_graph_transitions_transient_image_layouts) {
    RenderGraph graph;
    const ImageDesc desc{ VK_FORMAT_R16G16B16A16_SFLOAT, { 640, 360 },
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1,
        VK_SAMPLE_COUNT_1_BIT };
    const auto hdr = graph.createImage("hdr", desc);

    graph.addGraphicsPass(
            { "pbr", { hdr }, true, {}, {}, false, 1.0F, false, {} }, [](RenderGraph::PassBuilder&) {},
            [](VkCommandBuffer, const RenderGraph&) {});
    graph.addGraphicsPass(
            { "tonemap", {}, false, {}, {}, false, 1.0F, false, {} },
            [&](RenderGraph::PassBuilder& builder) { builder.readImage(hdr, ImageUsage::Sampled); },
            [](VkCommandBuffer, const RenderGraph&) {});

    graph.compile();
    const auto& passes = graph.compiledPasses();
    CHECK(passes.size() == 2);
    CHECK(passes[0].name == "pbr");
    CHECK(passes[1].name == "tonemap");

    // First use of a transient: UNDEFINED -> COLOR_ATTACHMENT_OPTIMAL.
    CHECK(passes[0].imageBarriers.size() == 1);
    if (!passes[0].imageBarriers.empty()) {
        const ImageBarrier& barrier = passes[0].imageBarriers.front();
        CHECK(barrier.oldLayout == VK_IMAGE_LAYOUT_UNDEFINED);
        CHECK(barrier.newLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        CHECK(barrier.srcStage == VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT);
        CHECK(barrier.dstStage == VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
        CHECK(barrier.dstAccess == VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    }

    // Sampled read: COLOR_ATTACHMENT_OPTIMAL -> SHADER_READ_ONLY_OPTIMAL.
    CHECK(passes[1].imageBarriers.size() == 1);
    if (!passes[1].imageBarriers.empty()) {
        const ImageBarrier& barrier = passes[1].imageBarriers.front();
        CHECK(barrier.oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        CHECK(barrier.newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        CHECK(barrier.srcStage == VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
        CHECK(barrier.srcAccess == VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        CHECK(barrier.dstStage == VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
        CHECK(barrier.dstAccess == VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }

    CHECK(graph.transientImageCount() == 1);
    CHECK(graph.transientRequestedBytes() > 0);
}

TEST_CASE(render_graph_transitions_present_image_final_layout) {
    RenderGraph graph;
    const auto swapchain = graph.importImage("swapchain", reinterpret_cast<VkImage>(0x2),
            reinterpret_cast<VkImageView>(0x3), VK_FORMAT_B8G8R8A8_SRGB, { 1280, 720 }, VK_IMAGE_ASPECT_COLOR_BIT,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);

    graph.addGraphicsPass(
            { "tonemap", { swapchain }, false, {}, {}, false, 1.0F, false, {} }, [](RenderGraph::PassBuilder&) {},
            [](VkCommandBuffer, const RenderGraph&) {});

    graph.compile();
    const auto& passes = graph.compiledPasses();
    CHECK(passes.size() == 1);
    CHECK(passes[0].imageBarriers.size() == 1);
    if (!passes[0].imageBarriers.empty()) {
        CHECK(passes[0].imageBarriers.front().oldLayout == VK_IMAGE_LAYOUT_UNDEFINED);
        CHECK(passes[0].imageBarriers.front().newLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
    const auto& finalBarriers = graph.finalImageBarriers();
    CHECK(finalBarriers.size() == 1);
    if (!finalBarriers.empty()) {
        CHECK(finalBarriers.front().oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        CHECK(finalBarriers.front().newLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        CHECK(finalBarriers.front().dstStage == VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT);
    }
}

TEST_CASE(render_graph_does_not_rebarrier_reads_against_stale_write) {
    RenderGraph graph;
    const auto buffer = graph.importBuffer("data", reinterpret_cast<VkBuffer>(0x1), 256);

    graph.addComputePass(
            "write", [&](RenderGraph::PassBuilder& builder) { builder.writeBuffer(buffer, BufferUsage::StorageWrite); },
            [](VkCommandBuffer, const RenderGraph&) {});
    graph.addComputePass(
            "read_a", [&](RenderGraph::PassBuilder& builder) { builder.readBuffer(buffer, BufferUsage::StorageRead); },
            [](VkCommandBuffer, const RenderGraph&) {});
    graph.addComputePass(
            "read_b", [&](RenderGraph::PassBuilder& builder) { builder.readBuffer(buffer, BufferUsage::StorageRead); },
            [](VkCommandBuffer, const RenderGraph&) {});

    graph.compile();
    const auto& passes = graph.compiledPasses();
    CHECK(passes.size() == 3);
    // The first reader synchronizes the write.
    CHECK(passes[1].bufferBarriers.size() == 1);
    if (!passes[1].bufferBarriers.empty()) {
        CHECK(passes[1].bufferBarriers.front().srcStage == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
        CHECK(passes[1].bufferBarriers.front().srcAccess == VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    }
    // The second reader is in the same stage after the first, so no barrier is needed.
    CHECK(passes[2].bufferBarriers.empty());
}

TEST_CASE(render_graph_image_reads_do_not_rebarrier_against_stale_write) {
    RenderGraph graph;
    const ImageDesc desc{ VK_FORMAT_R32G32B32A32_SFLOAT, { 64, 64 }, VK_IMAGE_USAGE_STORAGE_BIT,
        VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_SAMPLE_COUNT_1_BIT };
    const auto image = graph.createImage("storage", desc);

    graph.addComputePass(
            "write", [&](RenderGraph::PassBuilder& builder) { builder.writeImage(image, ImageUsage::StorageWrite); },
            [](VkCommandBuffer, const RenderGraph&) {});
    graph.addComputePass(
            "read_a", [&](RenderGraph::PassBuilder& builder) { builder.readImage(image, ImageUsage::StorageRead); },
            [](VkCommandBuffer, const RenderGraph&) {});
    graph.addComputePass(
            "read_b", [&](RenderGraph::PassBuilder& builder) { builder.readImage(image, ImageUsage::StorageRead); },
            [](VkCommandBuffer, const RenderGraph&) {});

    graph.compile();
    const auto& passes = graph.compiledPasses();
    CHECK(passes.size() == 3);
    // First use of a transient image transitions UNDEFINED -> GENERAL.
    CHECK(passes[0].imageBarriers.size() == 1);
    // read_a synchronizes the write (same GENERAL layout, same stage).
    CHECK(passes[1].imageBarriers.size() == 1);
    // read_b chains off read_a in the same stage, so no extra barrier is needed.
    CHECK(passes[2].imageBarriers.empty());
}
