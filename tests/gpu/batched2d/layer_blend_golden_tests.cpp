// SPDX-License-Identifier: MIT
//
// The `mix-blend-mode` lavapipe golden (offscreen-layers.md section 5.2g): a backdrop with five
// blended rows (multiply, screen, difference, overlay, hue) painted through the real paint pass,
// `Batched2DSink` and the renderer's blend composite on a software Vulkan device, compared with
// the committed baseline in tests/golden/gpu/mix_blend.png and with the CPU twin
// (`CpuPaintSink`, `composite_blend_layer`) of the same scene.
//
// Three proofs, as the mask golden: provenance (software rasterizer only, a hardware device is
// refused), determinism (two frames byte-identical before either is pinned), and the twin (GPU
// and CPU agree within `kTwinTolerance` per channel).
//
// Regenerate on a software device only: `layer_blend_golden_tests --update-goldens`. The ctest
// entry is registered on UNIX with a lavapipe manifest only, like the other lavapipe goldens.

#include "cpu_paint_sink.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/blend_mode.hpp"
#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/blend_composite_pipeline.hpp"
#include "tessera/rendering/vulkan/glass_blur_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef TESSERA_BLEND_GOLDEN_PATH
#error "TESSERA_BLEND_GOLDEN_PATH must point at the committed baseline PNG"
#endif

namespace {

namespace rhi = tessera::rendering::rhi;
namespace gpu = tessera::rendering::gpu;
using tessera::harness::CompareMode;
using tessera::harness::ComparePolicy;
using tessera::harness::RgbaImage;
using tessera::poc::batched2d::CpuPaintSink;
using tessera::rendering::gpu::Batched2DConfig;
using tessera::rendering::gpu::Batched2DRenderer;
using tessera::rendering::gpu::GlassPipelines;

constexpr std::uint32_t kWidth = 320;
constexpr std::uint32_t kHeight = 200;
// The twin may differ by float-versus-byte rounding of the blend (measured on lavapipe).
constexpr int kTwinTolerance = 3;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "layer_blend_golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

struct Harness {
    std::unique_ptr<rhi::Device> device;
    std::unique_ptr<rhi::Pipeline> pipeline;
    std::unique_ptr<rhi::Pipeline> blur;
    std::unique_ptr<rhi::Pipeline> composite;
    std::unique_ptr<rhi::Pipeline> blend;
    std::unique_ptr<rhi::Texture> white;
};

rhi::RenderTargetDesc target_desc() {
    rhi::RenderTargetDesc desc;
    desc.extent = {kWidth, kHeight};
    desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.load_op = rhi::LoadOp::Clear;
    desc.clear_color = rhi::rgba8(0, 0, 0);
    return desc;
}

std::vector<std::uint8_t> read_target(rhi::Device& device, rhi::RenderTarget& target) {
    const std::size_t bytes = static_cast<std::size_t>(kWidth) * kHeight * sizeof(std::uint32_t);
    auto readback = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto commands = device.create_command_list();
    commands->copy_target_to_buffer(target, *readback);
    commands->submit();
    std::vector<std::uint8_t> pixels(bytes);
    readback->read(pixels.data(), pixels.size());
    return pixels;
}

class StubStyles final : public tessera::ui::paint::StyleProvider {
public:
    void set(tessera::ui::NodeId id, tessera::ui::style::ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    tessera::ui::style::ComputedStyle compute(const tessera::ui::Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? tessera::ui::style::ComputedStyle{} : found->second;
    }

private:
    std::map<tessera::ui::NodeId, tessera::ui::style::ComputedStyle> styles_;
};

void clear_tree(tessera::ui::Node& node) {
    node.clear_dirty(tessera::ui::Dirty::All);
    for (const auto& child : node.children()) {
        clear_tree(*child);
    }
}

// Root(1) white; five rows over a mid-blue backdrop band, each a backdrop box with one blended
// child over its right half: multiply (red), screen (green), difference (red), overlay (grey),
// hue (saturated orange over grey-blue).
struct Scene {
    tessera::ui::Node root{1};
    StubStyles styles;
    Scene() {
        root.set_bounds({0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)});
        struct Row {
            const char* backdrop;
            const char* content;
            const char* mode;
        };
        constexpr Row kRows[] = {
            {"#2040c0", "#ff0000", "multiply"},   {"#c02040", "#00ff00", "screen"},
            {"#40c020", "#ff0000", "difference"}, {"#808080", "#bfbfbf", "overlay"},
            {"#4060a0", "#ff8000", "hue"},
        };
        tessera::ui::style::ComputedStyle root_style;
        root_style.set("background-color", "#ffffff");
        styles.set(1, root_style);
        std::uint64_t next_id = 2;
        for (std::size_t row = 0; row < std::size(kRows); ++row) {
            const float y = static_cast<float>(row) * 40.0f;
            auto band = std::make_unique<tessera::ui::Node>(next_id++);
            band->set_bounds({0.0f, y, static_cast<float>(kWidth), 40.0f});
            tessera::ui::style::ComputedStyle band_style;
            band_style.set("background-color", kRows[row].backdrop);
            styles.set(band->id(), band_style);
            auto content = std::make_unique<tessera::ui::Node>(next_id++);
            content->set_bounds({160.0f, 0.0f, 160.0f, 40.0f});
            tessera::ui::style::ComputedStyle content_style;
            content_style.set("background-color", kRows[row].content);
            content_style.set("mix-blend-mode", kRows[row].mode);
            styles.set(content->id(), content_style);
            band->add_child(std::move(content));
            root.add_child(std::move(band));
        }
        clear_tree(root);
    }
};

std::vector<std::uint8_t> render_gpu(Harness& harness, std::uint32_t& blends_applied) {
    Scene scene;
    auto target = harness.device->create_render_target(target_desc());
    auto commands = harness.device->create_command_list();
    Batched2DConfig config;
    config.enable_aa = false;
    config.golden_mode = true;
    config.max_offscreen_targets = 8;
    {
        Batched2DRenderer renderer(*harness.device, *harness.pipeline, *harness.white, config,
                                   GlassPipelines{harness.blur.get(), harness.composite.get(),
                                                  nullptr, nullptr, nullptr, harness.blend.get()});
        tessera::ui::paint::Batched2DSink sink(renderer);
        renderer.begin(*commands, *target, target_desc());
        (void)tessera::ui::paint::paint_scene(scene.root, scene.styles, sink);
        renderer.end();
        commands->submit();
        blends_applied = renderer.layer_blends_applied();
    }
    return read_target(*harness.device, *target);
}

std::vector<std::uint8_t> render_cpu() {
    Scene scene;
    tessera::rendering::software::CpuCanvas canvas(kWidth, kHeight);
    CpuPaintSink sink(canvas);
    (void)tessera::ui::paint::paint_scene(scene.root, scene.styles, sink);
    return {canvas.pixels().begin(), canvas.pixels().end()};
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                     std::istreambuf_iterator<char>());
}

bool write_file(const std::string& path, std::string_view bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

int worst_difference(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b,
                     std::size_t& at) {
    int worst = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (i % 4 == 3) {
            continue;
        }
        const int delta = std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i]));
        if (delta > worst) {
            worst = delta;
            at = i / 4;
        }
    }
    return worst;
}

} // namespace

int main(int argc, char** argv) {
    bool update_goldens = false;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update_goldens = true;
            continue;
        }
        tessera::testing::err() << "layer_blend_golden: unknown argument " << argv[index] << "\n";
        return 2;
    }

    Harness harness;
    try {
        rhi::DeviceDesc device_desc;
        device_desc.backend = rhi::Backend::Vulkan;
        device_desc.validation = true;
        harness.device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "layer_blend_golden: skipped (no Vulkan device: " << error.what()
                                << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*harness.device);
    if (!info || !info->software()) {
        tessera::testing::out()
            << "layer_blend_golden: skipped (no software Vulkan device on this host"
            << (info ? ": " + info->describe() : std::string()) << ")\n";
        return 0;
    }
    tessera::testing::out() << "layer_blend_golden: device " << info->describe() << "\n";

    const rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    harness.pipeline = harness.device->create_pipeline(
        tessera::rendering::vulkan::batched2d_pipeline_desc(format));
    harness.blur = harness.device->create_pipeline(
        tessera::rendering::vulkan::glass_blur_pipeline_desc(format, rhi::BlendMode::None));
    harness.composite = harness.device->create_pipeline(
        tessera::rendering::vulkan::glass_blur_pipeline_desc(format, rhi::BlendMode::Alpha));
    try {
        harness.blend = harness.device->create_pipeline(
            tessera::rendering::vulkan::blend_composite_pipeline_desc(format));
    } catch (const std::exception&) {
        harness.blend.reset();
    }
    if (!expect(harness.blend != nullptr && harness.device->supports_second_sampled_target(),
                "this device runs the blend composite (RHI 1.27)")) {
        return 1;
    }
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    harness.white = harness.device->create_texture(white_desc);

    std::uint32_t applied = 0;
    const std::vector<std::uint8_t> first = render_gpu(harness, applied);
    expect(applied == 5, "the scene's five blended rows each ran the GPU blend composite");
    std::uint32_t applied_again = 0;
    const std::vector<std::uint8_t> second = render_gpu(harness, applied_again);
    if (!expect(first == second, "two independent frames are byte-identical")) {
        tessera::testing::err()
            << "layer_blend_golden: the blend path is not deterministic on this device; "
               "refusing to pin pixels\n";
        return 1;
    }

    const std::vector<std::uint8_t> cpu = render_cpu();
    std::size_t at = 0;
    const int worst = worst_difference(first, cpu, at);
    tessera::testing::out() << "layer_blend_golden: CPU twin worst channel delta " << worst
                            << " at (" << at % kWidth << "," << at / kWidth << ")\n";
    expect(worst <= kTwinTolerance, "the CPU twin agrees with the GPU within the tolerance");

    expect(tessera::rendering::vulkan::validation_message_count() == 0,
           "the run produced no validation messages");

    RgbaImage frame;
    frame.width = kWidth;
    frame.height = kHeight;
    frame.rgba = first;

    if (update_goldens) {
        const auto png = tessera::harness::encode_png(frame);
        if (!expect(png.has_value(), "the frame encodes as PNG") ||
            !expect(write_file(TESSERA_BLEND_GOLDEN_PATH, *png), "the baseline was written")) {
            return 1;
        }
        tessera::testing::out() << "layer_blend_golden: wrote " << TESSERA_BLEND_GOLDEN_PATH
                                << " from " << info->describe() << "\n";
        return failures == 0 ? 0 : 1;
    }

    const std::vector<std::uint8_t> baseline_bytes = read_file(TESSERA_BLEND_GOLDEN_PATH);
    if (!expect(!baseline_bytes.empty(), "the committed baseline exists")) {
        tessera::testing::err()
            << "layer_blend_golden: regenerate it with --update-goldens on a software device\n";
        return 1;
    }
    const auto baseline = tessera::harness::decode_png(baseline_bytes);
    if (!expect(baseline.has_value(), "the committed baseline decodes as PNG") ||
        !expect(baseline->width == kWidth && baseline->height == kHeight,
                "the baseline has the scene's extent")) {
        return 1;
    }
    const ComparePolicy policy{0, 0.0};
    const tessera::harness::CompareResult result =
        tessera::harness::compare_images(CompareMode::Golden, frame, &*baseline, policy);
    if (!expect(result.passed(), "the blended scene is bit-identical to the baseline")) {
        tessera::testing::err() << "layer_blend_golden: pixels=" << result.diff.pixels
                                << " mismatched=" << result.diff.mismatched
                                << " max_delta=" << result.diff.max_channel_delta << "\n";
    }
    if (failures != 0) {
        tessera::testing::err() << "layer_blend_golden: failed\n";
        return 1;
    }
    tessera::testing::out() << "layer_blend_golden: ok\n";
    return 0;
}
