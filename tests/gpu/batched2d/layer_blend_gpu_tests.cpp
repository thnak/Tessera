// SPDX-License-Identifier: MIT
//
// `mix-blend-mode` layers (Compositing 1 section 5, offscreen-layers.md section 5.2g) on a real
// device: the isolated composite blends with the backdrop copy instead of source-over.
//  - multiply/screen/difference/plus over a known backdrop, opaque and translucent sources;
//  - group opacity folds into the source alpha before blending;
//  - overlapping children isolate inside the group, then blend once;
//  - without the blend pipeline the layer composites as `normal` (counted), never dropped;
//  - the paint path (`mix-blend-mode` on a node) produces the same pixels;
//  - the run is validation-clean (the copy, both sampled binds and the reopened pass).
//
// Skips cleanly when the machine has no Vulkan device.

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/blend_mode.hpp"
#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/blend_composite_pipeline.hpp"
#include "tessera/rendering/vulkan/glass_blur_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace gpu = tessera::rendering::gpu;
using gpu::Batched2DConfig;
using gpu::Batched2DRenderer;
using gpu::GlassPipelines;
using gpu::LayerBlendMode;
using gpu::LayerFilterChain;

constexpr std::uint32_t kSize = 64;
constexpr int kTolerance = 3; // out of 255 (8-bit premultiplied round-trips)

constexpr rhi::Color kRed = rhi::rgba8(255, 0, 0);
constexpr rhi::Color kGreen = rhi::rgba8(0, 255, 0);
constexpr rhi::Color kBlue = rhi::rgba8(0, 0, 255);

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "layer_blend_gpu: " << message << "\n";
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
    desc.extent = {kSize, kSize};
    desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.load_op = rhi::LoadOp::Clear;
    desc.clear_color = rhi::rgba8(0, 0, 0);
    return desc;
}

std::vector<std::uint8_t> read_target(rhi::Device& device, rhi::RenderTarget& target) {
    const std::size_t bytes = static_cast<std::size_t>(kSize) * kSize * sizeof(std::uint32_t);
    auto readback = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto commands = device.create_command_list();
    commands->copy_target_to_buffer(target, *readback);
    commands->submit();
    std::vector<std::uint8_t> pixels(bytes);
    readback->read(pixels.data(), pixels.size());
    return pixels;
}

std::array<int, 4> pixel_at(const std::vector<std::uint8_t>& pixels, std::uint32_t x,
                            std::uint32_t y) {
    const std::size_t index = (static_cast<std::size_t>(y) * kSize + x) * sizeof(std::uint32_t);
    return {pixels[index], pixels[index + 1], pixels[index + 2], pixels[index + 3]};
}

bool near(const std::array<int, 4>& actual, int r, int g, int b, const char* what, std::uint32_t x,
          std::uint32_t y) {
    if (std::abs(actual[0] - r) <= kTolerance && std::abs(actual[1] - g) <= kTolerance &&
        std::abs(actual[2] - b) <= kTolerance) {
        return true;
    }
    tessera::testing::err() << "layer_blend_gpu: " << what << " at (" << x << "," << y << "): got ("
                            << actual[0] << "," << actual[1] << "," << actual[2] << "), expected ("
                            << r << "," << g << "," << b << ")\n";
    return false;
}

struct Frame {
    std::vector<std::uint8_t> pixels;
    std::uint32_t isolated = 0;
    std::uint32_t flat = 0;
    std::uint32_t blends_applied = 0;
    std::uint32_t blends_unsupported = 0;
};

template<typename F> Frame render(Harness& harness, bool with_blend, F&& scene) {
    auto target = harness.device->create_render_target(target_desc());
    auto commands = harness.device->create_command_list();
    Batched2DConfig config;
    config.enable_aa = false;
    config.golden_mode = true;
    Frame frame;
    {
        const GlassPipelines pipelines =
            with_blend ? GlassPipelines{harness.blur.get(),
                                        harness.composite.get(),
                                        nullptr,
                                        nullptr,
                                        nullptr,
                                        harness.blend.get()}
                       : GlassPipelines{harness.blur.get(), harness.composite.get()};
        Batched2DRenderer renderer(*harness.device, *harness.pipeline, *harness.white, config,
                                   pipelines);
        renderer.begin(*commands, *target, target_desc());
        scene(renderer);
        renderer.end();
        commands->submit();
        frame.isolated = renderer.layers_isolated();
        frame.flat = renderer.layers_flat();
        frame.blends_applied = renderer.layer_blends_applied();
        frame.blends_unsupported = renderer.layer_blends_unsupported();
    }
    frame.pixels = read_target(*harness.device, *target);
    return frame;
}

// A full-frame backdrop colour, then one blended layer (8..56) in `mode`.
auto backdrop_and_layer(rhi::Color backdrop, rhi::Color content, float opacity,
                        LayerBlendMode mode) {
    return [backdrop, content, opacity, mode](Batched2DRenderer& renderer) {
        renderer.push_rect({0.0f, 0.0f, 64.0f, 64.0f}, backdrop);
        renderer.push_layer({8.0f, 8.0f, 48.0f, 48.0f}, opacity, LayerFilterChain{}, mode);
        renderer.push_rect({8.0f, 8.0f, 48.0f, 48.0f}, content);
        renderer.pop_layer();
    };
}

bool separable_modes(Harness& harness) {
    bool ok = true;
    {
        // Multiply red over blue: (1*0, 0*0, 0*1) = black.
        const Frame frame =
            render(harness, true, backdrop_and_layer(kBlue, kRed, 1.0f, LayerBlendMode::Multiply));
        ok = expect(frame.blends_applied == 1, "multiply applied") && ok;
        ok = near(pixel_at(frame.pixels, 32, 32), 0, 0, 0, "multiply red over blue", 32, 32) && ok;
        ok = near(pixel_at(frame.pixels, 2, 2), 0, 0, 255, "outside the layer is the backdrop", 2,
                  2) &&
             ok;
    }
    {
        // Screen green over red: (1, 1, 0) = yellow.
        const Frame frame =
            render(harness, true, backdrop_and_layer(kRed, kGreen, 1.0f, LayerBlendMode::Screen));
        ok = near(pixel_at(frame.pixels, 32, 32), 255, 255, 0, "screen green over red", 32, 32) &&
             ok;
    }
    {
        // Difference red over blue: (1, 0, 1) = magenta.
        const Frame frame = render(
            harness, true, backdrop_and_layer(kBlue, kRed, 1.0f, LayerBlendMode::Difference));
        ok =
            near(pixel_at(frame.pixels, 32, 32), 255, 0, 255, "difference red over blue", 32, 32) &&
            ok;
    }
    {
        // Plus half-grey over half-grey backdrop saturates per channel.
        const rhi::Color grey{0.5f, 0.5f, 0.5f, 1.0f};
        const Frame frame =
            render(harness, true, backdrop_and_layer(grey, grey, 1.0f, LayerBlendMode::Plus));
        ok = near(pixel_at(frame.pixels, 32, 32), 255, 255, 255, "plus grey over grey", 32, 32) &&
             ok;
    }
    return ok;
}

bool translucent_and_opacity(Harness& harness) {
    bool ok = true;
    {
        // Half-alpha red multiply over blue: B = black, out = half blue.
        const Frame frame = render(harness, true,
                                   backdrop_and_layer(kBlue, rhi::Color{1.0f, 0.0f, 0.0f, 0.5f},
                                                      1.0f, LayerBlendMode::Multiply));
        ok = near(pixel_at(frame.pixels, 32, 32), 0, 0, 128, "half-alpha multiply", 32, 32) && ok;
    }
    {
        // Opaque red multiply at group opacity 0.5 over blue is the same half mix.
        const Frame frame =
            render(harness, true, backdrop_and_layer(kBlue, kRed, 0.5f, LayerBlendMode::Multiply));
        ok = near(pixel_at(frame.pixels, 32, 32), 0, 0, 128, "half-opacity multiply", 32, 32) && ok;
    }
    return ok;
}

bool overlapping_children_isolate(Harness& harness) {
    // Red then green, each half alpha, inside one multiply group over white. Isolated: the group
    // is premultiplied (0.25, 0.5, 0) at alpha 0.75, straight (1/3, 2/3, 0); multiplied over
    // white keeps the layer colour for the covered 3/4: out = 0.25*255 + 0.75*(85, 170, 0)
    // = (128, 192, 64), the CPU twin's result. Flat per-primitive multiply would darken twice.
    const Frame frame = render(harness, true, [](Batched2DRenderer& renderer) {
        renderer.push_rect({0.0f, 0.0f, 64.0f, 64.0f}, rhi::Color{1.0f, 1.0f, 1.0f, 1.0f});
        renderer.push_layer({8.0f, 8.0f, 48.0f, 48.0f}, 1.0f, LayerFilterChain{},
                            LayerBlendMode::Multiply);
        renderer.push_rect({8.0f, 8.0f, 48.0f, 48.0f}, rhi::Color{1.0f, 0.0f, 0.0f, 0.5f});
        renderer.push_rect({8.0f, 8.0f, 48.0f, 48.0f}, rhi::Color{0.0f, 1.0f, 0.0f, 0.5f});
        renderer.pop_layer();
    });
    bool ok =
        expect(frame.blends_applied == 1, "the group blended once") &&
        near(pixel_at(frame.pixels, 32, 32), 128, 192, 64, "isolated overlap, blended", 32, 32);
    return ok;
}

bool without_blend_pipeline_is_normal(Harness& harness) {
    const Frame frame =
        render(harness, false, backdrop_and_layer(kBlue, kRed, 1.0f, LayerBlendMode::Multiply));
    bool ok = expect(frame.blends_applied == 0 && frame.blends_unsupported == 1,
                     "the blend fell back to normal, counted");
    // Source-over red over blue is red (not multiply's black): the content survives.
    ok = near(pixel_at(frame.pixels, 32, 32), 255, 0, 0, "fallback is source-over", 32, 32) && ok;
    return ok;
}

bool repeated_frames(Harness& harness) {
    bool ok = true;
    for (int index = 0; index < 3; ++index) {
        const Frame frame =
            render(harness, true, backdrop_and_layer(kBlue, kRed, 1.0f, LayerBlendMode::Multiply));
        ok =
            near(pixel_at(frame.pixels, 32, 32), 0, 0, 0, "a repeated frame is the same", 32, 32) &&
            ok;
    }
    return ok;
}

// --- Through the real paint path: a `mix-blend-mode: multiply` node over a blue backdrop. ------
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

bool paint_path(Harness& harness) {
    using tessera::ui::Node;
    using tessera::ui::style::ComputedStyle;
    Node root(1);
    root.set_bounds({0.0f, 0.0f, 64.0f, 64.0f});
    auto blended = std::make_unique<Node>(2);
    blended->set_bounds({8.0f, 8.0f, 48.0f, 48.0f});
    root.add_child(std::move(blended));

    StubStyles styles;
    ComputedStyle root_style;
    root_style.set("background-color", "#0000ff");
    styles.set(1, root_style);
    ComputedStyle node_style;
    node_style.set("background-color", "#ff0000");
    node_style.set("mix-blend-mode", "multiply");
    styles.set(2, node_style);
    clear_tree(root);

    auto target = harness.device->create_render_target(target_desc());
    auto commands = harness.device->create_command_list();
    Batched2DConfig config;
    config.enable_aa = false;
    config.golden_mode = true;
    Frame frame;
    {
        Batched2DRenderer renderer(*harness.device, *harness.pipeline, *harness.white, config,
                                   GlassPipelines{harness.blur.get(), harness.composite.get(),
                                                  nullptr, nullptr, nullptr, harness.blend.get()});
        tessera::ui::paint::Batched2DSink sink(renderer);
        renderer.begin(*commands, *target, target_desc());
        (void)tessera::ui::paint::paint_scene(root, styles, sink);
        renderer.end();
        commands->submit();
        frame.isolated = renderer.layers_isolated();
        frame.blends_applied = renderer.layer_blends_applied();
    }
    frame.pixels = read_target(*harness.device, *target);
    bool ok = expect(frame.isolated == 1 && frame.blends_applied == 1,
                     "the paint path isolated and blended the node");
    ok =
        near(pixel_at(frame.pixels, 32, 32), 0, 0, 0, "paint path multiply is black", 32, 32) && ok;
    ok = near(pixel_at(frame.pixels, 2, 2), 0, 0, 255, "paint path backdrop outside", 2, 2) && ok;
    return ok;
}

} // namespace

int main() {
    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Vulkan;
    device_desc.validation = true;

    Harness harness;
    try {
        harness.device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "layer_blend_gpu: skipped (Vulkan device unavailable: "
                                << error.what() << ")\n";
        return 0;
    }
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
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    harness.white = harness.device->create_texture(white_desc);

    bool ok = true;
    if (harness.blend == nullptr || !harness.device->supports_second_sampled_target()) {
        tessera::testing::out() << "layer_blend_gpu: skipped (no second sampled target)\n";
        return 0;
    }
    ok = separable_modes(harness) && ok;
    ok = translucent_and_opacity(harness) && ok;
    ok = overlapping_children_isolate(harness) && ok;
    ok = without_blend_pipeline_is_normal(harness) && ok;
    ok = repeated_frames(harness) && ok;
    ok = paint_path(harness) && ok;

    const std::uint64_t validation_messages =
        tessera::rendering::vulkan::validation_message_count();
    ok = expect(validation_messages == 0, "the run produced no validation messages") && ok;
    if (!ok) {
        tessera::testing::err() << "layer_blend_gpu: failed (validation=" << validation_messages
                                << ")\n";
        return 1;
    }
    tessera::testing::out() << "layer_blend_gpu: ok\n";
    return 0;
}
