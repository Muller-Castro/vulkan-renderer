#include "util/platform.hpp"

#include "util/log.hpp"

#include <stb_image_write.h>

#include <cstdlib>
#include <cstring>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace util {

namespace {

std::filesystem::path dataDirFromEnvironment() {
#ifdef _WIN32
    constexpr const wchar_t* kVariable = L"VR_DATA_DIR";
    const DWORD required = GetEnvironmentVariableW(kVariable, nullptr, 0);
    if (required == 0) {
        return {};
    }
    std::wstring value(required, L'\0');
    const DWORD written = GetEnvironmentVariableW(kVariable, value.data(), required);
    if (written == 0 || written >= required) {
        return {};
    }
    value.resize(written);
    return std::filesystem::path(value);
#else
    const char* value = std::getenv("VR_DATA_DIR");
    if (value == nullptr || value[0] == '\0') {
        return {};
    }
    return std::filesystem::path(value);
#endif
}

} // namespace

std::filesystem::path executableDir() {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length > 0 && length < buffer.size()) {
        return std::filesystem::path(buffer.data()).parent_path();
    }
#else
    std::error_code ec;
    const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec) {
        return exe.parent_path();
    }
#endif
    return std::filesystem::current_path();
}

std::filesystem::path resolveDataPath(std::string_view relativePath) {
    const std::filesystem::path relative(relativePath);
    std::vector<std::filesystem::path> candidates;

    const std::filesystem::path envDir = dataDirFromEnvironment();
    if (!envDir.empty()) {
        candidates.emplace_back(envDir / relative);
    }
    const std::filesystem::path exeDir = executableDir();
    candidates.push_back(exeDir / relative);
    candidates.push_back(exeDir.parent_path() / relative);
#ifdef VR_SOURCE_DIR
    candidates.emplace_back(std::filesystem::path(VR_SOURCE_DIR) / relative);
#endif
    candidates.push_back(std::filesystem::current_path() / relative);

    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec)) {
            return std::filesystem::weakly_canonical(candidate, ec);
        }
    }
    fatal("Could not resolve data file '{}' (set VR_DATA_DIR or run from the build/source tree)", relativePath);
}

std::vector<uint8_t> readBinaryFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        fatal("Failed to open '{}' for reading", path.string());
    }
    const std::streamsize size = file.tellg();
    if (size <= 0) {
        fatal("File '{}' is empty or unreadable", path.string());
    }
    std::vector<uint8_t> data(static_cast<size_t>(size));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(data.data()), size)) {
        fatal("Failed to read '{}'", path.string());
    }
    return data;
}

void writePng(const std::filesystem::path& path, uint32_t width, uint32_t height, const uint8_t* rgba) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    const int result = stbi_write_png(path.string().c_str(), static_cast<int>(width), static_cast<int>(height), 4, rgba,
            static_cast<int>(width * 4));
    if (result == 0) {
        fatal("Failed to write PNG '{}'", path.string());
    }
    info("Wrote screenshot {} ({}x{})", path.string(), width, height);
}

} // namespace util
