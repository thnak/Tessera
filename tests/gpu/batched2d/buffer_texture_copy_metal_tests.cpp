// SPDX-License-Identifier: MIT
//
// `CommandList::copy_buffer_to_texture` (RHI 1.17, ADR-072) on Metal, read back through the
// pipeline: bytes from a staging buffer and from a host-written storage buffer land in the right
// rectangle with the right bytes (the row pitch and buffer offset honoured, every texel outside
// untouched), a later copy wins over an earlier one, and misuse is refused before it reaches the
// driver. The Metal twin of buffer_texture_copy_tests.cpp (the compute-fed case lives with the
// compute conformance). The texture is drawn 1:1 with a Nearest filter, so it also proves the
// texture's own sampler state reaches the shader. Skips without a Metal device or MSL table.

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/metal/metal_device.hpp"
#include "tessera/rendering/metal/metal_shader_registry.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace gpu = tessera::rendering::gpu;

constexpr std::uint32_t kWidth = 32;
constexpr std::uint32_t kHeight = 24;

[[nodiscard]] bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "buffer_texture_copy_metal: " << message << "\n";
    }
    return condition;
}

template<typename Exception, typename F> [[nodiscard]] bool throws_as(F&& call) {
    try {
        call();
    } catch (const Exception&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

// Opaque noise: any wrong byte, offset or row shows.
[[nodiscard]] std::vector<std::uint8_t> noise(std::size_t pixels, std::uint32_t seed) {
    std::vector<std::uint8_t> bytes(pixels * 4U);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        seed = seed * 1664525U + 1013904223U;
        bytes[i] = (i % 4U == 3U) ? std::uint8_t{255} : static_cast<std::uint8_t>(seed >> 24);
    }
    return bytes;
}

// Draws `texture` 1:1 into a kWidth x kHeight target and returns the readback.
[[nodiscard]] std::vector<std::uint8_t> read_back(rhi::Device& device, rhi::Texture& texture) {
    rhi::RenderTargetDesc target_desc;
    target_desc.extent = {kWidth, kHeight};
    target_desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    target_desc.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
    auto target = device.create_render_target(target_desc);

    rhi::PipelineDesc pipeline_desc;
    pipeline_desc.shader_id = gpu::kBatched2dShaderId;
    pipeline_desc.vertex_layout.stride = gpu::kVertex2DStride;
    pipeline_desc.vertex_layout.attributes = gpu::kVertex2DAttributes;
    pipeline_desc.vertex_layout.attribute_count = gpu::kVertex2DAttributeCount;
    pipeline_desc.color_format = target_desc.format;
    // Exactly the batched2d block: Metal checks a push against the pipeline's size.
    pipeline_desc.push_constant_size = sizeof(gpu::Batched2DPushConstants);
    pipeline_desc.storage_buffer = true;
    pipeline_desc.blend = rhi::BlendMode::Alpha;
    auto pipeline = device.create_pipeline(pipeline_desc);

    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    auto white = device.create_texture(white_desc);

    gpu::Batched2DRenderer renderer(device, *pipeline, *white);
    auto commands = device.create_command_list();
    renderer.begin(*commands, *target, target_desc);
    renderer.push_texture({0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)},
                          texture, {0.0f, 0.0f, 1.0f, 1.0f}, rhi::rgba8(255, 255, 255));
    renderer.end();
    commands->submit();
    device.wait_idle();

    const std::size_t bytes = static_cast<std::size_t>(kWidth) * kHeight * 4U;
    auto readback = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto copy = device.create_command_list();
    copy->copy_target_to_buffer(*target, *readback);
    copy->submit();
    device.wait_idle();
    std::vector<std::uint8_t> pixels(bytes);
    readback->read(pixels.data(), pixels.size());
    return pixels;
}

[[nodiscard]] std::unique_ptr<rhi::Texture> make_texture(rhi::Device& device,
                                                         const std::vector<std::uint8_t>& pixels) {
    rhi::TextureDesc desc;
    desc.extent = {kWidth, kHeight};
    desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.pixels = pixels.data();
    desc.row_pitch = static_cast<std::size_t>(kWidth) * 4U;
    desc.filter = rhi::Filter::Nearest;
    auto texture = device.create_texture(desc);
    device.wait_idle();
    return texture;
}

// The rows of `region` out of the kWidth-wide image `from`, `pitch` bytes apart, after `offset`
// bytes of 0xEE filler: the buffer layout the copy reads. The filler and the row padding are
// distinctive so a copy that reads the wrong bytes shows.
[[nodiscard]] std::vector<std::uint8_t> pack(const std::vector<std::uint8_t>& from,
                                             const rhi::TextureRegion& region, std::size_t offset,
                                             std::size_t pitch) {
    std::vector<std::uint8_t> bytes(offset + pitch * region.height, 0xEE);
    for (std::uint32_t row = 0; row < region.height; ++row) {
        std::memcpy(bytes.data() + offset + static_cast<std::size_t>(row) * pitch,
                    from.data() +
                        (static_cast<std::size_t>(region.y + row) * kWidth + region.x) * 4U,
                    static_cast<std::size_t>(region.width) * 4U);
    }
    return bytes;
}

void paste(std::vector<std::uint8_t>& into, const std::vector<std::uint8_t>& from,
           const rhi::TextureRegion& region) {
    for (std::uint32_t row = 0; row < region.height; ++row) {
        const std::size_t index =
            (static_cast<std::size_t>(region.y + row) * kWidth + region.x) * 4U;
        std::memcpy(into.data() + index, from.data() + index,
                    static_cast<std::size_t>(region.width) * 4U);
    }
}

[[nodiscard]] rhi::BufferTextureCopy copy_of(rhi::TextureRegion region, std::size_t offset,
                                             std::size_t pitch) {
    rhi::BufferTextureCopy copy;
    copy.region = region;
    copy.buffer_offset = offset;
    copy.buffer_row_pitch = pitch;
    return copy;
}

bool check_sources(rhi::Device& device) {
    const auto base = noise(static_cast<std::size_t>(kWidth) * kHeight, 1U);
    const auto patch = noise(static_cast<std::size_t>(kWidth) * kHeight, 2U);
    bool ok = true;

    // (a) Staging, whole texture, default pitch: 32 texels * 4 = 128 bytes pad to 256.
    {
        const rhi::TextureRegion whole{0, 0, kWidth, kHeight};
        const std::size_t pitch =
            rhi::aligned_texture_copy_pitch(kWidth, rhi::TextureFormat::R8G8B8A8Unorm);
        ok = expect(pitch == 256, "a 32-texel RGBA8 row pads to 256 bytes") && ok;
        const auto bytes = pack(patch, whole, 0, pitch);
        auto staging = device.create_buffer({bytes.size(), rhi::BufferUsage::Staging});
        staging->write(bytes.data(), bytes.size());
        auto texture = make_texture(device, base);
        auto list = device.create_command_list();
        list->copy_buffer_to_texture(*staging, *texture, copy_of(whole, 0, 0));
        list->submit();
        ok = expect(read_back(device, *texture) == patch, "a whole-texture staging copy") && ok;
    }

    // (b) Storage, a sub-rectangle at a buffer offset with a padded pitch (512, wider than needed).
    {
        const rhi::TextureRegion region{5, 3, 11, 7};
        const auto bytes = pack(patch, region, 64, 512);
        auto storage = device.create_buffer({bytes.size(), rhi::BufferUsage::Storage});
        storage->write(bytes.data(), bytes.size());
        auto texture = make_texture(device, base);
        auto list = device.create_command_list();
        list->copy_buffer_to_texture(*storage, *texture, copy_of(region, 64, 512));
        list->submit();
        auto expected = base;
        paste(expected, patch, region);
        ok = expect(read_back(device, *texture) == expected,
                    "an offset, padded-pitch storage copy changes exactly the rectangle") &&
             ok;
    }

    // (c) Corners and a one-texel region, and a later copy over an earlier one: the last wins.
    {
        auto texture = make_texture(device, base);
        auto expected = base;
        const auto other = noise(static_cast<std::size_t>(kWidth) * kHeight, 3U);
        auto list = device.create_command_list();
        std::vector<std::unique_ptr<rhi::Buffer>> keep;
        const std::array<std::pair<const std::vector<std::uint8_t>*, rhi::TextureRegion>, 4> steps{
            {{&patch, {0, 0, 16, 12}},
             {&other, {8, 6, 16, 12}},
             {&patch, {kWidth - 1, kHeight - 1, 1, 1}},
             {&other, {0, 0, 1, 1}}}};
        for (const auto& [source, region] : steps) {
            const auto bytes = pack(*source, region, 0, 256);
            keep.push_back(device.create_buffer({bytes.size(), rhi::BufferUsage::Staging}));
            keep.back()->write(bytes.data(), bytes.size());
            list->copy_buffer_to_texture(*keep.back(), *texture, copy_of(region, 0, 0));
            paste(expected, *source, region);
        }
        list->submit();
        ok = expect(read_back(device, *texture) == expected,
                    "overlapping and corner copies apply in recording order") &&
             ok;
    }

    // (d) Misuse is refused, and the texture is untouched by a refused or empty copy.
    {
        auto staging = device.create_buffer({256 * kHeight, rhi::BufferUsage::Staging});
        auto vertex = device.create_buffer({256 * kHeight, rhi::BufferUsage::Vertex});
        auto texture = make_texture(device, base);
        auto list = device.create_command_list();
        ok =
            expect(throws_as<std::invalid_argument>([&] {
                       list->copy_buffer_to_texture(*vertex, *texture, copy_of({0, 0, 4, 4}, 0, 0));
                   }),
                   "a vertex buffer is refused") &&
            ok;
        ok = expect(throws_as<std::out_of_range>([&] {
                        list->copy_buffer_to_texture(*staging, *texture,
                                                     copy_of({kWidth - 1, 0, 2, 2}, 0, 0));
                    }),
                    "a region past the edge is out_of_range") &&
             ok;
        ok = expect(throws_as<std::invalid_argument>([&] {
                        list->copy_buffer_to_texture(*staging, *texture,
                                                     copy_of({0, 0, 4, 4}, 0, 260));
                    }),
                    "a pitch that is not a multiple of 256 is refused") &&
             ok;
        ok = expect(throws_as<std::invalid_argument>([&] {
                        list->copy_buffer_to_texture(*staging, *texture,
                                                     copy_of({0, 0, 4, 4}, 2, 0));
                    }),
                    "an offset that is not a multiple of 4 is refused") &&
             ok;
        list->copy_buffer_to_texture(*staging, *texture, copy_of({4, 4, 0, 3}, 0, 0));
        list->submit();
        ok = expect(read_back(device, *texture) == base,
                    "a refused or empty copy leaves the texture unchanged") &&
             ok;
    }
    return ok;
}

} // namespace

int main() {
    namespace metal = tessera::rendering::metal;
    if (!metal::has_msl_shaders()) {
        tessera::testing::out()
            << "buffer_texture_copy_metal: skipped (no MSL table: TESSERA_SHADER_CROSS=OFF)\n";
        return 0;
    }
    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Metal;
    std::unique_ptr<rhi::Device> device;
    try {
        device = metal::create_metal_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "buffer_texture_copy_metal: skipped (no Metal device: "
                                << error.what() << ")\n";
        return 0;
    }
    try {
        if (!expect(device->supports_buffer_texture_copy(),
                    "the Metal backend reports the buffer-to-texture copy") ||
            !check_sources(*device)) {
            return 1;
        }
    } catch (const std::exception& error) {
        tessera::testing::err() << "buffer_texture_copy_metal: unexpected exception: "
                                << error.what() << "\n";
        return 3;
    }
    tessera::testing::out() << "buffer_texture_copy_metal: ok\n";
    return 0;
}
