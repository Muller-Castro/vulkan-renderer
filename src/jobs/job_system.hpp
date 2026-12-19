#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// Minimal thread pool with dynamic chunk scheduling for parallelFor. Worker count 0 runs
// everything inline on the calling thread (used by --single-threaded and unit tests).
class JobSystem {
public:
    explicit JobSystem(uint32_t workerCount = 0);
    ~JobSystem();

    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    uint32_t workerCount() const { return static_cast<uint32_t>(workers_.size()); }

    void parallelFor(uint32_t count, uint32_t grain, const std::function<void(uint32_t)>& fn);

private:
    void workerLoop();

    std::vector<std::thread> workers_;
    std::mutex mutex_;
    std::condition_variable condition_;
    std::deque<std::function<void()>> queue_;
    bool stop_ = false;
};
