#include "core/pipeline_cache.hpp"

#include "core/vulkan_context.hpp"
#include "util/log.hpp"
#include "util/vk_check.hpp"

#include <cstring>
#include <fstream>

namespace {

constexpr uint32_t kPipelineCacheMagic = 0x43525650; // "VRPC"
constexpr uint32_t kPipelineCacheVersion = 1;

// Fixed layout with an explicit reserved field so 64-bit fields stay naturally aligned and
// the header is identical across compilers (no implicit padding differences).
struct PipelineCacheHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t vendorId;
    uint32_t deviceId;
    uint32_t driverVersion;
    uint32_t reserved;
    uint8_t pipelineCacheUuid[VK_UUID_SIZE];
    uint64_t dataSize;
    uint64_t dataHash;
};
static_assert(sizeof(PipelineCacheHeader) == 56, "PipelineCacheHeader must have a stable layout");

uint64_t hashFnv1a64(const uint8_t* data, size_t size) {
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

} // namespace

std::string unwrapPipelineCacheBlob(
        const std::vector<uint8_t>& blob, const PipelineCacheIdentity& identity, std::vector<uint8_t>& outData) {
    outData.clear();
    if (blob.size() < sizeof(PipelineCacheHeader)) {
        return "file is shorter than the cache header";
    }
    PipelineCacheHeader header{};
    std::memcpy(&header, blob.data(), sizeof(header));
    if (header.magic != kPipelineCacheMagic || header.version != kPipelineCacheVersion) {
        return "unrecognized header magic or format version";
    }
    if (header.vendorId != identity.vendorId || header.deviceId != identity.deviceId ||
            header.driverVersion != identity.driverVersion ||
            std::memcmp(header.pipelineCacheUuid, identity.pipelineCacheUuid.data(), VK_UUID_SIZE) != 0) {
        return "cache was written for a different GPU or driver version";
    }
    if (header.dataSize != blob.size() - sizeof(PipelineCacheHeader)) {
        return "payload size does not match the header";
    }
    const uint8_t* payload = blob.data() + sizeof(PipelineCacheHeader);
    if (hashFnv1a64(payload, static_cast<size_t>(header.dataSize)) != header.dataHash) {
        return "payload checksum mismatch";
    }
    outData.assign(payload, payload + header.dataSize);
    return {};
}

std::vector<uint8_t> wrapPipelineCacheBlob(const PipelineCacheIdentity& identity, const std::vector<uint8_t>& data) {
    PipelineCacheHeader header{};
    header.magic = kPipelineCacheMagic;
    header.version = kPipelineCacheVersion;
    header.vendorId = identity.vendorId;
    header.deviceId = identity.deviceId;
    header.driverVersion = identity.driverVersion;
    std::memcpy(header.pipelineCacheUuid, identity.pipelineCacheUuid.data(), VK_UUID_SIZE);
    header.dataSize = data.size();
    header.dataHash = hashFnv1a64(data.data(), data.size());

    std::vector<uint8_t> blob(sizeof(header) + data.size());
    std::memcpy(blob.data(), &header, sizeof(header));
    if (!data.empty()) {
        std::memcpy(blob.data() + sizeof(header), data.data(), data.size());
    }
    return blob;
}

PipelineCache::~PipelineCache() {
    shutdown();
}

void PipelineCache::init(VulkanContext& context, const std::filesystem::path& diskPath) {
    shutdown();
    device_ = context.device();
    diskPath_ = diskPath;
    if (diskPath_.empty()) {
        return;
    }

    const VkPhysicalDeviceProperties& properties = context.deviceProperties();
    identity_ = {};
    identity_.vendorId = properties.vendorID;
    identity_.deviceId = properties.deviceID;
    identity_.driverVersion = properties.driverVersion;
    std::memcpy(identity_.pipelineCacheUuid.data(), properties.pipelineCacheUUID, VK_UUID_SIZE);

    std::vector<uint8_t> initialData;
    std::error_code ec;
    if (std::filesystem::exists(diskPath_, ec)) {
        std::ifstream file(diskPath_, std::ios::binary | std::ios::ate);
        if (!file) {
            util::warn("Pipeline cache '{}' ignored: failed to open file", diskPath_.string());
        } else {
            const std::streamsize size = file.tellg();
            if (size > 0) {
                std::vector<uint8_t> blob(static_cast<size_t>(size));
                file.seekg(0, std::ios::beg);
                if (!file.read(reinterpret_cast<char*>(blob.data()), size)) {
                    util::warn("Pipeline cache '{}' ignored: failed to read file", diskPath_.string());
                } else {
                    const std::string reason = unwrapPipelineCacheBlob(blob, identity_, initialData);
                    if (!reason.empty()) {
                        util::warn("Pipeline cache '{}' ignored: {}", diskPath_.string(), reason);
                    }
                }
            }
        }
    }

    VkPipelineCacheCreateInfo createInfo{ VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
    createInfo.initialDataSize = initialData.size();
    createInfo.pInitialData = initialData.empty() ? nullptr : initialData.data();
    VK_CHECK(vkCreatePipelineCache(device_, &createInfo, nullptr, &cache_));

    if (!initialData.empty()) {
        util::info("Pipeline cache loaded: {} bytes from '{}'", initialData.size(), diskPath_.string());
    } else {
        util::info("Pipeline cache: '{}' (new)", diskPath_.string());
    }
}

void PipelineCache::shutdown() {
    if (cache_ == VK_NULL_HANDLE || device_ == VK_NULL_HANDLE) {
        cache_ = VK_NULL_HANDLE;
        device_ = VK_NULL_HANDLE;
        diskPath_.clear();
        identity_ = {};
        return;
    }

    if (!diskPath_.empty()) {
        VkDeviceSize size = 0;
        VkResult result = vkGetPipelineCacheData(device_, cache_, &size, nullptr);
        std::vector<uint8_t> data;
        if (result == VK_SUCCESS && size > 0) {
            for (int attempt = 0; attempt < 4; ++attempt) {
                data.resize(static_cast<size_t>(size));
                VkDeviceSize written = size;
                result = vkGetPipelineCacheData(device_, cache_, &written, data.data());
                if (result == VK_SUCCESS) {
                    data.resize(static_cast<size_t>(written));
                    break;
                }
                if (result != VK_INCOMPLETE) {
                    break;
                }
                size = written;
            }
        }
        if (result != VK_SUCCESS) {
            util::warn("Pipeline cache not saved: vkGetPipelineCacheData failed ({})", util::vkResultName(result));
        } else if (!data.empty()) {
            const std::vector<uint8_t> blob = wrapPipelineCacheBlob(identity_, data);
            std::error_code ec;
            if (diskPath_.has_parent_path()) {
                std::filesystem::create_directories(diskPath_.parent_path(), ec);
            }
            std::ofstream file(diskPath_, std::ios::binary | std::ios::trunc);
            if (!file ||
                    !file.write(
                            reinterpret_cast<const char*>(blob.data()), static_cast<std::streamsize>(blob.size()))) {
                util::warn("Pipeline cache not saved: failed to write '{}'", diskPath_.string());
            } else {
                util::info("Pipeline cache saved: {} bytes to '{}'", data.size(), diskPath_.string());
            }
        }
    }

    vkDestroyPipelineCache(device_, cache_, nullptr);
    cache_ = VK_NULL_HANDLE;
    device_ = VK_NULL_HANDLE;
    diskPath_.clear();
    identity_ = {};
}
