#include "profiling/benchmark.hpp"

#include "util/log.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <vector>

namespace {

double percentile(const std::vector<double>& sorted, double fraction) {
    if (sorted.empty()) {
        return 0.0;
    }
    if (sorted.size() == 1) {
        return sorted.front();
    }
    const double position = std::clamp(fraction, 0.0, 1.0) * static_cast<double>(sorted.size() - 1);
    const size_t lower = static_cast<size_t>(std::floor(position));
    const size_t upper = static_cast<size_t>(std::ceil(position));
    const double weight = position - static_cast<double>(lower);
    return sorted[lower] * (1.0 - weight) + sorted[upper] * weight;
}

struct Distribution {
    double minimum = 0.0;
    double maximum = 0.0;
    double average = 0.0;
    double p50 = 0.0;
    double p95 = 0.0;
    double p99 = 0.0;
};

Distribution summarize(std::vector<double> values) {
    Distribution result;
    if (values.empty()) {
        return result;
    }
    std::sort(values.begin(), values.end());
    double sum = 0.0;
    for (double value : values) {
        sum += value;
    }
    result.minimum = values.front();
    result.maximum = values.back();
    result.average = sum / static_cast<double>(values.size());
    result.p50 = percentile(values, 0.50);
    result.p95 = percentile(values, 0.95);
    result.p99 = percentile(values, 0.99);
    return result;
}

std::string formatDistribution(const Distribution& distribution, bool includeFps) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(3) << "avg " << distribution.average << " ms | p50 " << distribution.p50
           << " | p95 " << distribution.p95 << " | p99 " << distribution.p99 << " | min " << distribution.minimum
           << " | max " << distribution.maximum;
    if (includeFps && distribution.average > 0.0) {
        stream << " | " << std::setprecision(1) << (1000.0 / distribution.average) << " FPS";
    }
    return stream.str();
}

} // namespace

void BenchmarkRunner::finish(const std::string& csvPath) const {
    std::vector<double> gpuValues;
    std::vector<double> cpuValues;
    std::vector<double> visibleValues;
    std::vector<double> shadowVisibleValues;
    std::map<std::string, std::vector<double>> passValues;
    std::vector<std::string> passOrder;

    for (const BenchmarkFrame& frame : frames_) {
        gpuValues.push_back(frame.gpuTotalMs);
        cpuValues.push_back(frame.cpuMs);
        visibleValues.push_back(static_cast<double>(frame.visibleInstances));
        shadowVisibleValues.push_back(static_cast<double>(frame.shadowVisibleInstances));
        for (const auto& [name, milliseconds] : frame.passMilliseconds) {
            if (!passValues.contains(name)) {
                passOrder.push_back(name);
            }
            passValues[name].push_back(milliseconds);
        }
    }

    const Distribution gpu = summarize(gpuValues);
    const Distribution cpu = summarize(cpuValues);

    util::info("=== Benchmark summary ===");
    util::info("GPU: {} | Driver: {} {} | Vulkan {}", metadata_.deviceName, metadata_.driverName, metadata_.driverInfo,
            metadata_.apiVersion);
    util::info("Resolution: {}x{} | Scene: {} | Instances: {} | Point lights: {}", metadata_.width, metadata_.height,
            metadata_.scene, metadata_.instances, metadata_.pointLights);
    util::info("Settings: gpu-cull={} shadow-cull={} depth-prepass={} bloom={} recording={}",
            metadata_.gpuCull ? "on" : "off", metadata_.shadowCull ? "on" : "off",
            metadata_.depthPrepass ? "on" : "off", metadata_.bloom ? "on" : "off",
            metadata_.multiThreaded ? "multithreaded" : "single-threaded");
    util::info("Frames: {} measured ({} warmup)", frames_.size(), metadata_.warmupFrames);
    util::info("GPU frame: {}", formatDistribution(gpu, true));
    util::info("CPU frame:  {}", formatDistribution(cpu, false));
    if (!visibleValues.empty()) {
        double visibleSum = 0.0;
        double visibleMin = visibleValues.front();
        double visibleMax = visibleValues.front();
        for (double value : visibleValues) {
            visibleSum += value;
            visibleMin = std::min(visibleMin, value);
            visibleMax = std::max(visibleMax, value);
        }
        util::info("Visible instances: avg {:.1f} | min {:.0f} | max {:.0f} of {}", visibleSum / visibleValues.size(),
                visibleMin, visibleMax, metadata_.instances);
    }
    if (!shadowVisibleValues.empty()) {
        double shadowSum = 0.0;
        double shadowMin = shadowVisibleValues.front();
        double shadowMax = shadowVisibleValues.front();
        for (double value : shadowVisibleValues) {
            shadowSum += value;
            shadowMin = std::min(shadowMin, value);
            shadowMax = std::max(shadowMax, value);
        }
        util::info("Shadow casters: avg {:.1f} | min {:.0f} | max {:.0f} of {}", shadowSum / shadowVisibleValues.size(),
                shadowMin, shadowMax, metadata_.instances);
    }
    if (!passOrder.empty()) {
        util::info("Average GPU pass times:");
        for (const std::string& name : passOrder) {
            const Distribution pass = summarize(passValues[name]);
            util::info("  {:<18} {:7.3f} ms", name, pass.average);
        }
    }

    if (csvPath.empty()) {
        return;
    }
    std::ofstream csv(csvPath);
    if (!csv) {
        util::error("Failed to open CSV '{}' for writing", csvPath);
        return;
    }
    csv << "frame,cpu_ms,gpu_ms,visible_instances,shadow_casters,total_instances";
    for (const std::string& name : passOrder) {
        csv << "," << name << "_ms";
    }
    csv << "\n";
    csv << std::fixed << std::setprecision(4);
    for (size_t i = 0; i < frames_.size(); ++i) {
        const BenchmarkFrame& frame = frames_[i];
        csv << i << "," << frame.cpuMs << "," << frame.gpuTotalMs << "," << frame.visibleInstances << ","
            << frame.shadowVisibleInstances << "," << metadata_.instances;
        for (const std::string& name : passOrder) {
            double value = 0.0;
            for (const auto& [passName, milliseconds] : frame.passMilliseconds) {
                if (passName == name) {
                    value = milliseconds;
                    break;
                }
            }
            csv << "," << value;
        }
        csv << "\n";
    }
    util::info("Wrote benchmark CSV: {}", csvPath);
}
