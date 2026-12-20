// SPDX-License-Identifier: MIT
//
// Slices 1-2 of the Direct3D 11 backend (ADR-150): device, buffers, textures, render targets,
// clears, copies and readback on the real
// adapter (WARP counts). A host without a feature level 11_0 device prints a skip line and exits 0.

#include "d3d11_test_support.hpp"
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

using namespace d3d11_test;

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
    expect(!device.supports_compute() && device.supports_storage_buffers() &&
               device.supports_texture_mipmaps({}),
           "compute is unsupported; storage buffers and mips are supported");
    expect(device.supports_dual_source_blend() == !d3d11::d3d11_shader_ids().empty(),
           "dual-source blending follows the LCD program being built");
    expect(device.supports_sample_count(rhi::TextureFormat::R8G8B8A8Unorm, 1) &&
               device.supports_sample_count(rhi::TextureFormat::R8G8B8A8Unorm, 4) &&
               !device.supports_sample_count(rhi::TextureFormat::R8G8B8A8Unorm, 2),
           "1x and 4x are supported, 2x is not");
    expect(device.device_identity().vendor_id != 0 || d3d11::d3d11_is_software(device),
           "a hardware device has a vendor id");
    expect(device.create_swapchain({}).error() == rhi::SwapchainError::NotSupported,
           "swapchains are a later slice");
    device.wait_idle();
}

void pass(rhi::Device& device, rhi::RenderTarget& target, rhi::Color color, rhi::LoadOp load) {
    rhi::RenderTargetDesc desc;
    desc.extent = target.extent();
    desc.format = target.format();
    desc.sample_count = target.sample_count();
    desc.clear_color = color;
    desc.load_op = load;
    auto list = device.create_command_list();
    list->begin_render_pass(target, desc);
    list->end_render_pass();
    list->submit();
}

bool all_pixels(const std::vector<std::uint8_t>& image, std::array<std::uint8_t, 4> rgba) {
    for (std::size_t i = 0; i + 3 < image.size(); i += 4) {
        for (std::size_t c = 0; c < 4; ++c) {
            if (image[i + c] != rgba[c]) {
                return false;
            }
        }
    }
    return !image.empty();
}

void test_targets(rhi::Device& device) {
    rhi::RenderTargetDesc desc;
    desc.extent = {16, 8};
    auto target = device.create_render_target(desc);
    expect(target->extent().width == 16 && target->format() == rhi::TextureFormat::R8G8B8A8Unorm &&
               !target->presentable() && !target->has_depth(),
           "target reports extent, format, not presentable, no depth");

    pass(device, *target, {1, 0, 0, 1}, rhi::LoadOp::Clear);
    expect(all_pixels(read_target(device, *target), {255, 0, 0, 255}), "a clear fills the target");

    // Load keeps the previous content; a second clear replaces it.
    pass(device, *target, {0, 1, 0, 1}, rhi::LoadOp::Load);
    expect(all_pixels(read_target(device, *target), {255, 0, 0, 255}),
           "LoadOp::Load keeps content");
    pass(device, *target, {0, 0, 1, 1}, rhi::LoadOp::Clear);
    expect(all_pixels(read_target(device, *target), {0, 0, 255, 255}),
           "a second clear replaces it");

    // BGRA keeps the memory order of the format.
    rhi::RenderTargetDesc bgra;
    bgra.extent = {4, 4};
    bgra.format = rhi::TextureFormat::B8G8R8A8Unorm;
    auto bgra_target = device.create_render_target(bgra);
    pass(device, *bgra_target, {1, 0, 0, 1}, rhi::LoadOp::Clear);
    expect(all_pixels(read_target(device, *bgra_target), {0, 0, 255, 255}),
           "a BGRA target stores blue first");

    // copy_target_region moves only its rectangle.
    rhi::RenderTargetDesc copy_desc;
    copy_desc.extent = {16, 8};
    auto copy = device.create_render_target(copy_desc);
    pass(device, *copy, {0, 1, 0, 1}, rhi::LoadOp::Clear);
    auto list = device.create_command_list();
    list->copy_target_region(*target, {0, 0, 4, 2}, *copy, {8, 4});
    list->submit();
    const std::vector<std::uint8_t> image = read_target(device, *copy);
    const auto pixel = [&](std::uint32_t x, std::uint32_t y) {
        const std::size_t i = (static_cast<std::size_t>(y) * 16 + x) * 4;
        return std::array<std::uint8_t, 4>{image[i], image[i + 1], image[i + 2], image[i + 3]};
    };
    const std::array<std::uint8_t, 4> blue{0, 0, 255, 255};
    const std::array<std::uint8_t, 4> green{0, 255, 0, 255};
    expect(pixel(8, 4) == blue && pixel(11, 5) == blue, "the copied rectangle holds the source");
    expect(pixel(7, 4) == green && pixel(12, 4) == green && pixel(8, 6) == green,
           "pixels outside the rectangle are untouched");

    // Validation mirrors the null backend.
    expect(throws<std::invalid_argument>(
               [&] { list->copy_target_region(*target, {0, 0, 4, 2}, *target); }),
           "copying a target onto itself is refused");
    expect(throws<std::invalid_argument>(
               [&] { list->copy_target_region(*target, {14, 0, 4, 2}, *copy); }),
           "a source region outside the target is refused");
    expect(throws<std::invalid_argument>(
               [&] { list->copy_target_region(*target, {0, 0, 4, 2}, *bgra_target); }),
           "a format mismatch is refused");
    auto pass_list = device.create_command_list();
    rhi::RenderTargetDesc pass_desc;
    pass_desc.extent = target->extent();
    pass_list->begin_render_pass(*target, pass_desc);
    expect(throws<std::logic_error>([&] { pass_list->begin_render_pass(*target, pass_desc); }),
           "a nested render pass is refused");
    expect(throws<std::logic_error>([&] { pass_list->submit_async(); }),
           "submitting inside a pass is refused");
    pass_list->end_render_pass();
    expect(throws<std::logic_error>([&] { pass_list->draw(3, 0); }),
           "a draw without a pipeline and vertex buffer is refused");

    rhi::RenderTargetDesc bad = desc;
    bad.depth_attachment = true;
    expect(throws<std::runtime_error>([&] { device.create_render_target(bad); }),
           "a depth attachment is refused until the 3D slice");
    bad = desc;
    bad.sample_count = 3;
    expect(throws<std::invalid_argument>([&] { device.create_render_target(bad); }),
           "an unsupported sample count is refused");
}

void test_completion(rhi::Device& device) {
    auto list = device.create_command_list();
    expect(!list->is_complete(), "an unsubmitted list is not complete");
    list->submit_async();
    expect(list->wait(5000) && list->is_complete(), "an async submit completes");
}

void test_buffer_to_texture(rhi::Device& device) {
    auto source = device.create_buffer({512, rhi::BufferUsage::Staging});
    std::vector<std::uint8_t> bytes(512, 0);
    for (std::size_t row = 0; row < 2; ++row) {
        for (std::size_t i = 0; i < 8; ++i) {
            bytes[row * 256 + i] = static_cast<std::uint8_t>(10 + row * 8 + i);
        }
    }
    source->write(bytes.data(), bytes.size());
    rhi::TextureDesc desc;
    desc.extent = {4, 4};
    auto texture = device.create_texture(desc);
    const std::vector<std::uint8_t> zeros(4 * 4 * 4, 0);
    texture->write(zeros.data(), zeros.size());
    auto list = device.create_command_list();
    rhi::BufferTextureCopy copy;
    copy.region = {1, 1, 2, 2};
    list->copy_buffer_to_texture(*source, *texture, copy);
    list->submit();
    const std::vector<std::uint8_t> image = d3d11::debug_read_texture(device, *texture);
    bool ok = true;
    for (std::size_t row = 0; row < 2; ++row) {
        for (std::size_t i = 0; i < 8; ++i) {
            ok = ok && image[((1 + row) * 4 + 1) * 4 + i] == 10 + row * 8 + i;
        }
    }
    expect(ok && image[0] == 0 && image[(3 * 4 + 3) * 4] == 0,
           "copy_buffer_to_texture fills its region from the padded buffer rows");
    expect(throws<std::invalid_argument>([&] {
               rhi::BufferTextureCopy bad;
               bad.region = {0, 0, 2, 2};
               bad.buffer_row_pitch = 8;
               list->copy_buffer_to_texture(*source, *texture, bad);
           }),
           "a pitch that is not 256-aligned is refused");
}

void test_mips_and_multisample(rhi::Device& device) {
    // A mip chain is built from the uploaded base level and the texture is immutable afterwards.
    const std::vector<std::uint8_t> base = gradient(8, 8);
    rhi::TextureDesc mip;
    mip.extent = {8, 8};
    mip.pixels = base.data();
    mip.levels = 4;
    auto chain = device.create_texture(mip);
    expect(chain->levels() == 4 && chain->sample_count() == 1, "a mip chain reports its levels");
    expect(d3d11::debug_read_texture(device, *chain) == base, "level 0 keeps the uploaded pixels");
    expect(throws<std::invalid_argument>([&] { chain->write(base.data(), base.size()); }),
           "a mipmapped texture is immutable");
    mip.levels = 5;
    expect(throws<std::invalid_argument>([&] { device.create_texture(mip); }),
           "more levels than a full chain is refused");
    mip.levels = 2;
    mip.pixels = nullptr;
    expect(throws<std::invalid_argument>([&] { device.create_texture(mip); }),
           "a mip chain needs its base level");

    // A 4x texture is a render-target style resource: created, never written.
    rhi::TextureDesc ms;
    ms.extent = {16, 16};
    ms.sample_count = 4;
    auto multisample = device.create_texture(ms);
    expect(multisample->sample_count() == 4, "a 4x texture reports its sample count");
    expect(throws<std::invalid_argument>([&] { multisample->write(base.data(), 4); }),
           "a 4x texture cannot be written");
    ms.pixels = base.data();
    expect(throws<std::invalid_argument>([&] { device.create_texture(ms); }),
           "pixels cannot be uploaded to a 4x texture");

    // A 4x target resolves into the image readback and sampling see.
    rhi::RenderTargetDesc target_desc;
    target_desc.extent = {16, 16};
    target_desc.sample_count = 4;
    auto target = device.create_render_target(target_desc);
    expect(target->sample_count() == 4, "a 4x target reports its sample count");
    pass(device, *target, {0, 1, 0, 1}, rhi::LoadOp::Clear);
    expect(all_pixels(read_target(device, *target), {0, 255, 0, 255}),
           "a 4x clear resolves into the readable image");
}

void test_memory_statistics(rhi::Device& device) {
    const auto live = [&](rhi::MemoryCategory category) {
        return device.memory_statistics().categories[static_cast<std::size_t>(category)].live_bytes;
    };
    const std::uint64_t vertex_before = live(rhi::MemoryCategory::Vertex);
    const std::uint64_t target_before = live(rhi::MemoryCategory::RenderTarget);
    {
        auto buffer = device.create_buffer({4096, rhi::BufferUsage::Vertex});
        rhi::RenderTargetDesc desc;
        desc.extent = {16, 16};
        auto target = device.create_render_target(desc);
        expect(live(rhi::MemoryCategory::Vertex) == vertex_before + 4096,
               "a vertex buffer is charged to the Vertex category");
        expect(live(rhi::MemoryCategory::RenderTarget) == target_before + 16 * 16 * 4,
               "a render target is charged extent x texel");
    }
    expect(live(rhi::MemoryCategory::Vertex) == vertex_before &&
               live(rhi::MemoryCategory::RenderTarget) == target_before,
           "destroyed resources are released from the accounting");
    const rhi::DeviceMemoryStats stats = device.memory_statistics();
    expect(stats.categories[static_cast<std::size_t>(rhi::MemoryCategory::Vertex)].peak_bytes >=
               vertex_before + 4096,
           "the peak remembers the high-water mark");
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
    try {
        test_device(*device);
        test_buffer(*device);
        test_texture(*device);
        test_targets(*device);
        test_completion(*device);
        test_buffer_to_texture(*device);
        test_mips_and_multisample(*device);
        test_memory_statistics(*device);
    } catch (const std::exception& error) {
        tessera::testing::err() << "d3d11_backend: uncaught exception: " << error.what() << "\n";
        return 1;
    }
    if (failures != 0) {
        tessera::testing::err() << "d3d11_backend: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "d3d11_backend: ok\n";
    return 0;
}
