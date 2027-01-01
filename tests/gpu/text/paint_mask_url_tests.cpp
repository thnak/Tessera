// SPDX-License-Identifier: MIT
//
// Real-Vulkan readback of `mask-image: url()`: the image's alpha (not its colour) masks the node,
// and mask-size, mask-repeat and mask-position place it. Skips without a Vulkan device.

#include "paint_mask_url_gpu_tests_assets.hpp"
#include "paint_text_gpu_support.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_texture_cache.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/glass_blur_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"

#include <array>
#include <cstdlib>
#include <exception>
#include <initializer_list>
#include <memory>

namespace {

namespace image = tessera::rendering::image;
using namespace tessera::test::paint_text_gpu;
using tessera::rendering::gpu::GlassPipelines;

// A red 64x64 node at (8,8) on black.
std::vector<std::uint8_t> render(Device& device, Batched2DRenderer& renderer, Batched2DSink& sink,
                                 const ComputedStyle& style) {
    Node root(1);
    root.set_bounds({0.0f, 0.0f, 160.0f, 160.0f});
    auto node = std::make_unique<Node>(2);
    node->set_bounds({8.0f, 8.0f, 64.0f, 64.0f});
    root.add_child(std::move(node));
    StubStyles styles;
    styles.set(1, styled({{"background-color", "black"}}));
    styles.set(2, style);

    const RenderTargetDesc desc = target_desc(TextureFormat::R8G8B8A8Unorm);
    auto target = device.create_render_target(desc);
    auto commands = device.create_command_list();
    renderer.begin(*commands, *target, desc);
    (void)paint_scene(root, styles, sink);
    renderer.end();
    commands->submit();
    return read_target(device, *target);
}

// The expected red channel at a point of the node, in the node's own pixels.
struct Probe {
    int x;
    int y;
    int red;
};

bool red_at(const std::vector<std::uint8_t>& pixels, std::initializer_list<Probe> probes,
            const char* message) {
    const std::size_t width = target_desc(TextureFormat::R8G8B8A8Unorm).extent.width;
    bool ok = true;
    for (const Probe& probe : probes) {
        const std::size_t at = (static_cast<std::size_t>(probe.y + 8) * width +
                                static_cast<std::size_t>(probe.x + 8)) *
                               4;
        if (std::abs(pixels[at] - probe.red) > 2 || pixels[at + 1] > 2 || pixels[at + 2] > 2) {
            tessera::testing::err()
                << "paint_mask_url_gpu: " << message << ": at " << probe.x << "," << probe.y
                << " red " << static_cast<int>(pixels[at]) << ", want " << probe.red << "\n";
            ok = false;
        }
    }
    return ok;
}

} // namespace

int main() {
    using tessera::rendering::rhi::Backend;
    using tessera::rendering::rhi::BlendMode;
    using tessera::rendering::rhi::DeviceDesc;

    DeviceDesc device_desc;
    device_desc.backend = Backend::Vulkan;
    device_desc.validation = true;
    std::unique_ptr<Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "paint_mask_url_gpu: skipped (" << error.what() << ")\n";
        return 0;
    }

    auto pipeline = device->create_pipeline(
        tessera::rendering::vulkan::batched2d_pipeline_desc(TextureFormat::R8G8B8A8Unorm, 1));
    const auto glass = [&device](BlendMode blend) {
        return device->create_pipeline(tessera::rendering::vulkan::glass_blur_pipeline_desc(
            TextureFormat::R8G8B8A8Unorm, blend));
    };
    auto blur = glass(BlendMode::None);
    auto composite = glass(BlendMode::Alpha);
    auto mask = glass(BlendMode::DestinationIn);
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    auto white = device->create_texture(white_desc);

    const auto bundle = tessera::ui::paint::mask_url_gpu_fixtures::bundle();
    image::ImageDecodeCache decoded;
    image::ImageTextureCacheConfig cache_config;
    cache_config.format = TextureFormat::R8G8B8A8Unorm;
    image::ImageTextureCache textures(*device, cache_config);
    tessera::ui::paint::ImagePaintConfig images;
    images.bundle = &bundle;
    images.decoded = &decoded;
    images.textures = &textures;
    images.device_scale = 1.0f;
    images.texture_format = TextureFormat::R8G8B8A8Unorm;

    Batched2DConfig config;
    config.enable_aa = false;
    config.golden_mode = true;
    Batched2DRenderer renderer(*device, *pipeline, *white, config,
                               GlassPipelines{blur.get(), composite.get(), mask.get()});
    Batched2DSink sink(renderer, nullptr, nullptr, tessera::ui::paint::VectorPaintConfig{}, images);

    const auto masked = [&](const char* size, const char* position, const char* repeat,
                            const char* asset = "url(images/mask_quads.png)") {
        return render(*device, renderer, sink,
                      styled({{"background-color", "#ff0000"},
                              {"mask-image", asset},
                              {"mask-size", size},
                              {"mask-position", position},
                              {"mask-repeat", repeat}}));
    };

    // The image's left half is black: a luminance mask would hide it, an alpha mask shows it.
    bool ok = red_at(masked("64px 64px", "0% 0%", "repeat"),
                     {{16, 16, 255}, {16, 48, 128}, {48, 16, 0}, {48, 48, 0}},
                     "the image's alpha masks the node");
    ok = red_at(masked("cover", "center", "no-repeat"), {{16, 16, 255}, {16, 48, 128}, {48, 16, 0}},
                "cover") &&
         ok;
    ok = red_at(masked("32px 32px", "0% 0%", "repeat"),
                {{8, 8, 255}, {24, 8, 0}, {40, 40, 255}, {8, 56, 128}, {56, 56, 0}},
                "a px size repeats") &&
         ok;
    ok = red_at(masked("32px 32px", "100% 100%", "no-repeat"),
                {{8, 8, 0}, {40, 40, 255}, {40, 56, 128}, {56, 40, 0}},
                "position places the one tile") &&
         ok;
    // As in CSS, a mask image that cannot load is transparent.
    ok = red_at(masked("cover", "center", "no-repeat", "url(images/absent.png)"),
                {{16, 16, 0}, {48, 48, 0}}, "a missing mask image hides the node") &&
         ok;
    ok = expect(renderer.layer_masks_applied() >= 1, "the mask was applied") && ok;
    return ok ? 0 : 1;
}
