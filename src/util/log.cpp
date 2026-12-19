#include "util/log.hpp"

#include <cstdio>
#include <mutex>

namespace util {

namespace {
std::mutex gLogMutex;
}

void logMessage(LogLevel level, std::string_view message) {
    const char* prefix = "[info] ";
    switch (level) {
        case LogLevel::Info:
            prefix = "[info]  ";
            break;
        case LogLevel::Warn:
            prefix = "[warn]  ";
            break;
        case LogLevel::Error:
            prefix = "[error] ";
            break;
    }
    std::lock_guard<std::mutex> lock(gLogMutex);
    std::fprintf(level == LogLevel::Error ? stderr : stdout, "%s%.*s\n", prefix, static_cast<int>(message.size()),
            message.data());
    std::fflush(level == LogLevel::Error ? stderr : stdout);
}

} // namespace util
