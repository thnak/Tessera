// SPDX-License-Identifier: MIT
//
// Shared helpers of the Direct3D 11 backend tests (ADR-150): the failure counter, `expect`,
// `throws`, device opening and target readback. Header-only so each test file stays one executable.

#pragma once

#include "tessera/rendering/d3d11/d3d11_device.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace d3d11_test {

using namespace tessera::rendering;

inline int failures = 0;

inline void expect(bool condition, const std::string& what) {
    if (!condition) {
        tessera::testing::err() << "d3d11_backend: FAIL " << what << "\n";
        ++failures;
    }
}

template<class Exception, class Fn> bool throws(Fn&& fn) {
    try {
        fn();
    } catch (const Exception&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

inline std::vector<std::uint8_t> read_target(rhi::Device& device, rhi::RenderTarget& target) {
    const rhi::Extent2D extent = target.extent();
    const std::size_t bytes = static_cast<std::size_t>(extent.width) * extent.height *
                              rhi::texture_format_bytes(target.format());
    auto buffer = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto list = device.create_command_list();
    list->copy_target_to_buffer(target, *buffer);
    list->submit();
    std::vector<std::uint8_t> image(bytes);
    buffer->read(image.data(), bytes);
    return image;
}

// Opens the device, or prints the skip line and returns null (the test then exits 0).
inline std::unique_ptr<rhi::Device> open_device_or_skip() {
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::D3D11;
    desc.validation = true;
    try {
        return d3d11::create_d3d11_device(desc);
    } catch (const std::exception& error) {
        std::cout << "d3d11_backend: skipped (" << error.what() << ")\n";
        return nullptr;
    }
}

} // namespace d3d11_test
