// SPDX-License-Identifier: MIT
//
// RHI 1.30 pipeline cache blob on a real Vulkan device (ADR-144, issue #1860): a blob serialized
// after creating a pipeline loads into a fresh device with the same identity, a corrupt blob is
// dropped, and the loaded cache still creates pipelines.

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <exception>
#include <memory>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "vulkan_pipeline_cache: " << message << "\n";
        ++failures;
    }
    return condition;
}

} // namespace

int main() {
    using tessera::rendering::rhi::Backend;
    using tessera::rendering::rhi::DeviceDesc;
    using tessera::rendering::vulkan::batched2d_pipeline_desc;
    using tessera::rendering::vulkan::create_vulkan_device;

    DeviceDesc desc;
    desc.backend = Backend::Vulkan;
    desc.validation = true;

    std::unique_ptr<tessera::rendering::rhi::Device> first;
    try {
        first = create_vulkan_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "vulkan_pipeline_cache: skipped (Vulkan device unavailable: "
                                << error.what() << ")\n";
        return 0;
    }

    const auto identity = first->device_identity();
    expect(identity.backend == Backend::Vulkan, "device identity names the Vulkan backend");
    expect(identity.rhi_version == tessera::rendering::rhi::kRhiVersion,
           "device identity carries the RHI version");

    try {
        auto pipeline = first->create_pipeline(batched2d_pipeline_desc());
        expect(pipeline != nullptr, "first device creates a pipeline");
    } catch (const std::exception& error) {
        tessera::testing::err() << "vulkan_pipeline_cache: pipeline creation failed: "
                                << error.what() << "\n";
        return 1;
    }
    const std::vector<std::uint8_t> blob = first->pipeline_cache_data();
    expect(!blob.empty(), "a pipeline cache blob is serialized after pipeline creation");

    std::unique_ptr<tessera::rendering::rhi::Device> second;
    try {
        second = create_vulkan_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::err() << "vulkan_pipeline_cache: second device failed: " << error.what()
                                << "\n";
        return 1;
    }
    expect(second->load_pipeline_cache(blob), "a same-identity device accepts the blob");
    try {
        auto pipeline = second->create_pipeline(batched2d_pipeline_desc());
        expect(pipeline != nullptr, "the loaded cache still creates pipelines");
    } catch (const std::exception& error) {
        tessera::testing::err() << "vulkan_pipeline_cache: pipeline creation with cache failed: "
                                << error.what() << "\n";
        return 1;
    }
    expect(!second->pipeline_cache_data().empty(), "the loaded device serializes a new blob");

    // A corrupt payload is dropped before it reaches the driver and leaves the device usable.
    std::vector<std::uint8_t> corrupt = blob;
    corrupt[corrupt.size() / 2] ^= 0x5AU;
    expect(!second->load_pipeline_cache(corrupt), "a corrupt blob is dropped");
    try {
        auto pipeline = second->create_pipeline(batched2d_pipeline_desc());
        expect(pipeline != nullptr, "pipeline creation still works after a corrupt blob");
    } catch (const std::exception& error) {
        tessera::testing::err() << "vulkan_pipeline_cache: post-corrupt creation failed: "
                                << error.what() << "\n";
        return 1;
    }

    if (failures != 0) {
        tessera::testing::err() << "vulkan_pipeline_cache: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "vulkan_pipeline_cache: ok\n";
    return 0;
}
