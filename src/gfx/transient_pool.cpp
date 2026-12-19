#include "gfx/transient_pool.hpp"

#include "core/gpu_allocator.hpp"

void TransientPool::init(GpuAllocator& allocator) {
    allocator_ = &allocator;
}

void TransientPool::shutdown() {
    if (allocator_ != nullptr) {
        for (Entry& entry : entries_) {
            allocator_->destroyImage(entry.image);
        }
    }
    entries_.clear();
    pooledBytes_ = 0;
    allocator_ = nullptr;
}

uint32_t TransientPool::acquire(const ImageDesc& desc) {
    for (size_t i = 0; i < entries_.size(); ++i) {
        Entry& entry = entries_[i];
        if (!entry.inUse && entry.desc == desc) {
            entry.inUse = true;
            return static_cast<uint32_t>(i);
        }
    }
    Entry entry;
    entry.desc = desc;
    entry.inUse = true;
    entry.bytes = estimateImageBytes(desc);
    entry.image =
            allocator_->createImage(desc.format, desc.extent, desc.usage, desc.aspect, desc.mipLevels, desc.samples);
    pooledBytes_ += entry.bytes;
    entries_.push_back(entry);
    return static_cast<uint32_t>(entries_.size() - 1);
}

void TransientPool::releaseAll() {
    for (Entry& entry : entries_) {
        entry.inUse = false;
    }
}
