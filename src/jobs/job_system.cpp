#include "jobs/job_system.hpp"

#include <algorithm>
#include <memory>

namespace {

// Shared by the calling thread and worker tasks so the completion condition variable cannot
// be destroyed while a worker is still notifying it after the caller has already returned.
struct ParallelForState {
    std::atomic<uint32_t> nextChunk{ 0 };
    std::atomic<uint32_t> remaining{ 0 };
    std::mutex mutex;
    std::condition_variable condition;
};

} // namespace

JobSystem::JobSystem(uint32_t workerCount) {
    workers_.reserve(workerCount);
    for (uint32_t i = 0; i < workerCount; ++i) {
        workers_.emplace_back([this]() { workerLoop(); });
    }
}

JobSystem::~JobSystem() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    condition_.notify_all();
    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

void JobSystem::workerLoop() {
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            condition_.wait(lock, [this]() { return stop_ || !queue_.empty(); });
            if (stop_ && queue_.empty()) {
                return;
            }
            task = std::move(queue_.front());
            queue_.pop_front();
        }
        task();
    }
}

void JobSystem::parallelFor(uint32_t count, uint32_t grain, const std::function<void(uint32_t)>& fn) {
    if (count == 0) {
        return;
    }
    const uint32_t workerCount = static_cast<uint32_t>(workers_.size());
    if (workerCount == 0 || count <= grain) {
        for (uint32_t i = 0; i < count; ++i) {
            fn(i);
        }
        return;
    }

    const uint32_t chunkSize = std::max(grain, (count + workerCount * 4 - 1) / (workerCount * 4));
    const uint32_t chunkCount = (count + chunkSize - 1) / chunkSize;
    const auto state = std::make_shared<ParallelForState>();
    state->remaining.store(workerCount, std::memory_order_relaxed);

    for (uint32_t worker = 0; worker < workerCount; ++worker) {
        std::function<void()> task = [&, state]() {
            while (true) {
                const uint32_t chunk = state->nextChunk.fetch_add(1, std::memory_order_relaxed);
                if (chunk >= chunkCount) {
                    break;
                }
                const uint32_t begin = chunk * chunkSize;
                const uint32_t end = std::min(count, begin + chunkSize);
                for (uint32_t i = begin; i < end; ++i) {
                    fn(i);
                }
            }
            if (state->remaining.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->condition.notify_one();
            }
        };
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push_back(std::move(task));
        }
        condition_.notify_one();
    }

    // The calling thread participates in the work as well.
    while (true) {
        const uint32_t chunk = state->nextChunk.fetch_add(1, std::memory_order_relaxed);
        if (chunk >= chunkCount) {
            break;
        }
        const uint32_t begin = chunk * chunkSize;
        const uint32_t end = std::min(count, begin + chunkSize);
        for (uint32_t i = begin; i < end; ++i) {
            fn(i);
        }
    }

    std::unique_lock<std::mutex> lock(state->mutex);
    state->condition.wait(lock, [&]() { return state->remaining.load(std::memory_order_acquire) == 0; });
}
