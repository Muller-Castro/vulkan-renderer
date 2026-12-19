#pragma once

#include <cstdlib>
#include <format>
#include <string_view>
#include <utility>

namespace util {

enum class LogLevel { Info, Warn, Error };

void logMessage(LogLevel level, std::string_view message);

template <typename... Args> void info(std::format_string<Args...> fmt, Args&&... args) {
    logMessage(LogLevel::Info, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args> void warn(std::format_string<Args...> fmt, Args&&... args) {
    logMessage(LogLevel::Warn, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args> void error(std::format_string<Args...> fmt, Args&&... args) {
    logMessage(LogLevel::Error, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args> [[noreturn]] void fatal(std::format_string<Args...> fmt, Args&&... args) {
    logMessage(LogLevel::Error, std::format(fmt, std::forward<Args>(args)...));
    std::abort();
}

} // namespace util
