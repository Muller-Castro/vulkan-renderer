#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct BenchmarkMetadata {
    std::string deviceName;
    std::string driverName;
    std::string driverInfo;
    std::string apiVersion;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t warmupFrames = 0;
    uint32_t measuredFrames = 0;
    uint32_t instances = 0;
    uint32_t pointLights = 0;
    bool gpuCull = true;
    bool shadowCull = true;
    bool depthPrepass = true;
    bool bloom = true;
    bool multiThreaded = true;
    std::string scene = "demo";
};

struct BenchmarkFrame {
    double cpuMs = 0.0;
    double gpuTotalMs = 0.0;
    uint32_t visibleInstances = 0;
    uint32_t shadowVisibleInstances = 0;
    std::vector<std::pair<std::string, double>> passMilliseconds;
};

// Collects per-frame timings after warmup, prints a percentile summary, and writes a CSV.
class BenchmarkRunner {
public:
    void setMetadata(BenchmarkMetadata metadata) { metadata_ = std::move(metadata); }
    void addFrame(BenchmarkFrame frame) { frames_.push_back(std::move(frame)); }
    void finish(const std::string& csvPath) const;

private:
    BenchmarkMetadata metadata_;
    std::vector<BenchmarkFrame> frames_;
};
