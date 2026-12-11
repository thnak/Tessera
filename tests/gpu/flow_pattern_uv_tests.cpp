// SPDX-License-Identifier: MIT
//
// GPU pixel proof of the explicit ImageDraw uv crop (ADR-135 slice 17/24): Batched2DSink must
// sample the caller's uv sub-rectangle into the draw rect, not the fit-derived whole texture.
// The asset is a 2x1 PNG (red | blue) encoded in memory: a full draw shows both halves, while
// a draw clipped to the left half of the asset through uv is pure red and one clipped to the
// right half is pure blue — if uv were ignored, the contain-fit whole texture would squeeze
// both colours into the narrow rects. Skips cleanly without a Vulkan device; fails on any
// validation message. The FlowFigure painter's own tiling is covered by unit tests; this lane
// proves only the sink honours the crop on the real batched path (lavapipe in CI).

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_texture_cache.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/image_draw.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <memory>
#include <vector>

#include <stb_image_write.h>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace image = tessera::rendering::image;

using tessera::rendering::gpu::Batched2DConfig;
using tessera::rendering::gpu::Batched2DRenderer;
using tessera::ui::assets::AssetBundle;
using tessera::ui::assets::AssetEntry;
using tessera::ui::paint::Batched2DSink;
using tessera::ui::paint::ImageDraw;
using tessera::ui::paint::ImagePaintConfig;

constexpr rhi::Extent2D kExtent{64, 32};

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "flow_pattern_uv: " << message << "\n";
    }
    return condition;
}

rhi::RenderTargetDesc target_desc() {
    rhi::RenderTargetDesc desc;
    desc.extent = kExtent;
    desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.load_op = rhi::LoadOp::Clear;
    desc.clear_color = rhi::rgba8(0, 0, 0);
    return desc;
}

std::vector<std::uint8_t> read_target(rhi::Device& device, rhi::RenderTarget& target) {
    const std::size_t bytes =
        static_cast<std::size_t>(kExtent.width) * kExtent.height * sizeof(std::uint32_t);
    auto readback = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto commands = device.create_command_list();
    commands->copy_target_to_buffer(target, *readback);
    commands->submit();
    std::vector<std::uint8_t> pixels(bytes);
    readback->read(pixels.data(), pixels.size());
    return pixels;
}

std::array<std::uint8_t, 4> pixel(const std::vector<std::uint8_t>& pixels, std::uint32_t x,
                                  std::uint32_t y) {
    const std::size_t index = (static_cast<std::size_t>(y) * kExtent.width + x) * 4;
    return {pixels[index], pixels[index + 1], pixels[index + 2], pixels[index + 3]};
}

bool is_red(const std::array<std::uint8_t, 4>& p) {
    return p[0] > 150 && p[2] < 80;
}

bool is_blue(const std::array<std::uint8_t, 4>& p) {
    return p[2] > 150 && p[0] < 80;
}

} // namespace

int main() {
    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Vulkan;
    device_desc.validation = true;
    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "flow_pattern_uv: skipped (Vulkan device unavailable: "
                                << error.what() << ")\n";
        return 0;
    }
    auto pipeline = device->create_pipeline(
        tessera::rendering::vulkan::batched2d_pipeline_desc(rhi::TextureFormat::R8G8B8A8Unorm, 1));
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    auto white = device->create_texture(white_desc);

    // The 2x1 asset (red | blue), PNG-encoded in memory (through the write callback, so this
    // TU needs no stb implementation) and registered as "tiles.png".
    const std::array<std::uint8_t, 8> rgba = {255, 0, 0, 255, 0, 0, 255, 255};
    struct PngSink {
        static void append(void* context, void* data, int size) {
            auto* bytes = static_cast<std::vector<std::byte>*>(context);
            const auto* first = static_cast<const std::byte*>(data);
            bytes->insert(bytes->end(), first, first + size);
        }
    };
    std::vector<std::byte> png_bytes;
    const int wrote = stbi_write_png_to_func(&PngSink::append, &png_bytes, 2, 1, 4, rgba.data(), 8);
    if (wrote == 0 || png_bytes.empty()) {
        tessera::testing::err() << "flow_pattern_uv: could not encode the fixture PNG\n";
        return 1;
    }
    const std::array<AssetEntry, 1> entries{
        AssetEntry{"tiles.png", 0, static_cast<std::uint32_t>(png_bytes.size()), "image/png"}};
    const AssetBundle bundle(entries,
                             std::span<const std::byte>(png_bytes.data(), png_bytes.size()));

    image::ImageDecodeCache decoded;
    image::ImageTextureCache textures(*device);
    ImagePaintConfig image_config;
    image_config.bundle = &bundle;
    image_config.decoded = &decoded;
    image_config.textures = &textures;

    Batched2DRenderer renderer(*device, *pipeline, *white, Batched2DConfig{4096, true, false});
    Batched2DSink sink(renderer, nullptr, nullptr, {}, image_config);

    auto target = device->create_render_target(target_desc());
    auto commands = device->create_command_list();
    renderer.begin(*commands, *target, target_desc());

    ImageDraw full;
    full.rect = {0, 0, 20, 20};
    full.asset = "tiles.png";
    sink.draw_image(full);

    ImageDraw left_half;
    left_half.rect = {24, 0, 10, 20};
    left_half.asset = "tiles.png";
    left_half.uv = rhi::Rect{0.0f, 0.0f, 0.5f, 1.0f};
    sink.draw_image(left_half);

    ImageDraw right_half;
    right_half.rect = {44, 0, 10, 20};
    right_half.asset = "tiles.png";
    right_half.uv = rhi::Rect{0.5f, 0.0f, 0.5f, 1.0f};
    sink.draw_image(right_half);

    renderer.end();
    commands->submit();
    device->wait_idle();
    const std::vector<std::uint8_t> pixels = read_target(*device, *target);

    bool ok = true;
    ok = expect(is_red(pixel(pixels, 3, 10)) && is_blue(pixel(pixels, 16, 10)),
                "an unclipped draw shows both asset halves") &&
         ok;
    ok = expect(is_red(pixel(pixels, 29, 10)),
                "a uv-clipped left cell samples only the left half") &&
         ok;
    ok = expect(is_blue(pixel(pixels, 49, 10)),
                "a uv-clipped right cell samples only the right half") &&
         ok;
    return ok ? 0 : 1;
}
