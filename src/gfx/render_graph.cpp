#include "gfx/render_graph.hpp"

#include "core/debug_utils.hpp"
#include "core/gpu_allocator.hpp"
#include "gfx/gpu_timer.hpp"
#include "gfx/transient_pool.hpp"
#include "util/log.hpp"
#include "util/vk_check.hpp"

#include <algorithm>
#include <array>
#include <queue>

ImageAccess makeImageAccess(ImageUsage usage, VkPipelineStageFlags2 stage) {
    ImageAccess access;
    switch (usage) {
        case ImageUsage::Sampled:
            access.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            access.stage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            access.access = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
            access.write = false;
            break;
        case ImageUsage::StorageRead:
            access.layout = VK_IMAGE_LAYOUT_GENERAL;
            access.stage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            access.access = VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
            access.write = false;
            break;
        case ImageUsage::StorageWrite:
            access.layout = VK_IMAGE_LAYOUT_GENERAL;
            access.stage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            access.access = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            access.write = true;
            break;
        case ImageUsage::TransferSrc:
            access.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            access.stage = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            access.access = VK_ACCESS_2_TRANSFER_READ_BIT;
            access.write = false;
            break;
        case ImageUsage::TransferDst:
            access.layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            access.stage = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            access.access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            access.write = true;
            break;
        case ImageUsage::ColorAttachmentWrite:
            access.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            access.stage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            access.access = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
            access.write = true;
            break;
        case ImageUsage::DepthAttachmentWrite:
            access.layout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
            access.stage = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
            access.access = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            access.write = true;
            break;
        case ImageUsage::DepthAttachmentRead:
            access.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
            access.stage = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
            access.access = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
            access.write = false;
            break;
    }
    if (stage != VK_PIPELINE_STAGE_2_NONE) {
        access.stage = stage;
    }
    return access;
}

BufferAccess makeBufferAccess(BufferUsage usage, VkPipelineStageFlags2 stage) {
    BufferAccess access;
    switch (usage) {
        case BufferUsage::UniformRead:
            access.stage = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;
            access.access = VK_ACCESS_2_UNIFORM_READ_BIT;
            access.write = false;
            break;
        case BufferUsage::StorageRead:
            access.stage = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            access.access = VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
            access.write = false;
            break;
        case BufferUsage::StorageWrite:
            access.stage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            access.access = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            access.write = true;
            break;
        case BufferUsage::VertexRead:
            access.stage = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
            access.access = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT;
            access.write = false;
            break;
        case BufferUsage::IndexRead:
            access.stage = VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT;
            access.access = VK_ACCESS_2_INDEX_READ_BIT;
            access.write = false;
            break;
        case BufferUsage::IndirectRead:
            access.stage = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
            access.access = VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
            access.write = false;
            break;
        case BufferUsage::TransferSrc:
            access.stage = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            access.access = VK_ACCESS_2_TRANSFER_READ_BIT;
            access.write = false;
            break;
        case BufferUsage::TransferDst:
            access.stage = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            access.access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            access.write = true;
            break;
    }
    if (stage != VK_PIPELINE_STAGE_2_NONE) {
        access.stage = stage;
    }
    return access;
}

void RenderGraph::PassBuilder::readImage(ImageHandle handle, ImageUsage usage, VkPipelineStageFlags2 stage) {
    readImage(handle, makeImageAccess(usage, stage));
}

void RenderGraph::PassBuilder::writeImage(ImageHandle handle, ImageUsage usage, VkPipelineStageFlags2 stage) {
    writeImage(handle, makeImageAccess(usage, stage));
}

void RenderGraph::PassBuilder::readImage(ImageHandle handle, ImageAccess access) {
    if (!handle.valid()) {
        util::fatal("RenderGraph: invalid image handle in pass '{}'", graph->passes_[passIndex].name);
    }
    graph->passes_[passIndex].imageAccesses.emplace_back(handle, access);
}

void RenderGraph::PassBuilder::writeImage(ImageHandle handle, ImageAccess access) {
    if (!handle.valid()) {
        util::fatal("RenderGraph: invalid image handle in pass '{}'", graph->passes_[passIndex].name);
    }
    graph->passes_[passIndex].imageAccesses.emplace_back(handle, access);
}

void RenderGraph::PassBuilder::readBuffer(BufferHandle handle, BufferUsage usage, VkPipelineStageFlags2 stage) {
    readBuffer(handle, makeBufferAccess(usage, stage));
}

void RenderGraph::PassBuilder::writeBuffer(BufferHandle handle, BufferUsage usage, VkPipelineStageFlags2 stage) {
    writeBuffer(handle, makeBufferAccess(usage, stage));
}

void RenderGraph::PassBuilder::readBuffer(BufferHandle handle, BufferAccess access) {
    if (!handle.valid()) {
        util::fatal("RenderGraph: invalid buffer handle in pass '{}'", graph->passes_[passIndex].name);
    }
    graph->passes_[passIndex].bufferAccesses.emplace_back(handle, access);
}

void RenderGraph::PassBuilder::writeBuffer(BufferHandle handle, BufferAccess access) {
    if (!handle.valid()) {
        util::fatal("RenderGraph: invalid buffer handle in pass '{}'", graph->passes_[passIndex].name);
    }
    graph->passes_[passIndex].bufferAccesses.emplace_back(handle, access);
}

void RenderGraph::reset() {
    images_.clear();
    buffers_.clear();
    passes_.clear();
    executionOrder_.clear();
    finalImageBarriers_.clear();
    compiledPassInfo_.clear();
    resolvedImages_.clear();
    resolvedBuffers_.clear();
    transientRequestedBytes_ = 0;
    transientImageCount_ = 0;
}

RenderGraph::ImageHandle RenderGraph::importImage(std::string name, VkImage image, VkImageView view, VkFormat format,
        VkExtent2D extent, VkImageAspectFlags aspect, VkImageLayout initialLayout, VkImageLayout finalLayout) {
    ImageResource resource;
    resource.name = std::move(name);
    resource.imported = true;
    resource.image = image;
    resource.view = view;
    resource.format = format;
    resource.extent = extent;
    resource.aspect = aspect;
    resource.initialLayout = initialLayout;
    resource.finalLayout = finalLayout;
    images_.push_back(std::move(resource));
    return ImageHandle{ static_cast<uint32_t>(images_.size() - 1) };
}

RenderGraph::ImageHandle RenderGraph::createImage(std::string name, const ImageDesc& desc) {
    ImageResource resource;
    resource.name = std::move(name);
    resource.imported = false;
    resource.format = desc.format;
    resource.extent = desc.extent;
    resource.aspect = desc.aspect;
    resource.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    resource.transientDesc = desc;
    images_.push_back(std::move(resource));
    transientRequestedBytes_ += estimateImageBytes(desc);
    ++transientImageCount_;
    return ImageHandle{ static_cast<uint32_t>(images_.size() - 1) };
}

RenderGraph::BufferHandle RenderGraph::importBuffer(
        std::string name, VkBuffer buffer, VkDeviceSize size, VkDeviceSize offset, VkDeviceSize range) {
    BufferResource resource;
    resource.name = std::move(name);
    resource.buffer = buffer;
    resource.size = size;
    resource.offset = offset;
    resource.range = range;
    buffers_.push_back(std::move(resource));
    return BufferHandle{ static_cast<uint32_t>(buffers_.size() - 1) };
}

void RenderGraph::addGraphicsPass(GraphicsPassDesc desc, SetupFn setup, ExecuteFn execute) {
    Pass pass;
    pass.name = desc.name;
    pass.graphics = true;
    pass.graphicsDesc = std::move(desc);
    pass.setup = std::move(setup);
    pass.execute = std::move(execute);
    passes_.push_back(std::move(pass));
}

void RenderGraph::addComputePass(std::string name, SetupFn setup, ExecuteFn execute) {
    Pass pass;
    pass.name = std::move(name);
    pass.graphics = false;
    pass.setup = std::move(setup);
    pass.execute = std::move(execute);
    passes_.push_back(std::move(pass));
}

void RenderGraph::compileAccesses() {
    for (size_t i = 0; i < passes_.size(); ++i) {
        Pass& pass = passes_[i];
        pass.imageAccesses.clear();
        pass.bufferAccesses.clear();

        if (pass.graphics) {
            for (ImageHandle handle : pass.graphicsDesc.colorAttachments) {
                if (handle.index >= images_.size()) {
                    util::fatal("RenderGraph: pass '{}' references an invalid color attachment", pass.name);
                }
                pass.imageAccesses.emplace_back(handle, makeImageAccess(ImageUsage::ColorAttachmentWrite));
            }
            if (pass.graphicsDesc.depthAttachment.valid()) {
                if (pass.graphicsDesc.depthAttachment.index >= images_.size()) {
                    util::fatal("RenderGraph: pass '{}' references an invalid depth attachment", pass.name);
                }
                pass.imageAccesses.emplace_back(pass.graphicsDesc.depthAttachment,
                        makeImageAccess(pass.graphicsDesc.depthReadOnly ? ImageUsage::DepthAttachmentRead
                                                                        : ImageUsage::DepthAttachmentWrite));
            }
        }

        PassBuilder builder{ this, i };
        if (pass.setup) {
            pass.setup(builder);
        }

        if (pass.graphics) {
            VkExtent2D area = pass.graphicsDesc.renderArea;
            if (area.width == 0 || area.height == 0) {
                if (!pass.graphicsDesc.colorAttachments.empty()) {
                    area = images_[pass.graphicsDesc.colorAttachments.front().index].extent;
                } else if (pass.graphicsDesc.depthAttachment.valid()) {
                    area = images_[pass.graphicsDesc.depthAttachment.index].extent;
                }
            }
            pass.renderArea = area;
        }
    }
}

std::vector<uint32_t> RenderGraph::sortPasses() const {
    const size_t count = passes_.size();
    std::vector<std::vector<uint32_t>> adjacency(count);

    auto addEdge = [&](uint32_t from, uint32_t to) {
        if (from != to) {
            adjacency[from].push_back(to);
        }
    };

    // Dependency contract: for each resource, writer passes are ordered in declaration order
    // (write-after-write), and every reader is ordered after all writers (read-after-write).
    std::vector<std::vector<uint32_t>> imageWriters(images_.size());
    std::vector<std::vector<uint32_t>> imageReaders(images_.size());
    std::vector<std::vector<uint32_t>> bufferWriters(buffers_.size());
    std::vector<std::vector<uint32_t>> bufferReaders(buffers_.size());

    for (uint32_t passIndex = 0; passIndex < count; ++passIndex) {
        const Pass& pass = passes_[passIndex];
        for (const auto& [handle, access] : pass.imageAccesses) {
            const size_t resource = handle.index;
            if (access.write) {
                imageWriters[resource].push_back(passIndex);
            } else {
                imageReaders[resource].push_back(passIndex);
            }
        }
        for (const auto& [handle, access] : pass.bufferAccesses) {
            const size_t resource = handle.index;
            if (access.write) {
                bufferWriters[resource].push_back(passIndex);
            } else {
                bufferReaders[resource].push_back(passIndex);
            }
        }
    }

    auto addResourceEdges = [&](const std::vector<uint32_t>& writers, const std::vector<uint32_t>& readers) {
        for (size_t i = 1; i < writers.size(); ++i) {
            addEdge(writers[i - 1], writers[i]);
        }
        for (uint32_t writer : writers) {
            for (uint32_t reader : readers) {
                addEdge(writer, reader);
            }
        }
    };
    for (size_t i = 0; i < images_.size(); ++i) {
        addResourceEdges(imageWriters[i], imageReaders[i]);
    }
    for (size_t i = 0; i < buffers_.size(); ++i) {
        addResourceEdges(bufferWriters[i], bufferReaders[i]);
    }

    std::vector<uint32_t> indegree(count, 0);
    for (auto& neighbors : adjacency) {
        std::sort(neighbors.begin(), neighbors.end());
        neighbors.erase(std::unique(neighbors.begin(), neighbors.end()), neighbors.end());
        for (uint32_t to : neighbors) {
            ++indegree[to];
        }
    }

    std::priority_queue<uint32_t, std::vector<uint32_t>, std::greater<>> ready;
    for (uint32_t i = 0; i < count; ++i) {
        if (indegree[i] == 0) {
            ready.push(i);
        }
    }

    std::vector<uint32_t> order;
    order.reserve(count);
    while (!ready.empty()) {
        const uint32_t current = ready.top();
        ready.pop();
        order.push_back(current);
        for (uint32_t next : adjacency[current]) {
            if (--indegree[next] == 0) {
                ready.push(next);
            }
        }
    }

    if (order.size() != count) {
        util::fatal("RenderGraph: dependency cycle detected ({} of {} passes ordered)", order.size(), count);
    }
    return order;
}

void RenderGraph::compileBarriers(const std::vector<uint32_t>& order) {
    for (ImageResource& image : images_) {
        image.stateLayout = image.initialLayout;
        image.lastStage = VK_PIPELINE_STAGE_2_NONE;
        image.lastAccess = VK_ACCESS_2_NONE;
        image.writeStage = VK_PIPELINE_STAGE_2_NONE;
        image.writeAccess = VK_ACCESS_2_NONE;
        image.prevWasWrite = false;
        image.hasPreviousAccess = false;
        image.lastPass = -1;
    }
    for (BufferResource& buffer : buffers_) {
        buffer.lastStage = VK_PIPELINE_STAGE_2_NONE;
        buffer.lastAccess = VK_ACCESS_2_NONE;
        buffer.writeStage = VK_PIPELINE_STAGE_2_NONE;
        buffer.writeAccess = VK_ACCESS_2_NONE;
        buffer.prevWasWrite = false;
        buffer.hasPreviousAccess = false;
    }

    finalImageBarriers_.clear();
    compiledPassInfo_.clear();
    compiledPassInfo_.reserve(order.size());

    for (size_t position = 0; position < order.size(); ++position) {
        Pass& pass = passes_[order[position]];
        pass.imageBarriers.clear();
        pass.bufferBarriers.clear();

        for (const auto& [handle, access] : pass.imageAccesses) {
            ImageResource& image = images_[handle.index];
            bool needBarrier = false;
            VkPipelineStageFlags2 srcStage = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
            VkAccessFlags2 srcAccess = VK_ACCESS_2_NONE;

            if (access.write) {
                needBarrier = image.stateLayout != access.layout || image.hasPreviousAccess ||
                        image.writeStage != VK_PIPELINE_STAGE_2_NONE;
                srcStage = image.lastStage != VK_PIPELINE_STAGE_2_NONE ? image.lastStage
                                                                       : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
                srcAccess = image.prevWasWrite ? image.lastAccess : VK_ACCESS_2_NONE;
            } else {
                needBarrier = image.stateLayout != access.layout || image.writeStage != VK_PIPELINE_STAGE_2_NONE ||
                        (image.hasPreviousAccess && image.lastStage != access.stage);
                if (image.writeStage != VK_PIPELINE_STAGE_2_NONE) {
                    srcStage = image.writeStage;
                    srcAccess = image.writeAccess;
                } else {
                    srcStage = image.lastStage != VK_PIPELINE_STAGE_2_NONE ? image.lastStage
                                                                           : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
                    srcAccess = VK_ACCESS_2_NONE;
                }
            }

            if (needBarrier) {
                pass.imageBarriers.push_back(ImageBarrier{ handle.index, image.stateLayout, access.layout, srcStage,
                        srcAccess, access.stage, access.access, image.aspect });
            }

            image.stateLayout = access.layout;
            image.lastStage = access.stage;
            image.lastAccess = access.access;
            image.prevWasWrite = access.write;
            image.hasPreviousAccess = true;
            if (access.write) {
                image.writeStage = access.stage;
                image.writeAccess = access.access;
            } else {
                // The write has now been synchronized to a reader; later readers chain off
                // the previous read instead of re-barriering against the stale write.
                image.writeStage = VK_PIPELINE_STAGE_2_NONE;
                image.writeAccess = VK_ACCESS_2_NONE;
            }
            image.lastPass = static_cast<int>(position);
        }

        for (const auto& [handle, access] : pass.bufferAccesses) {
            BufferResource& buffer = buffers_[handle.index];
            bool needBarrier = false;
            VkPipelineStageFlags2 srcStage = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
            VkAccessFlags2 srcAccess = VK_ACCESS_2_NONE;

            if (access.write) {
                needBarrier = buffer.hasPreviousAccess || buffer.writeStage != VK_PIPELINE_STAGE_2_NONE;
                srcStage = buffer.lastStage != VK_PIPELINE_STAGE_2_NONE ? buffer.lastStage
                                                                        : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
                srcAccess = buffer.prevWasWrite ? buffer.lastAccess : VK_ACCESS_2_NONE;
            } else {
                needBarrier = buffer.writeStage != VK_PIPELINE_STAGE_2_NONE ||
                        (buffer.hasPreviousAccess && buffer.lastStage != access.stage);
                if (buffer.writeStage != VK_PIPELINE_STAGE_2_NONE) {
                    srcStage = buffer.writeStage;
                    srcAccess = buffer.writeAccess;
                } else {
                    srcStage = buffer.lastStage != VK_PIPELINE_STAGE_2_NONE ? buffer.lastStage
                                                                            : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
                    srcAccess = VK_ACCESS_2_NONE;
                }
            }

            if (needBarrier) {
                pass.bufferBarriers.push_back(
                        BufferBarrier{ handle.index, srcStage, srcAccess, access.stage, access.access });
            }

            buffer.lastStage = access.stage;
            buffer.lastAccess = access.access;
            buffer.prevWasWrite = access.write;
            buffer.hasPreviousAccess = true;
            if (access.write) {
                buffer.writeStage = access.stage;
                buffer.writeAccess = access.access;
            } else {
                buffer.writeStage = VK_PIPELINE_STAGE_2_NONE;
                buffer.writeAccess = VK_ACCESS_2_NONE;
            }
        }

        compiledPassInfo_.push_back(
                CompiledPassInfo{ pass.name, pass.graphics, pass.imageBarriers, pass.bufferBarriers });
    }

    for (size_t i = 0; i < images_.size(); ++i) {
        ImageResource& image = images_[i];
        if (!image.imported || image.finalLayout == VK_IMAGE_LAYOUT_UNDEFINED) {
            continue;
        }
        if (image.stateLayout != image.finalLayout) {
            finalImageBarriers_.push_back(ImageBarrier{ static_cast<uint32_t>(i), image.stateLayout, image.finalLayout,
                    image.lastStage != VK_PIPELINE_STAGE_2_NONE ? image.lastStage : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                    image.prevWasWrite ? image.lastAccess : VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT,
                    VK_ACCESS_2_NONE, image.aspect });
        }
    }
}

void RenderGraph::compile() {
    compileAccesses();
    executionOrder_ = sortPasses();
    compileBarriers(executionOrder_);
}

void RenderGraph::emitBarriers(VkCommandBuffer cmd, const Pass& pass) const {
    if (pass.imageBarriers.empty() && pass.bufferBarriers.empty()) {
        return;
    }

    std::vector<VkImageMemoryBarrier2> imageBarriers;
    imageBarriers.reserve(pass.imageBarriers.size());
    for (const ImageBarrier& barrier : pass.imageBarriers) {
        VkImageMemoryBarrier2 out{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
        out.srcStageMask = barrier.srcStage;
        out.srcAccessMask = barrier.srcAccess;
        out.dstStageMask = barrier.dstStage;
        out.dstAccessMask = barrier.dstAccess;
        out.oldLayout = barrier.oldLayout;
        out.newLayout = barrier.newLayout;
        out.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        out.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        out.image = resolvedImages_[barrier.imageIndex].image;
        out.subresourceRange.aspectMask = barrier.aspect;
        out.subresourceRange.baseMipLevel = 0;
        out.subresourceRange.levelCount = 1;
        out.subresourceRange.baseArrayLayer = 0;
        out.subresourceRange.layerCount = 1;
        imageBarriers.push_back(out);
    }

    std::vector<VkBufferMemoryBarrier2> bufferBarriers;
    bufferBarriers.reserve(pass.bufferBarriers.size());
    for (const BufferBarrier& barrier : pass.bufferBarriers) {
        VkBufferMemoryBarrier2 out{ VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2 };
        out.srcStageMask = barrier.srcStage;
        out.srcAccessMask = barrier.srcAccess;
        out.dstStageMask = barrier.dstStage;
        out.dstAccessMask = barrier.dstAccess;
        out.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        out.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        out.buffer = resolvedBuffers_[barrier.bufferIndex];
        out.offset = buffers_[barrier.bufferIndex].offset;
        out.size = buffers_[barrier.bufferIndex].range;
        bufferBarriers.push_back(out);
    }

    VkDependencyInfo dependency{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dependency.imageMemoryBarrierCount = static_cast<uint32_t>(imageBarriers.size());
    dependency.pImageMemoryBarriers = imageBarriers.empty() ? nullptr : imageBarriers.data();
    dependency.bufferMemoryBarrierCount = static_cast<uint32_t>(bufferBarriers.size());
    dependency.pBufferMemoryBarriers = bufferBarriers.empty() ? nullptr : bufferBarriers.data();
    vkCmdPipelineBarrier2(cmd, &dependency);
}

void RenderGraph::emitFinalBarriers(VkCommandBuffer cmd) const {
    if (finalImageBarriers_.empty()) {
        return;
    }
    std::vector<VkImageMemoryBarrier2> barriers;
    barriers.reserve(finalImageBarriers_.size());
    for (const ImageBarrier& barrier : finalImageBarriers_) {
        VkImageMemoryBarrier2 out{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
        out.srcStageMask = barrier.srcStage;
        out.srcAccessMask = barrier.srcAccess;
        out.dstStageMask = barrier.dstStage;
        out.dstAccessMask = barrier.dstAccess;
        out.oldLayout = barrier.oldLayout;
        out.newLayout = barrier.newLayout;
        out.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        out.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        out.image = resolvedImages_[barrier.imageIndex].image;
        out.subresourceRange.aspectMask = barrier.aspect;
        out.subresourceRange.baseMipLevel = 0;
        out.subresourceRange.levelCount = 1;
        out.subresourceRange.baseArrayLayer = 0;
        out.subresourceRange.layerCount = 1;
        barriers.push_back(out);
    }
    VkDependencyInfo dependency{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dependency.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
    dependency.pImageMemoryBarriers = barriers.data();
    vkCmdPipelineBarrier2(cmd, &dependency);
}

void RenderGraph::resolveResources(TransientPool& pool) {
    resolvedImages_.resize(images_.size());
    for (size_t i = 0; i < images_.size(); ++i) {
        const ImageResource& resource = images_[i];
        ResolvedImage& resolved = resolvedImages_[i];
        if (resource.imported) {
            resolved.image = resource.image;
            resolved.view = resource.view;
            resolved.extent = resource.extent;
            resolved.format = resource.format;
            resolved.aspect = resource.aspect;
        } else {
            const uint32_t poolIndex = pool.acquire(resource.transientDesc);
            const GpuAllocator::Image& pooled = pool.image(poolIndex);
            resolved.image = pooled.handle;
            resolved.view = pooled.view;
            resolved.extent = pooled.extent;
            resolved.format = pooled.format;
            resolved.aspect = pooled.aspect;
        }
    }
    resolvedBuffers_.resize(buffers_.size());
    for (size_t i = 0; i < buffers_.size(); ++i) {
        resolvedBuffers_[i] = buffers_[i].buffer;
    }
}

void RenderGraph::recordPass(VkCommandBuffer cmd, size_t orderIndex, const DebugUtils* debug, GpuTimer* timer) {
    const uint32_t passIndex = executionOrder_[orderIndex];
    const Pass& pass = passes_[passIndex];
    if (timer != nullptr) {
        timer->writeTimestampAt(cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, static_cast<uint32_t>(1 + 2 * orderIndex));
    }
    if (debug != nullptr) {
        const std::array<float, 4> color = pass.graphics ? std::array<float, 4>{ 0.20F, 0.55F, 0.90F, 1.0F }
                                                         : std::array<float, 4>{ 0.90F, 0.55F, 0.20F, 1.0F };
        debug->beginLabel(cmd, pass.name.c_str(), color);
    }

    emitBarriers(cmd, pass);

    if (pass.graphics) {
        const GraphicsPassDesc& desc = pass.graphicsDesc;
        std::vector<VkRenderingAttachmentInfo> colorAttachments;
        colorAttachments.reserve(desc.colorAttachments.size());
        for (ImageHandle handle : desc.colorAttachments) {
            VkRenderingAttachmentInfo attachment{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
            attachment.imageView = resolvedImages_[handle.index].view;
            attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            attachment.loadOp = desc.clearColor ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
            attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            attachment.clearValue.color = desc.clearColorValue;
            colorAttachments.push_back(attachment);
        }

        VkRenderingAttachmentInfo depthAttachment{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
        if (desc.depthAttachment.valid()) {
            depthAttachment.imageView = resolvedImages_[desc.depthAttachment.index].view;
            depthAttachment.imageLayout = desc.depthReadOnly ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                                                             : VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
            depthAttachment.loadOp = desc.clearDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
            depthAttachment.storeOp = desc.depthReadOnly ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_STORE;
            depthAttachment.clearValue.depthStencil.depth = desc.clearDepthValue;
        }

        VkRenderingInfo renderingInfo{ VK_STRUCTURE_TYPE_RENDERING_INFO };
        renderingInfo.renderArea = { { 0, 0 }, pass.renderArea };
        renderingInfo.layerCount = 1;
        renderingInfo.colorAttachmentCount = static_cast<uint32_t>(colorAttachments.size());
        renderingInfo.pColorAttachments = colorAttachments.empty() ? nullptr : colorAttachments.data();
        renderingInfo.pDepthAttachment = desc.depthAttachment.valid() ? &depthAttachment : nullptr;
        vkCmdBeginRendering(cmd, &renderingInfo);

        VkViewport viewport{};
        viewport.x = 0.0F;
        viewport.y = 0.0F;
        viewport.width = static_cast<float>(pass.renderArea.width);
        viewport.height = static_cast<float>(pass.renderArea.height);
        viewport.minDepth = 0.0F;
        viewport.maxDepth = 1.0F;
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        VkRect2D scissor{ { 0, 0 }, pass.renderArea };
        vkCmdSetScissor(cmd, 0, 1, &scissor);

        if (pass.execute) {
            pass.execute(cmd, *this);
        }
        vkCmdEndRendering(cmd);
    } else if (pass.execute) {
        pass.execute(cmd, *this);
    }

    if (debug != nullptr) {
        debug->endLabel(cmd);
    }
    if (timer != nullptr) {
        timer->writeTimestampAt(cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, static_cast<uint32_t>(2 + 2 * orderIndex));
    }
}

void RenderGraph::recordFinal(VkCommandBuffer cmd, GpuTimer* timer) {
    emitFinalBarriers(cmd);
    if (timer != nullptr) {
        timer->writeTimestampAt(
                cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, static_cast<uint32_t>(1 + 2 * executionOrder_.size()));
    }
}

void RenderGraph::releaseResources(TransientPool& pool) {
    pool.releaseAll();
}

void RenderGraph::execute(VkCommandBuffer cmd, TransientPool& pool, const DebugUtils* debug, GpuTimer* timer) {
    resolveResources(pool);
    if (timer != nullptr) {
        timer->reset(cmd);
        timer->writeTimestampAt(cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0);
    }
    for (size_t orderIndex = 0; orderIndex < executionOrder_.size(); ++orderIndex) {
        recordPass(cmd, orderIndex, debug, timer);
    }
    recordFinal(cmd, timer);
    releaseResources(pool);
}
