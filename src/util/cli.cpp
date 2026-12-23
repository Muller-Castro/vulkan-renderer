#include "util/cli.hpp"

#include <format>
#include <limits>
#include <string_view>

namespace {

bool parseUnsigned(std::string_view text, uint32_t& out) {
    if (text.empty()) {
        return false;
    }
    uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10 + static_cast<uint64_t>(c - '0');
        if (value > std::numeric_limits<uint32_t>::max()) {
            return false;
        }
    }
    out = static_cast<uint32_t>(value);
    return true;
}

bool parseInteger(std::string_view text, int& out) {
    if (text.empty()) {
        return false;
    }
    bool negative = false;
    size_t index = 0;
    if (text[0] == '-') {
        negative = true;
        index = 1;
    } else if (text[0] == '+') {
        index = 1;
    }
    uint32_t value = 0;
    if (!parseUnsigned(text.substr(index), value) || value > static_cast<uint32_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    out = negative ? -static_cast<int>(value) : static_cast<int>(value);
    return true;
}

bool isFlag(std::string_view arg) {
    return arg.size() > 1 && arg[0] == '-';
}

} // namespace

std::string cliUsage() {
    return R"(vulkan-renderer — C++20 / Vulkan 1.3 real-time renderer

Usage: vulkan-renderer [options]

Options:
  --headless                Render offscreen without a window/surface (lavapipe-friendly)
  --screenshot <path>       Write a PNG screenshot after rendering
  --frames <n>              Number of frames to render (default: 3 headless, 300 benchmark)
  --width <n>               Render width (default 1280)
  --height <n>              Render height (default 720)
  --benchmark               Run the benchmark mode (headless, fixed warmup + measured frames)
  --warmup <n>              Benchmark warmup frames (default 30)
  --csv <path>              Write benchmark per-frame CSV (implies no CSV when omitted)
  --renderdoc <path>        Capture the rendered frame via RenderDoc's in-app API (launch under RenderDoc)
  --pipeline-cache <path>   Persist the Vulkan pipeline cache to disk between runs
  --stats                   Print per-frame CPU/GPU timing and culling stats
  --vsync <on|off>          Toggle vsync (windowed mode; default on)
  --no-vsync                Alias for --vsync off
  --device <name|index>     Select a Vulkan physical device by name substring or index
  --scene <name>            Scene preset: demo (default) or wide
  --instances <n>           Override the scene's instance count (GPU culling benchmark)
  --validation              Enable Vulkan validation layers
  --no-gpu-cull             Use CPU frustum culling and regular draws instead of GPU culling
  --no-shadow-cull          Disable shadow-caster culling (shadow pass draws all instances)
  --no-depth-prepass        Skip the depth pre-pass
  --no-bloom                Skip the bloom pass
  --single-threaded         Record command buffers on one thread
  --help, -h                Show this help and exit
)";
}

bool tryParseArguments(int argc, const char* const* argv, CliOptions& options, std::string& error) {
    auto needValue = [&](int& index, std::string_view flag, std::string_view& value) -> bool {
        if (index + 1 >= argc) {
            error = std::format("Missing value for {}", flag);
            return false;
        }
        ++index;
        value = argv[index];
        return true;
    };

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--headless") {
            options.headless = true;
        } else if (arg == "--benchmark") {
            options.benchmark = true;
            options.headless = true;
        } else if (arg == "--validation") {
            options.validation = true;
        } else if (arg == "--stats") {
            options.stats = true;
        } else if (arg == "--no-vsync") {
            options.vsync = false;
        } else if (arg == "--no-gpu-cull") {
            options.gpuCull = false;
        } else if (arg == "--no-shadow-cull") {
            options.shadowCull = false;
        } else if (arg == "--no-depth-prepass") {
            options.depthPrepass = false;
        } else if (arg == "--no-bloom") {
            options.bloom = false;
        } else if (arg == "--single-threaded") {
            options.singleThreaded = true;
        } else if (arg == "--vsync") {
            std::string_view value;
            if (!needValue(i, arg, value)) {
                return false;
            }
            if (value == "on") {
                options.vsync = true;
            } else if (value == "off") {
                options.vsync = false;
            } else {
                error = "--vsync expects 'on' or 'off'";
                return false;
            }
        } else if (arg == "--width" || arg == "--height" || arg == "--frames" || arg == "--warmup") {
            std::string_view value;
            if (!needValue(i, arg, value)) {
                return false;
            }
            uint32_t parsed = 0;
            if (!parseUnsigned(value, parsed) || parsed == 0) {
                error = std::format("Invalid value '{}' for {} (expected a positive integer)", value, arg);
                return false;
            }
            if (arg == "--width") {
                options.width = parsed;
            } else if (arg == "--height") {
                options.height = parsed;
            } else if (arg == "--frames") {
                options.frames = parsed;
            } else {
                options.warmup = parsed;
            }
        } else if (arg == "--instances") {
            std::string_view value;
            if (!needValue(i, arg, value)) {
                return false;
            }
            int parsed = 0;
            if (!parseInteger(value, parsed) || parsed < 0) {
                error = std::format("Invalid value '{}' for {} (expected a non-negative integer)", value, arg);
                return false;
            }
            options.instances = parsed;
        } else if (arg == "--device" || arg == "--scene" || arg == "--screenshot" || arg == "--csv" ||
                arg == "--renderdoc" || arg == "--pipeline-cache") {
            std::string_view value;
            if (!needValue(i, arg, value)) {
                return false;
            }
            if (arg == "--device") {
                options.device = std::string(value);
            } else if (arg == "--scene") {
                if (value != "demo" && value != "wide") {
                    error = std::format("Invalid value '{}' for --scene (available: demo, wide)", value);
                    return false;
                }
                options.scene = std::string(value);
            } else if (arg == "--screenshot") {
                options.screenshot = std::string(value);
            } else if (arg == "--csv") {
                options.csv = std::string(value);
            } else if (arg == "--renderdoc") {
                options.renderdoc = std::string(value);
            } else {
                options.pipelineCache = std::string(value);
            }
        } else if (isFlag(arg)) {
            error = std::format("Unknown option '{}'", arg);
            return false;
        } else {
            error = std::format("Unexpected positional argument '{}'", arg);
            return false;
        }
    }
    return true;
}
