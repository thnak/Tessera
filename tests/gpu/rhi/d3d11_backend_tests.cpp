// SPDX-License-Identifier: MIT
//
// Slice 1 of the Direct3D 11 backend (ADR-150): the device, buffers and textures on the real
// adapter (WARP counts). A host without a feature level 11_0 device prints a skip line and exits 0.

#include "tessera/rendering/d3d11/d3d11_device.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/texture_region.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace tessera::rendering;

int failures = 0;

void expect(bool condition, const std::string& what) {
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

void test_buffer(rhi::Device& device) {
    auto buffer = device.create_buffer({64, rhi::BufferUsage::Staging});
    expect(buffer->size() == 64, "buffer reports its size");
    std::array<std::uint8_t, 16> in{};
    for (std::size_t i = 0; i < in.size(); ++i) {
        in[i] = static_cast<std::uint8_t>(i * 3 + 1);
    }
    buffer->write(in.data(), in.size(), 8);
    std::array<std::uint8_t, 16> out{};
    buffer->read(out.data(), out.size(), 8);
    expect(in == out, "buffer round-trips a ranged write");
    expect(throws<std::out_of_range>([&] { buffer->write(in.data(), 16, 56); }),
           "a write past the end throws out_of_range");
    expect(throws<std::out_of_range>([&] { buffer->read(out.data(), 1, 65); }),
           "a read past the end throws out_of_range");
    expect(
        throws<std::invalid_argument>([&] { device.create_buffer({0, rhi::BufferUsage::Vertex}); }),
        "a zero-size buffer is refused");
}

std::vector<std::uint8_t> gradient(std::uint32_t w, std::uint32_t h) {
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(w) * h * 4);
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            std::uint8_t* p = &pixels[(static_cast<std::size_t>(y) * w + x) * 4];
            p[0] = static_cast<std::uint8_t>(x * 16);
            p[1] = static_cast<std::uint8_t>(y * 16);
            p[2] = static_cast<std::uint8_t>(x + y);
            p[3] = 255;
        }
    }
    return pixels;
}

void test_texture(rhi::Device& device) {
    constexpr std::uint32_t kW = 8;
    constexpr std::uint32_t kH = 8;
    const std::vector<std::uint8_t> pixels = gradient(kW, kH);

    rhi::TextureDesc desc;
    desc.extent = {kW, kH};
    desc.pixels = pixels.data();
    auto texture = device.create_texture(desc);
    expect(texture->extent().width == kW && texture->format() == rhi::TextureFormat::R8G8B8A8Unorm,
           "texture reports extent and format");
    expect(d3d11::debug_read_texture(device, *texture) == pixels,
           "initial pixels survive a GPU round trip");

    // write() replaces the whole image.
    std::vector<std::uint8_t> flipped(pixels.rbegin(), pixels.rend());
    texture->write(flipped.data(), flipped.size());
    expect(d3d11::debug_read_texture(device, *texture) == flipped, "write replaces the image");

    // write_region() with a padded source pitch touches only the region.
    const std::array<std::uint8_t, 16> patch{9, 9, 9, 9, 8, 8, 8, 8, 7, 7, 7, 7, 6, 6, 6, 6};
    std::vector<std::uint8_t> padded(2 * 12, 0xAA); // 2 texels per row, 12-byte pitch
    for (std::size_t row = 0; row < 2; ++row) {
        for (std::size_t i = 0; i < 8; ++i) {
            padded[row * 12 + i] = patch[row * 8 + i];
        }
    }
    texture->write_region({3, 2, 2, 2}, padded.data(), 12);
    std::vector<std::uint8_t> expected = flipped;
    for (std::size_t row = 0; row < 2; ++row) {
        for (std::size_t i = 0; i < 8; ++i) {
            expected[((2 + row) * kW + 3) * 4 + i] = patch[row * 8 + i];
        }
    }
    expect(d3d11::debug_read_texture(device, *texture) == expected,
           "write_region updates only its rectangle");
    texture->write_region({0, 0, 0, 0}, nullptr, 0); // empty region: valid no-op
    expect(
        throws<std::out_of_range>([&] { texture->write_region({7, 7, 2, 2}, padded.data(), 0); }),
        "a region outside the texture throws");
    expect(throws<std::invalid_argument>([&] { texture->write(pixels.data(), 3); }),
           "a short write throws");

    // R8: one byte per texel.
    rhi::TextureDesc r8;
    r8.extent = {4, 4};
    r8.format = rhi::TextureFormat::R8Unorm;
    auto mask = device.create_texture(r8);
    const std::vector<std::uint8_t> coverage(16, 0x7F);
    mask->write(coverage.data(), coverage.size());
    expect(d3d11::debug_read_texture(device, *mask) == coverage, "an R8 texture round-trips");

    rhi::TextureDesc bad = desc;
    bad.sample_count = 3;
    expect(throws<std::invalid_argument>([&] { device.create_texture(bad); }),
           "an unsupported sample count is refused");
}

void test_device(rhi::Device& device) {
    expect(device.backend() == rhi::Backend::D3D11, "backend tag");
    expect(device.capabilities().backend == rhi::Backend::D3D11, "capabilities backend tag");
    expect(device.status() == rhi::DeviceStatus::Ready, "a fresh device is ready");
    expect(!device.supports_compute() && !device.supports_storage_buffers(),
           "unimplemented features are reported as unsupported");
    expect(device.supports_sample_count(rhi::TextureFormat::R8G8B8A8Unorm, 1) &&
               !device.supports_sample_count(rhi::TextureFormat::R8G8B8A8Unorm, 4),
           "only single-sample is supported in slice 1");
    expect(device.device_identity().vendor_id != 0 || d3d11::d3d11_is_software(device),
           "a hardware device has a vendor id");
    expect(device.create_swapchain({}).error() == rhi::SwapchainError::NotSupported,
           "swapchains are a later slice");
    expect(throws<std::runtime_error>([&] { device.create_command_list(); }),
           "command lists are a later slice and say so");
    device.wait_idle();
}

} // namespace

int main() {
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::D3D11;
    desc.validation = true;
    std::unique_ptr<rhi::Device> device;
    try {
        device = d3d11::create_d3d11_device(desc);
    } catch (const std::exception& error) {
        std::cout << "d3d11_backend: skipped (" << error.what() << ")\n";
        return 0;
    }
    expect(throws<std::invalid_argument>([] {
               rhi::DeviceDesc wrong;
               wrong.backend = rhi::Backend::Vulkan;
               (void)d3d11::create_d3d11_device(wrong);
           }),
           "a non-D3D11 desc is refused");
    std::cout << "d3d11_backend: adapter is "
              << (d3d11::d3d11_is_software(*device) ? "WARP (software)" : "hardware") << "\n";
    test_device(*device);
    test_buffer(*device);
    test_texture(*device);
    if (failures != 0) {
        tessera::testing::err() << "d3d11_backend: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "d3d11_backend: ok\n";
    return 0;
}
