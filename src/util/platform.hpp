#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

namespace util {

// Directory containing the running executable, or the current directory if unavailable.
std::filesystem::path executableDir();

// Resolves a data file (shader, asset) relative to an explicit data root, the executable
// directory, or the source tree (in that order). Fatal if the file cannot be found.
std::filesystem::path resolveDataPath(std::string_view relativePath);

std::vector<uint8_t> readBinaryFile(const std::filesystem::path& path);

// Writes tightly packed RGBA8 pixels as a PNG file (creating parent directories).
void writePng(const std::filesystem::path& path, uint32_t width, uint32_t height, const uint8_t* rgba);

} // namespace util
