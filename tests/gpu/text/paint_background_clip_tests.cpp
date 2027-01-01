// SPDX-License-Identifier: MIT
//
// Real-Vulkan readback of `background-clip: text`: a gradient and an embedded image show inside
// the glyphs and nowhere else. Each clipped frame is compared with two references from the same
// renderer: the same text painted white on black (its coverage) and the background alone, so
// clipped = background x coverage. Skips without a Vulkan device or the font fixture.

#include "paint_background_clip_gpu_tests_assets.hpp"
#include "paint_text_gpu_support.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_texture_cache.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/glass_blur_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"

#include <array>
#include <cstdlib>
#include <exception>
#include <memory>

namespace {

namespace image = tessera::rendering::image;
using namespace tessera::test::paint_text_gpu;
using tessera::rendering::gpu::GlassPipelines;

// One 96 px word on a 144x120 node; `color` and the background come from the scene's style.
// `replay` repaints one damage region of the finished frame through the damage sink, on top of it.
std::vector<std::uint8_t> render(Device& device, Batched2DRenderer& renderer, Batched2DSink& sink,
                                 const ComputedStyle& style, bool text, bool replay = false) {
    Node root(1);
    root.set_bounds({0.0f, 0.0f, 160.0f, 160.0f});
    auto node = std::make_unique<Node>(2);
    node->set_bounds({8.0f, 8.0f, 144.0f, 120.0f});
    if (text) {
        PaintData data;
        data.text = "HM";
        data.text_style_mut().font_size = 80.0f;
        node->set_paint_data(std::move(data));
    }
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
    if (replay) {
        (void)read_target(device, *target); // the first frame is complete before it is loaded
        tessera::rendering::RedrawPlan plan;
        plan.full_redraw = false;
        plan.scissors = {{40, 40, 48u, 40u}};
        RenderTargetDesc load = desc;
        load.load_op = tessera::rendering::rhi::LoadOp::Load;
        auto again = device.create_command_list();
        renderer.begin_damaged(*again, *target, load, plan);
        tessera::ui::paint::ClippedPaintSink clipped(sink, plan.scissors);
        (void)paint_scene(root, styles, clipped);
        renderer.end();
        again->submit();
        return read_target(device, *target);
    }
    return read_target(device, *target);
}

bool matches_background_in_glyphs(const std::vector<std::uint8_t>& clipped,
                                  const std::vector<std::uint8_t>& coverage,
                                  const std::vector<std::uint8_t>& background,
                                  const char* message) {
    std::size_t inked = 0;
    std::size_t wrong = 0;
    int worst = 0;
    for (std::size_t i = 0; i + 3 < clipped.size(); i += 4) {
        const int cover = coverage[i];
        inked += cover > 128 ? 1u : 0u;
        for (std::size_t channel = 0; channel < 3; ++channel) {
            const int want = (background[i + channel] * cover + 127) / 255;
            const int off = std::abs(clipped[i + channel] - want);
            worst = std::max(worst, off);
            wrong += off > 3 ? 1u : 0u;
        }
    }
    if (inked < 500 || wrong != 0) {
        tessera::testing::err() << "background_clip_text_gpu: " << message << ": inked " << inked
                                << ", wrong " << wrong << ", worst " << worst << "\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    using tessera::rendering::rhi::Backend;
    using tessera::rendering::rhi::DeviceDesc;

    if (argc < 2) {
        tessera::testing::out() << "background_clip_text_gpu: skipped (missing font fixture)\n";
        return 0;
    }
    const auto loaded = FontFace::load_from_file(argv[1]);
    if (!loaded) {
        tessera::testing::out() << "background_clip_text_gpu: skipped (cannot load the font)\n";
        return 0;
    }
    DeviceDesc device_desc;
    device_desc.backend = Backend::Vulkan;
    device_desc.validation = true;
    std::unique_ptr<Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "background_clip_text_gpu: skipped (" << error.what() << ")\n";
        return 0;
    }

    GlyphRasterizer rasterizer(*loaded);
    HarfBuzzShaper shaper(*loaded);
    TextRenderer text_renderer(*device, rasterizer, {512, 512, 2, 1});
    auto pipeline = device->create_pipeline(
        tessera::rendering::vulkan::batched2d_pipeline_desc(TextureFormat::R8G8B8A8Unorm, 1));
    const auto glass = [&device](tessera::rendering::rhi::BlendMode blend) {
        return device->create_pipeline(tessera::rendering::vulkan::glass_blur_pipeline_desc(
            TextureFormat::R8G8B8A8Unorm, blend));
    };
    auto blur = glass(tessera::rendering::rhi::BlendMode::None);
    auto composite = glass(tessera::rendering::rhi::BlendMode::Alpha);
    auto mask = glass(tessera::rendering::rhi::BlendMode::DestinationIn);
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    auto white = device->create_texture(white_desc);

    const auto bundle = tessera::ui::paint::background_clip_gpu_fixtures::bundle();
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
    Batched2DSink sink(renderer, &text_renderer, &shaper, tessera::ui::paint::VectorPaintConfig{},
                       images);

    const auto coverage = render(*device, renderer, sink, styled({{"color", "white"}}), true);
    bool ok = expect(count_non_background(coverage) > 500, "the reference text is visible");

    struct Case {
        const char* name;
        const char* image;
        const char* size;
    };
    const Case cases[] = {
        {"gradient", "linear-gradient(90deg, #ff0000, #0000ff)", "auto"},
        {"image", "url(images/checker.png)", "cover"},
    };
    for (const Case& item : cases) {
        const auto background = render(
            *device, renderer, sink,
            styled({{"background-image", item.image}, {"background-size", item.size}}), false);
        const auto clipped = render(*device, renderer, sink,
                                    styled({{"background-image", item.image},
                                            {"background-size", item.size},
                                            {"background-clip", "text"},
                                            {"color", "transparent"}}),
                                    true);
        ok = matches_background_in_glyphs(clipped, coverage, background, item.name) && ok;
        const auto repainted = render(*device, renderer, sink,
                                      styled({{"background-image", item.image},
                                              {"background-size", item.size},
                                              {"background-clip", "text"},
                                              {"color", "transparent"}}),
                                      true, true);
        ok = matches_background_in_glyphs(repainted, coverage, background, item.name) && ok;
        ok = expect(count_non_background(background) > count_non_background(clipped),
                    "the clip removes the background outside the glyphs") &&
             ok;
    }
    ok = expect(renderer.layer_masks_applied() >= 1, "the mask was applied") && ok;
    return ok ? 0 : 1;
}
