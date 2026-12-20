// SPDX-License-Identifier: MIT
//
// RHI 1.30 pipeline cache blob on the null backend (ADR-144, issue #1860): identity, round trip,
// corrupt and mismatched blob drops, and no cache data before any pipeline exists.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "pipeline_cache: " << message << "\n";
        ++failures;
    }
    return condition;
}

} // namespace

int main() {
    using tessera::rendering::null::create_null_device;
    using tessera::rendering::null::null_device_control;
    using tessera::rendering::null::NullDeviceControl;
    using tessera::rendering::rhi::Backend;
    using tessera::rendering::rhi::DeviceDesc;
    using tessera::rendering::rhi::DeviceIdentity;
    using tessera::rendering::rhi::kRhiVersion;
    using tessera::rendering::rhi::PipelineDesc;

    std::unique_ptr<tessera::rendering::rhi::Device> first = create_null_device(DeviceDesc{});
    std::unique_ptr<tessera::rendering::rhi::Device> second = create_null_device(DeviceDesc{});
    NullDeviceControl* first_control = null_device_control(*first);
    NullDeviceControl* second_control = null_device_control(*second);
    expect(first_control != nullptr && second_control != nullptr, "null controls exist");

    const DeviceIdentity identity = first->device_identity();
    expect(identity.backend == Backend::Null && identity.rhi_version == kRhiVersion,
           "the null device reports its backend and RHI version");
    expect(identity == second->device_identity(), "two null devices share the default identity");

    // Fresh null device: no pipeline created, so no cache blob.
    expect(first->pipeline_cache_data().empty(), "no cache data before any pipeline");
    expect(first_control->pipeline_cache_serializations() == 0,
           "an empty cache is not counted as a serialization");
    expect(!first->load_pipeline_cache({}), "an empty blob is refused");
    expect(first_control->pipeline_cache_rejections() == 1,
           "the null backend records the rejected empty blob");

    // Creating a pipeline produces a blob; a matching device accepts it and serializes it back.
    auto pipeline = first->create_pipeline(PipelineDesc{});
    expect(pipeline != nullptr, "null pipeline created");
    const std::vector<std::uint8_t> blob = first->pipeline_cache_data();
    expect(!blob.empty(), "cache data is non-empty after pipeline creation");
    expect(first_control->pipeline_cache_serializations() == 1,
           "the null backend records the returned blob");
    expect(first_control->pipeline_cache_loads() == 0,
           "a first device that created its own cache accepted no blob");

    expect(second->load_pipeline_cache(blob), "a matching identity accepts the blob");
    expect(second_control->pipeline_cache_loads() == 1,
           "the null backend records the accepted load (create-from-blob)");
    expect(second->pipeline_cache_data() == blob, "serialized blob round-trips");
    expect(second_control->pipeline_cache_serializations() == 1,
           "the loaded device records the returned blob");

    // A single flipped byte is corrupt (checksum mismatch) and dropped.
    std::vector<std::uint8_t> corrupt = blob;
    corrupt[corrupt.size() / 2] ^= 0x5AU;
    expect(!second->load_pipeline_cache(corrupt), "a corrupt blob is dropped");
    expect(second_control->pipeline_cache_loads() == 1, "a dropped blob is not counted as loaded");

    std::vector<std::uint8_t> truncated = blob;
    truncated.pop_back();
    expect(!second->load_pipeline_cache(truncated), "a truncated blob is dropped");

    // A different device identity rejects the same blob.
    DeviceIdentity other = identity;
    other.device_uuid[0] = 0xA5U;
    second_control->set_device_identity(other);
    expect(second->device_identity() == other, "the test control replaces the identity");
    expect(!second->load_pipeline_cache(blob), "a blob from another device is dropped");

    DeviceIdentity other_driver = identity;
    other_driver.driver_version += 1;
    second_control->set_device_identity(other_driver);
    expect(!second->load_pipeline_cache(blob), "a blob from another driver version is dropped");

    DeviceIdentity other_rhi = identity;
    other_rhi.rhi_version += 1;
    second_control->set_device_identity(other_rhi);
    expect(!second->load_pipeline_cache(blob), "a blob from another RHI version is dropped");
    expect(second_control->pipeline_cache_loads() == 1,
           "all rejected blobs left the accepted count unchanged");
    expect(second_control->pipeline_cache_rejections() == 5,
           "the null backend counted the corrupt, truncated and three mismatched drops");

    if (failures != 0) {
        tessera::testing::err() << "pipeline_cache: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "pipeline_cache: ok\n";
    return 0;
}
