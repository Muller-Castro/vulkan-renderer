#include "test_framework.hpp"

#include "util/cli.hpp"

#include <initializer_list>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

TEST_CASE(cli_parses_flags_and_values) {
    const char* argv[] = { "vulkan-renderer", "--headless", "--benchmark", "--frames", "10", "--warmup", "5", "--width",
        "320", "--height", "240", "--vsync", "off", "--instances", "500", "--device", "llvmpipe", "--scene", "demo",
        "--screenshot", "out.png", "--csv", "frames.csv", "--renderdoc", "out/captures/demo", "--pipeline-cache",
        "out/pipeline.cache", "--validation", "--stats", "--no-gpu-cull", "--no-shadow-cull", "--no-depth-prepass",
        "--no-bloom", "--single-threaded" };
    CliOptions options;
    std::string error;
    CHECK(tryParseArguments(static_cast<int>(std::size(argv)), argv, options, error));
    CHECK(error.empty());
    CHECK(options.headless);
    CHECK(options.benchmark);
    CHECK(options.frames == 10);
    CHECK(options.warmup == 5);
    CHECK(options.width == 320);
    CHECK(options.height == 240);
    CHECK(!options.vsync);
    CHECK(options.instances == 500);
    CHECK(options.device == "llvmpipe");
    CHECK(options.scene == "demo");
    CHECK(options.screenshot == "out.png");
    CHECK(options.csv == "frames.csv");
    CHECK(options.renderdoc == "out/captures/demo");
    CHECK(options.pipelineCache == "out/pipeline.cache");
    CHECK(options.validation);
    CHECK(options.stats);
    CHECK(!options.gpuCull);
    CHECK(!options.shadowCull);
    CHECK(!options.depthPrepass);
    CHECK(!options.bloom);
    CHECK(options.singleThreaded);
}

TEST_CASE(cli_rejects_invalid_arguments) {
    auto parse = [](std::initializer_list<const char*> args, CliOptions& options) {
        std::vector<const char*> argv(args);
        std::string error;
        const bool ok = tryParseArguments(static_cast<int>(argv.size()), argv.data(), options, error);
        return std::pair{ ok, error };
    };

    CliOptions options;
    auto result = parse({ "vulkan-renderer", "--bogus" }, options);
    CHECK(!result.first);
    CHECK(!result.second.empty());

    result = parse({ "vulkan-renderer", "--width", "0" }, options);
    CHECK(!result.first);

    result = parse({ "vulkan-renderer", "--width", "abc" }, options);
    CHECK(!result.first);

    result = parse({ "vulkan-renderer", "--width" }, options);
    CHECK(!result.first);

    result = parse({ "vulkan-renderer", "--vsync", "maybe" }, options);
    CHECK(!result.first);

    result = parse({ "vulkan-renderer", "--scene", "bogus" }, options);
    CHECK(!result.first);

    result = parse({ "vulkan-renderer", "--scene", "wide" }, options);
    CHECK(result.first);
    CHECK(options.scene == "wide");

    result = parse({ "vulkan-renderer", "positional" }, options);
    CHECK(!result.first);
}
