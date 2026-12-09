// SPDX-License-Identifier: MIT
//
// RHI compute conformance on the native Metal backend (issue #946): the same three kernels as the
// Vulkan and WebGPU runs (an indirect-dispatch writer, an atomic histogram and a shared-memory
// prefix sum) with the same exact expected output, from the MSL twin in
// src/rendering/backend/metal/shaders/compute_conformance.metal. Skips without a Metal device or
// without the embedded MSL table (TESSERA_SHADER_CROSS=OFF); a skip is not a pass.

#include "compute_conformance_common.hpp"
#include "tessera/rendering/metal/metal_device.hpp"
#include "tessera/rendering/metal/metal_shader_registry.hpp"
#include "tessera/testing/err_stream.hpp"

#include <exception>
#include <memory>

namespace {

using namespace tessera::rendering::rhi;
using namespace tessera::tests::compute_conformance;
namespace metal = tessera::rendering::metal;

ComputePipelineDesc conformance_desc() {
    ComputePipelineDesc desc;
    desc.shader_id = metal::kComputeConformanceShaderId;
    desc.storage_buffer_count = 2;
    desc.push_constant_size = sizeof(Push);
    return desc;
}

} // namespace

int main() {
    if (!metal::has_msl_shaders()) {
        tessera::testing::out()
            << "compute_conformance_metal: skipped (no MSL table: TESSERA_SHADER_CROSS=OFF)\n";
        return 0;
    }
    DeviceDesc desc;
    desc.backend = Backend::Metal;
    std::unique_ptr<Device> device;
    try {
        device = metal::create_metal_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "compute_conformance_metal: skipped (no Metal device: "
                                << error.what() << ")\n";
        return 0;
    }
    if (!expect(device->supports_compute(), "the Metal device reports compute")) {
        return 1;
    }
    try {
        if (!check_device(*device, conformance_desc())) {
            return 2;
        }
    } catch (const std::exception& error) {
        tessera::testing::err() << "compute_conformance_metal: unexpected exception: "
                                << error.what() << "\n";
        return 3;
    }
    tessera::testing::out() << "compute_conformance_metal: ok\n";
    return 0;
}
