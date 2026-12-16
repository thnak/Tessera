// SPDX-License-Identifier: MIT
//
// The Vulkan backend must enforce the same readback and upload preconditions the other backends do.
// Two out-of-bounds paths hid behind missing checks (issues #1492 and #1493):
//
//  - #1492: `copy_target_to_buffer` recorded `vkCmdCopyImageToBuffer` for any buffer, so a buffer
//    that was not a Readback buffer or was smaller than the image let the GPU write past it. Vulkan
//    does not enable robust buffer access, so this is a device-side out-of-bounds write, not a
//    validation-layer inconvenience.
//  - #1493: `create_texture` sized its staging buffer from `desc.row_pitch` verbatim. A pitch
//    smaller than one image row shrank the staging buffer while `bufferRowLength` said the rows
//    were tightly packed, so the upload read past the end of the staging buffer.
//
// Every case is a refusal the backend must make; the refusal throws `std::invalid_argument`,
// matching d3d12_command_list_copy.cpp and checked_region_pitch. The valid calls are exercised too,
// so the checks do not over-reject. Skips cleanly without a Vulkan device.

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <stdexcept>

namespace {

namespace rhi = tessera::rendering::rhi;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "vulkan_seam_validation: " << message << "\n";
    }
    return condition;
}

template<typename Exception, typename Callable> bool throws_as(Callable&& call) {
    try {
        call();
    } catch (const Exception&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

// Renders (clears) `target` once, so a later readback finds rendered content rather than an
// UNDEFINED image.
void clear_target(rhi::Device& device, rhi::RenderTarget& target) {
    rhi::RenderTargetDesc desc;
    desc.extent = target.extent();
    auto commands = device.create_command_list();
    commands->begin_render_pass(target, desc);
    commands->end_render_pass();
    commands->submit();
}

// #1492: copy_target_to_buffer refuses a non-Readback buffer and a buffer smaller than the target.
bool check_readback_validation(rhi::Device& device) {
    constexpr rhi::Extent2D kExtent{8, 8};
    constexpr std::size_t kBytes = static_cast<std::size_t>(kExtent.width) * kExtent.height * 4U;
    auto target = device.create_render_target(rhi::RenderTargetDesc{kExtent});
    clear_target(device, *target);

    bool ok = true;
    {
        auto vertex_buffer = device.create_buffer({kBytes, rhi::BufferUsage::Vertex});
        auto commands = device.create_command_list();
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { commands->copy_target_to_buffer(*target, *vertex_buffer); }),
                    "a non-Readback buffer is refused") &&
             ok;
    }
    {
        auto small = device.create_buffer({kBytes - 4U, rhi::BufferUsage::Readback});
        auto commands = device.create_command_list();
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { commands->copy_target_to_buffer(*target, *small); }),
                    "a Readback buffer smaller than the target is refused") &&
             ok;
    }
    // The valid form still records and completes, so the size check does not over-reject.
    auto exact = device.create_buffer({kBytes, rhi::BufferUsage::Readback});
    auto commands = device.create_command_list();
    bool copied = false;
    try {
        commands->copy_target_to_buffer(*target, *exact);
        commands->submit();
        copied = true;
    } catch (const std::exception& error) {
        tessera::testing::err() << "  exact-size copy threw: " << error.what() << "\n";
    }
    ok = expect(copied, "an exact-size Readback buffer is accepted") && ok;
    if (copied) {
        std::array<std::uint8_t, kBytes> pixels{};
        exact->read(pixels.data(), pixels.size());
        // The default clear leaves alpha opaque after the clear; a non-zero alpha proves the
        // readback actually wrote the target's pixels.
        ok = expect(pixels[3] == 0xFFU, "the readback receives the cleared target's pixels") && ok;
    }
    return ok;
}

// #1493: create_texture refuses a row pitch shorter than one image row, and accepts a tight or
// sufficiently wide pitch.
bool check_texture_pitch_validation(rhi::Device& device) {
    constexpr std::uint32_t kWidth = 4;
    constexpr std::uint32_t kHeight = 2;
    constexpr std::size_t kRowBytes = static_cast<std::size_t>(kWidth) * 4U;
    const std::array<std::uint8_t, kRowBytes * kHeight> pixels{};

    bool ok = true;
    {
        // One texel's worth of pitch instead of a full row: the staging buffer would be short on
        // every row.
        rhi::TextureDesc desc;
        desc.extent = {kWidth, kHeight};
        desc.pixels = pixels.data();
        desc.row_pitch = 4;
        ok = expect(throws_as<std::invalid_argument>([&] { (void)device.create_texture(desc); }),
                    "a row pitch shorter than one row is refused") &&
             ok;
    }
    {
        rhi::TextureDesc desc;
        desc.extent = {kWidth, kHeight};
        desc.pixels = pixels.data();
        desc.row_pitch = kRowBytes - 1U;
        ok = expect(throws_as<std::invalid_argument>([&] { (void)device.create_texture(desc); }),
                    "a row pitch one byte short is refused") &&
             ok;
    }
    {
        // A tight upload (row_pitch == 0) is the default and must keep working.
        rhi::TextureDesc desc;
        desc.extent = {kWidth, kHeight};
        desc.pixels = pixels.data();
        const auto tight = device.create_texture(desc);
        ok = expect(tight != nullptr && tight->extent().width == kWidth,
                    "a tightly packed upload is accepted") &&
             ok;
    }
    {
        // An explicitly tight pitch and a wider-than-needed pitch are both valid.
        rhi::TextureDesc desc;
        desc.extent = {kWidth, kHeight};
        desc.pixels = pixels.data();
        desc.row_pitch = kRowBytes;
        const auto exact = device.create_texture(desc);
        ok = expect(exact != nullptr, "an exactly one-row pitch is accepted") && ok;

        // The source must hold row_pitch * height bytes: the staging copy reads that many, and
        // `pixels` above is only a tight image (MSVC ASan flagged the 8-byte over-read).
        const std::array<std::uint8_t, (kRowBytes + 4U) * kHeight> padded_pixels{};
        desc.pixels = padded_pixels.data();
        desc.row_pitch = kRowBytes + 4U;
        const auto wider = device.create_texture(desc);
        ok = expect(wider != nullptr, "a pitch wider than one row is accepted") && ok;
    }
    return ok;
}

} // namespace

int main() {
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::Vulkan;
    desc.validation = true;

    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "vulkan_seam_validation: skipped (Vulkan device unavailable: "
                                << error.what() << ")\n";
        return 0;
    }

    bool ok = check_readback_validation(*device);
    ok = check_texture_pitch_validation(*device) && ok;
    device->wait_idle();
    device.reset();
    if (!ok) {
        tessera::testing::err() << "vulkan_seam_validation: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "vulkan_seam_validation: all checks passed\n";
    return 0;
}
