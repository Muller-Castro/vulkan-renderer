#include "jobs/job_system.hpp"

#include <algorithm>
#include <memory>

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
    auto nextChunk = std::make_shared<std::atomic<uint32_t>>(0);
    std::atomic<uint32_t> remainingStages{ workerCount };
    std::mutex doneMutex;
    std::condition_variable doneCondition;

    for (uint32_t worker = 0; worker < workerCount; ++worker) {
        std::function<void()> task = [&, nextChunk]() {
            while (true) {
                const uint32_t chunk = nextChunk->fetch_add(1, std::memory_order_relaxed);
                if (chunk >= chunkCount) {
                    break;
                }
                const uint32_t begin = chunk * chunkSize;
                const uint32_t end = std::min(count, begin + chunkSize);
                for (uint32_t i = begin; i < end; ++i) {
                    fn(i);
                }
            }
            if (remainingStages.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                std::lock_guard<std::mutex> lock(doneMutex);
                doneCondition.notify_one();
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
        const uint32_t chunk = nextChunk->fetch_add(1, std::memory_order_relaxed);
        if (chunk >= chunkCount) {
            break;
        }
        const uint32_t begin = chunk * chunkSize;
        const uint32_t end = std::min(count, begin + chunkSize);
        for (uint32_t i = begin; i < end; ++i) {
            fn(i);
        }
    }

    std::unique_lock<std::mutex> lock(doneMutex);
    doneCondition.wait(lock, [&]() { return remainingStages.load(std::memory_order_acquire) == 0; });
}
