#pragma once

#include <cstdint>
#include <string>
#include <string_view>

struct CliOptions {
    bool headless = false;
    bool benchmark = false;
    bool validation = false;
    bool stats = false;
    bool vsync = true;
    bool gpuCull = true;
    bool shadowCull = true;
    bool depthPrepass = true;
    bool bloom = true;
    bool singleThreaded = false;
    uint32_t width = 1280;
    uint32_t height = 720;
    uint32_t frames = 0;
    uint32_t warmup = 30;
    int instances = -1;
    std::string device;
    std::string scene = "demo";
    std::string screenshot;
    std::string csv;
    std::string renderdoc;
    std::string pipelineCache;
};

std::string cliUsage();

// Returns false and fills `error` on invalid arguments. Never exits or prints.
bool tryParseArguments(int argc, const char* const* argv, CliOptions& options, std::string& error);
