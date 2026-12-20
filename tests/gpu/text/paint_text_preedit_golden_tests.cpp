// SPDX-License-Identifier: MIT
//
// Pixel golden of an inline IME preedit with text after the caret (issue #1894): a field holding
// "Hello world" composes "-viet" after "Hello", with the underline and the caret. The suffix
// " world" must sit right of the preedit, not under it. Pixels are only pinned on a software
// Vulkan rasterizer (ADR-009); a hardware device prints the documented skip line. Regenerate on
// lavapipe with `paint_text_preedit_golden_tests <font.ttf> --update-goldens`.

#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/glyph_raster.hpp"
#include "tessera/ui/text/harfbuzz_shaper.hpp"
#include "tessera/ui/text/text_renderer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_PREEDIT_GOLDEN_PATH
#error "TESSERA_PREEDIT_GOLDEN_PATH must point at the committed baseline PNG"
#endif

namespace {

using tessera::rendering::gpu::Batched2DConfig;
using tessera::rendering::gpu::Batched2DRenderer;
using tessera::rendering::rhi::BufferUsage;
using tessera::rendering::rhi::Extent2D;
using tessera::rendering::rhi::LoadOp;
using tessera::rendering::rhi::RenderTargetDesc;
using tessera::rendering::rhi::StoreOp;
using tessera::rendering::rhi::TextureDesc;
using tessera::rendering::rhi::TextureFormat;

constexpr Extent2D kExtent{176, 48};

class Styles final : public tessera::ui::paint::StyleProvider {
public:
    tessera::ui::style::ComputedStyle compute(const tessera::ui::Node&) override {
        tessera::ui::style::ComputedStyle style;
        style.set("background-color", "#101826");
        style.set("color", "#e6edf7");
        return style;
    }
};

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_text_preedit_golden: " << message << "\n";
    }
    return condition;
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

template<typename Bytes> bool write_file(const std::string& path, const Bytes& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

} // namespace

int main(int argc, char** argv) {
    bool update_goldens = false;
    std::string font_path;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update_goldens = true;
        } else {
            font_path = argv[index];
        }
    }
    const auto loaded = tessera::ui::text::FontFace::load_from_file(font_path);
    if (!loaded) {
        tessera::testing::out() << "paint_text_preedit_golden: skipped (cannot load the font)\n";
        return 0;
    }
    std::unique_ptr<tessera::rendering::rhi::Device> device;
    try {
        tessera::rendering::rhi::DeviceDesc desc;
        desc.backend = tessera::rendering::rhi::Backend::Vulkan;
        device = tessera::rendering::vulkan::create_vulkan_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "paint_text_preedit_golden: skipped (no Vulkan device: "
                                << error.what() << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*device);
    if (!info || !info->software()) {
        tessera::testing::out()
            << "paint_text_preedit_golden: skipped (no software Vulkan device on this host)\n";
        return 0;
    }

    tessera::ui::text::GlyphRasterizer rasterizer(*loaded);
    tessera::ui::text::HarfBuzzShaper shaper(*loaded);
    tessera::ui::text::TextRenderer text_renderer(*device, rasterizer, {128, 128, 2, 1});
    auto pipeline = device->create_pipeline(
        tessera::rendering::vulkan::batched2d_pipeline_desc(TextureFormat::R8G8B8A8Unorm, 1));
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    auto white = device->create_texture(white_desc);
    Batched2DRenderer renderer(*device, *pipeline, *white, Batched2DConfig{4096, false, true});
    tessera::ui::paint::Batched2DSink sink(renderer, &text_renderer, &shaper);

    tessera::ui::Node field(1);
    field.set_bounds({8, 8, 160, 32});
    tessera::ui::PaintData data;
    data.text = "Hello world";
    data.text_style_mut().font_size = 20.0f;
    tessera::ui::TextDecoration decoration;
    decoration.composition_active = true;
    decoration.preedit_begin = 5;
    decoration.preedit_end = 5;
    decoration.preedit_text = "-viet";
    decoration.preedit_underline = true;
    decoration.caret_byte_offset = 5;
    decoration.caret_visible = true;
    decoration.blink_phase = 1.0f;
    data.decoration_mut() = decoration;
    field.set_paint_data(std::move(data));
    Styles styles;

    const auto render = [&] {
        RenderTargetDesc target_desc;
        target_desc.extent = kExtent;
        target_desc.format = TextureFormat::R8G8B8A8Unorm;
        target_desc.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
        target_desc.load_op = LoadOp::Clear;
        target_desc.store_op = StoreOp::Store;
        auto target = device->create_render_target(target_desc);
        auto commands = device->create_command_list();
        renderer.begin(*commands, *target, target_desc);
        sink.begin_text_frame();
        tessera::ui::paint::paint_scene(field, styles, sink, {});
        renderer.end();
        commands->submit();
        device->wait_idle();
        const std::size_t bytes =
            static_cast<std::size_t>(kExtent.width) * kExtent.height * sizeof(std::uint32_t);
        auto readback = device->create_buffer({bytes, BufferUsage::Readback});
        auto copy = device->create_command_list();
        copy->copy_target_to_buffer(*target, *readback);
        copy->submit();
        std::vector<std::uint8_t> pixels(bytes);
        readback->read(pixels.data(), pixels.size());
        return pixels;
    };

    const std::vector<std::uint8_t> first = render();
    if (!expect(first == render(), "two independent frames are byte-identical")) {
        return 1;
    }
    tessera::harness::RgbaImage frame;
    frame.width = kExtent.width;
    frame.height = kExtent.height;
    frame.rgba = first;

    if (update_goldens) {
        const auto png = tessera::harness::encode_png(frame);
        if (!expect(png.has_value() && write_file(TESSERA_PREEDIT_GOLDEN_PATH, *png),
                    "the baseline was written")) {
            return 1;
        }
        tessera::testing::out() << "paint_text_preedit_golden: wrote "
                                << TESSERA_PREEDIT_GOLDEN_PATH << " from " << info->describe()
                                << "\n";
        return 0;
    }
    const auto baseline = tessera::harness::decode_png(read_file(TESSERA_PREEDIT_GOLDEN_PATH));
    if (!expect(baseline.has_value(), "the committed baseline decodes as PNG") ||
        !expect(baseline->width == kExtent.width && baseline->height == kExtent.height,
                "the baseline has the frame's extent")) {
        tessera::testing::err() << "paint_text_preedit_golden: regenerate with --update-goldens on "
                                   "a software device\n";
        return 1;
    }
    const tessera::harness::ComparePolicy policy{0, 0.0};
    const auto result = tessera::harness::compare_images(tessera::harness::CompareMode::Golden,
                                                         frame, &*baseline, policy);
    if (!expect(result.passed(), "the inline preedit frame matches the baseline")) {
        tessera::testing::err() << "paint_text_preedit_golden: mismatched="
                                << result.diff.mismatched
                                << " max_delta=" << result.diff.max_channel_delta
                                << " device=" << info->describe() << "\n";
        return 1;
    }
    tessera::testing::out() << "paint_text_preedit_golden: ok device=" << info->describe() << "\n";
    return 0;
}
