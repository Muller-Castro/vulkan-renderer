#include "test_framework.hpp"

#include "jobs/job_system.hpp"

#include <atomic>
#include <vector>

TEST_CASE(job_system_parallel_for_covers_every_index) {
    JobSystem jobs(3);
    std::vector<uint32_t> values(2000, 0);
    jobs.parallelFor(static_cast<uint32_t>(values.size()), 32, [&](uint32_t index) { values[index] = index * 3 + 1; });

    bool ok = true;
    for (uint32_t i = 0; i < values.size(); ++i) {
        if (values[i] != i * 3 + 1) {
            ok = false;
            break;
        }
    }
    CHECK(ok);
}

TEST_CASE(job_system_handles_inline_and_edge_cases) {
    JobSystem inlineJobs(0);
    std::atomic<uint32_t> sum{ 0 };
    inlineJobs.parallelFor(100, 16, [&](uint32_t index) { sum.fetch_add(index); });
    CHECK(sum.load() == 4950);

    JobSystem jobs(2);
    std::atomic<uint32_t> emptyCount{ 0 };
    jobs.parallelFor(0, 8, [&](uint32_t) { emptyCount.fetch_add(1); });
    CHECK(emptyCount.load() == 0);

    std::atomic<uint32_t> smallCount{ 0 };
    jobs.parallelFor(5, 16, [&](uint32_t) { smallCount.fetch_add(1); });
    CHECK(smallCount.load() == 5);
}

TEST_CASE(job_system_repeated_calls_complete_cleanly) {
    JobSystem jobs(4);
    std::atomic<uint32_t> total{ 0 };
    for (uint32_t iteration = 0; iteration < 1000; ++iteration) {
        jobs.parallelFor(64, 1, [&](uint32_t) { total.fetch_add(1, std::memory_order_relaxed); });
    }
    CHECK(total.load() == 64000);
}
