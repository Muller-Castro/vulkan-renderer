#include "test_framework.hpp"

#include "core/pipeline_cache.hpp"

#include <vector>

namespace {

PipelineCacheIdentity testIdentity() {
    PipelineCacheIdentity identity{};
    identity.vendorId = 0x10DE;
    identity.deviceId = 0x2484;
    identity.driverVersion = 620340128;
    for (size_t i = 0; i < identity.pipelineCacheUuid.size(); ++i) {
        identity.pipelineCacheUuid[i] = static_cast<uint8_t>(i * 3 + 1);
    }
    return identity;
}

} // namespace

TEST_CASE(pipeline_cache_blob_roundtrip) {
    const PipelineCacheIdentity identity = testIdentity();
    const std::vector<uint8_t> payload = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    const std::vector<uint8_t> blob = wrapPipelineCacheBlob(identity, payload);
    std::vector<uint8_t> unpacked;
    const std::string reason = unwrapPipelineCacheBlob(blob, identity, unpacked);
    CHECK(reason.empty());
    CHECK(unpacked == payload);
}

TEST_CASE(pipeline_cache_blob_rejects_corruption) {
    const PipelineCacheIdentity identity = testIdentity();
    const std::vector<uint8_t> blob = wrapPipelineCacheBlob(identity, { 4, 4, 4, 4 });

    std::vector<uint8_t> wrongMagic = blob;
    wrongMagic[0] ^= 0xFF;
    std::vector<uint8_t> unpacked;
    CHECK(!unwrapPipelineCacheBlob(wrongMagic, identity, unpacked).empty());
    CHECK(unpacked.empty());

    std::vector<uint8_t> truncated = blob;
    truncated.resize(truncated.size() - 2);
    CHECK(!unwrapPipelineCacheBlob(truncated, identity, unpacked).empty());

    std::vector<uint8_t> corrupted = blob;
    corrupted.back() ^= 0xFF;
    CHECK(!unwrapPipelineCacheBlob(corrupted, identity, unpacked).empty());

    std::vector<uint8_t> tooShort = { 1, 2, 3 };
    CHECK(!unwrapPipelineCacheBlob(tooShort, identity, unpacked).empty());
}

TEST_CASE(pipeline_cache_blob_rejects_other_device) {
    const PipelineCacheIdentity identity = testIdentity();
    const std::vector<uint8_t> blob = wrapPipelineCacheBlob(identity, { 8, 8, 8, 8 });

    PipelineCacheIdentity otherDevice = identity;
    otherDevice.deviceId += 1;
    std::vector<uint8_t> unpacked;
    CHECK(!unwrapPipelineCacheBlob(blob, otherDevice, unpacked).empty());

    PipelineCacheIdentity otherDriver = identity;
    otherDriver.driverVersion += 1;
    CHECK(!unwrapPipelineCacheBlob(blob, otherDriver, unpacked).empty());

    PipelineCacheIdentity otherUuid = identity;
    otherUuid.pipelineCacheUuid[0] ^= 0xFF;
    CHECK(!unwrapPipelineCacheBlob(blob, otherUuid, unpacked).empty());
    CHECK(unpacked.empty());
}
