#pragma once

#include <volk.h>

#include "core/gpu_allocator.hpp"
#include "gfx/image_desc.hpp"

#include <cstdint>
#include <vector>

// Pool of transient GPU images owned by one frame slot. Images are reused across frames
// (and across same-description resources within a frame) instead of being allocated and
// destroyed every frame.
class TransientPool {
public:
    void init(GpuAllocator& allocator);
    void shutdown();

    // Acquires an image matching the descriptor; returns an index into the pool.
    uint32_t acquire(const ImageDesc& desc);
    // Marks every pooled image as available for the next frame using this slot.
    void releaseAll();

    const GpuAllocator::Image& image(uint32_t index) const { return entries_[index].image; }
    uint64_t pooledBytes() const { return pooledBytes_; }
    uint32_t imageCount() const { return static_cast<uint32_t>(entries_.size()); }

private:
    struct Entry {
        ImageDesc desc;
        GpuAllocator::Image image;
        bool inUse = false;
        uint64_t bytes = 0;
    };

    GpuAllocator* allocator_ = nullptr;
    std::vector<Entry> entries_;
    uint64_t pooledBytes_ = 0;
};
