// SPDX-License-Identifier: MIT
//
// Lavapipe golden for the built-in view-transition compositor (docs/specs/view-transitions-v1.md
// sections 6 and 12, issue #1810): crossfade, circle-reveal (SDF clip), wipe and slide at fixed
// progress 0, 0.25, 0.5, 0.75 and 1.0, rendered as a 5x4 contact sheet. Old and new root images are
// real Batched2DRenderer frames captured into A and rendered into B, then composed through the
// glass layer composite (crossfade, wipe, slide) or the view_transition SDF clip pass
// (circle-reveal).
//
// Provenance (software Vulkan only, a hardware device is refused), determinism (two independent
// sheets byte-identical before either is pinned), validation-clean, and the committed baseline in
// tests/golden/gpu/view_transition_compositor.png. Regenerate on a software device only:
// `view_transition_golden_tests --update-goldens`. The ctest entry is registered on UNIX with a
// lavapipe manifest only, like the other lavapipe goldens.

#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/glass_compositor.hpp"
#include "tessera/rendering/gpu/view_transition_compose.hpp"
#include "tessera/rendering/gpu/view_transition_images.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/glass_blur_pipeline.hpp"
#include "tessera/rendering/vulkan/view_transition_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/view_transition_pseudo.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_VIEW_TRANSITION_GOLDEN_PATH
#error "TESSERA_VIEW_TRANSITION_GOLDEN_PATH must point at the committed baseline PNG"
#endif

namespace {

namespace rhi = tessera::rendering::rhi;
namespace gpu = tessera::rendering::gpu;
namespace vt = tessera::ui::animation;
using tessera::harness::CompareMode;
using tessera::harness::ComparePolicy;
using tessera::harness::RgbaImage;

constexpr std::uint32_t kTileW = 160;
constexpr std::uint32_t kTileH = 100;
constexpr std::uint32_t kColumns = 5;
constexpr std::uint32_t kRows = 4;
constexpr std::uint32_t kWidth = kTileW * kColumns;
constexpr std::uint32_t kHeight = kTileH * kRows;
constexpr std::array<float, kColumns> kProgress = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
constexpr std::array<vt::ViewTransitionEffect, kRows> kEffects = {
    vt::ViewTransitionEffect::Crossfade,
    vt::ViewTransitionEffect::CircleReveal,
    vt::ViewTransitionEffect::Wipe,
    vt::ViewTransitionEffect::Slide,
};

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_transition_golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

struct Harness {
    std::unique_ptr<rhi::Device> device;
    std::unique_ptr<rhi::Pipeline> pipeline;
    std::unique_ptr<rhi::Pipeline> blur;
    std::unique_ptr<rhi::Pipeline> composite;
    std::unique_ptr<rhi::Pipeline> clip;
    std::unique_ptr<rhi::Texture> white;
};

rhi::RenderTargetDesc target_desc(rhi::Extent2D extent) {
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.load_op = rhi::LoadOp::Clear;
    desc.clear_color = rhi::rgba8(0, 0, 0);
    return desc;
}

rhi::RenderTargetDesc load_desc(rhi::Extent2D extent) {
    rhi::RenderTargetDesc desc = target_desc(extent);
    desc.load_op = rhi::LoadOp::Load;
    return desc;
}

std::vector<std::uint8_t> read_target(rhi::Device& device, rhi::RenderTarget& target) {
    const rhi::Extent2D extent = target.extent();
    const std::size_t bytes =
        static_cast<std::size_t>(extent.width) * extent.height * sizeof(std::uint32_t);
    auto readback = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto commands = device.create_command_list();
    commands->copy_target_to_buffer(target, *readback);
    commands->submit();
    std::vector<std::uint8_t> pixels(bytes);
    readback->read(pixels.data(), pixels.size());
    return pixels;
}

gpu::ViewTransitionComposePlan to_plan(const vt::ViewTransitionPseudoTree& tree) {
    const auto layer = [](const vt::ViewTransitionImageStyle& in) {
        gpu::ViewTransitionLayer out;
        out.opacity = in.opacity;
        out.translate_x = in.translate_x;
        out.translate_y = in.translate_y;
        out.z_index = in.z_index;
        if (in.clip == vt::ViewTransitionClipKind::Circle) {
            out.circle_clip = true;
            out.circle_x = in.circle_x;
            out.circle_y = in.circle_y;
            out.circle_radius = in.circle_r;
        } else if (in.clip == vt::ViewTransitionClipKind::Inset) {
            out.inset_top = in.inset_top;
            out.inset_right = in.inset_right;
            out.inset_bottom = in.inset_bottom;
            out.inset_left = in.inset_left;
        }
        return out;
    };
    gpu::ViewTransitionComposePlan plan;
    plan.old_layer = layer(tree.old_image);
    plan.new_layer = layer(tree.new_image);
    plan.opaque_base = true;
    return plan;
}

void draw_old_scene(gpu::Batched2DRenderer& renderer) {
    renderer.push_rect({0.0f, 0.0f, 160.0f, 100.0f}, rhi::rgba8(24, 40, 88));
    renderer.push_rect({16.0f, 12.0f, 56.0f, 76.0f}, rhi::rgba8(214, 64, 64));
    renderer.push_rect({92.0f, 14.0f, 52.0f, 32.0f}, rhi::rgba8(240, 196, 64));
    renderer.push_rect({112.0f, 62.0f, 32.0f, 24.0f}, rhi::rgba8(96, 200, 120));
}

void draw_new_scene(gpu::Batched2DRenderer& renderer) {
    renderer.push_rect({0.0f, 0.0f, 160.0f, 100.0f}, rhi::rgba8(238, 230, 210));
    renderer.push_rect({88.0f, 14.0f, 56.0f, 72.0f}, rhi::rgba8(48, 156, 92));
    renderer.push_rect({16.0f, 56.0f, 64.0f, 28.0f}, rhi::rgba8(200, 64, 188));
    renderer.push_rect({18.0f, 12.0f, 42.0f, 30.0f}, rhi::rgba8(44, 124, 214));
}

struct Seam {
    rhi::CommandList* commands = nullptr;
    rhi::RenderTarget* target = nullptr;
    rhi::RenderTargetDesc desc;
    static void reopen(void* context) {
        auto* self = static_cast<Seam*>(context);
        self->commands->begin_render_pass(*self->target, self->desc);
    }
};

std::vector<std::uint8_t> render_sheet(Harness& harness) {
    const rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    gpu::OffscreenTargetPoolConfig pool_config;
    pool_config.max_targets = 4;
    pool_config.max_bytes = 4ull * 1024ull * 1024ull;
    gpu::GlassCompositor glass(*harness.device,
                               gpu::GlassPipelines{harness.blur.get(), harness.composite.get()},
                               pool_config, gpu::GlassLimits{});
    gpu::ViewTransitionImages images(glass.pool());
    gpu::ViewTransitionCompositor compositor(glass, images, harness.clip.get());
    if (!expect(compositor.circle_clip_supported(), "the SDF clip pipeline is supported")) {
        return {};
    }
    glass.begin_frame(1, 2, format);
    compositor.begin_frame(1);

    auto sheet = harness.device->create_render_target(target_desc({kWidth, kHeight}));
    auto tile = harness.device->create_render_target(target_desc({kTileW, kTileH}));
    auto old_source = harness.device->create_render_target(target_desc({kTileW, kTileH}));
    auto commands = harness.device->create_command_list();

    gpu::Batched2DConfig config;
    config.enable_aa = false;
    config.golden_mode = true;
    config.frames_in_flight = 2;
    gpu::Batched2DRenderer renderer(*harness.device, *harness.pipeline, *harness.white, config);

    renderer.begin(*commands, *old_source, target_desc({kTileW, kTileH}));
    draw_old_scene(renderer);
    renderer.end();

    if (!expect(images.acquire({kTileW, kTileH}), "the transition acquires its two images") ||
        !expect(compositor.capture_old(*commands, *old_source), "old root image captured")) {
        return {};
    }
    rhi::RenderTarget* new_image = compositor.begin_new_image();
    if (!expect(new_image != nullptr, "the new root image is held")) {
        return {};
    }
    renderer.begin(*commands, *new_image, compositor.new_image_desc());
    draw_new_scene(renderer);
    renderer.end();
    compositor.end_new_image();

    for (std::uint32_t row = 0; row < kRows; ++row) {
        vt::ResolvedViewTransition resolved;
        resolved.effect = kEffects[row];
        resolved.wipe_direction = vt::WipeDirection::Right;
        resolved.origin_x = static_cast<float>(kTileW) * 0.5f;
        resolved.origin_y = static_cast<float>(kTileH) * 0.5f;
        resolved.width = static_cast<float>(kTileW);
        resolved.height = static_cast<float>(kTileH);
        resolved.duration_ms = 200.0f;
        for (std::uint32_t column = 0; column < kColumns; ++column) {
            const vt::ViewTransitionPseudoTree tree =
                vt::sample_view_transition_tree(resolved, kProgress[column]);
            // Clear the tile once, then let the compose seam reopen it with Load so the base and
            // the upper layer accumulate as one frame.
            commands->begin_render_pass(*tile, target_desc({kTileW, kTileH}));
            commands->end_render_pass();
            Seam seam{commands.get(), tile.get(), load_desc({kTileW, kTileH})};
            gpu::GlassCompositor::FrameContext ctx;
            ctx.commands = commands.get();
            ctx.target = tile.get();
            ctx.desc = load_desc({kTileW, kTileH});
            ctx.extent = {kTileW, kTileH};
            ctx.scissor = rhi::Scissor{0, 0, kTileW, kTileH};
            ctx.seam = gpu::GlassCompositor::PassSeam{&seam, &Seam::reopen};
            const auto status = compositor.compose(ctx, to_plan(tree));
            if (!expect(status == gpu::ViewTransitionComposeStatus::Composed,
                        "cell composite recorded")) {
                return {};
            }
            commands->end_render_pass();
            commands->copy_target_region(*tile, rhi::Scissor{0, 0, kTileW, kTileH}, *sheet,
                                         rhi::Offset2D{static_cast<std::int32_t>(column * kTileW),
                                                       static_cast<std::int32_t>(row * kTileH)});
        }
    }
    images.release();
    commands->submit();
    harness.device->wait_idle();
    if (!expect(compositor.captures() == 1 && compositor.composes() == kRows * kColumns,
                "every cell ran the capture and compose path") ||
        !expect(compositor.layer_draws() == 31,
                "draw count: cross-fade 9, circle-reveal 5, wipe 9, slide 8")) {
        return {};
    }
    glass.begin_frame(4, 2, format);
    expect(glass.pool_stats().bytes == 0, "the retired pair's bytes are refunded after rotation");
    return read_target(*harness.device, *sheet);
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool write_file(const char* path, std::string_view bytes) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(out);
}

} // namespace

int main(int argc, char** argv) {
    bool update_goldens = false;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update_goldens = true;
            continue;
        }
        tessera::testing::err() << "view_transition_golden: unknown argument " << argv[index]
                                << "\n";
        return 2;
    }

    Harness harness;
    try {
        rhi::DeviceDesc device_desc;
        device_desc.backend = rhi::Backend::Vulkan;
        device_desc.validation = true;
        harness.device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "view_transition_golden: skipped (no Vulkan device: "
                                << error.what() << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*harness.device);
    if (!info || !info->software()) {
        tessera::testing::out()
            << "view_transition_golden: skipped (no software Vulkan device on this host"
            << (info ? ": " + info->describe() : std::string()) << ")\n";
        return 0;
    }
    tessera::testing::out() << "view_transition_golden: device " << info->describe() << "\n";

    const rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    harness.pipeline = harness.device->create_pipeline(
        tessera::rendering::vulkan::batched2d_pipeline_desc(format));
    harness.blur = harness.device->create_pipeline(
        tessera::rendering::vulkan::glass_blur_pipeline_desc(format, rhi::BlendMode::None));
    harness.composite = harness.device->create_pipeline(
        tessera::rendering::vulkan::glass_blur_pipeline_desc(format, rhi::BlendMode::Alpha));
    try {
        harness.clip = harness.device->create_pipeline(
            tessera::rendering::vulkan::view_transition_pipeline_desc(format));
    } catch (const std::exception& error) {
        tessera::testing::err() << "view_transition_golden: pipeline creation failed: "
                                << error.what() << "\n";
        return 1;
    }
    if (!expect(harness.clip != nullptr && harness.device->supports_second_sampled_target(),
                "this device runs the view-transition SDF composite (RHI 1.27)")) {
        return 1;
    }
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    harness.white = harness.device->create_texture(white_desc);

    const std::vector<std::uint8_t> first = render_sheet(harness);
    const std::vector<std::uint8_t> second = render_sheet(harness);
    if (!expect(!first.empty(), "the contact sheet rendered") ||
        !expect(first == second, "two independent frames are byte-identical")) {
        if (first != second) {
            tessera::testing::err()
                << "view_transition_golden: the composite is not deterministic on this device; "
                   "refusing to pin pixels\n";
        }
        return 1;
    }
    expect(tessera::rendering::vulkan::validation_message_count() == 0,
           "the run produced no validation messages");

    RgbaImage frame;
    frame.width = kWidth;
    frame.height = kHeight;
    frame.rgba = first;

    if (update_goldens) {
        const auto png = tessera::harness::encode_png(frame);
        if (!expect(png.has_value(), "the frame encodes as PNG") ||
            !expect(write_file(TESSERA_VIEW_TRANSITION_GOLDEN_PATH, *png),
                    "the baseline was written")) {
            return 1;
        }
        tessera::testing::out() << "view_transition_golden: wrote "
                                << TESSERA_VIEW_TRANSITION_GOLDEN_PATH << " from "
                                << info->describe() << "\n";
        return failures == 0 ? 0 : 1;
    }

    const std::vector<std::uint8_t> baseline_bytes = read_file(TESSERA_VIEW_TRANSITION_GOLDEN_PATH);
    if (!expect(!baseline_bytes.empty(), "the committed baseline exists")) {
        tessera::testing::err()
            << "view_transition_golden: regenerate it with --update-goldens on a software device\n";
        return 1;
    }
    const auto baseline = tessera::harness::decode_png(baseline_bytes);
    if (!expect(baseline.has_value(), "the committed baseline decodes as PNG") ||
        !expect(baseline->width == kWidth && baseline->height == kHeight,
                "the baseline has the contact sheet's extent")) {
        return 1;
    }
    const ComparePolicy policy{0, 0.0};
    const tessera::harness::CompareResult result =
        tessera::harness::compare_images(CompareMode::Golden, frame, &*baseline, policy);
    if (!expect(result.passed(), "the view-transition sheet is bit-identical to the baseline")) {
        tessera::testing::err() << "view_transition_golden: pixels=" << result.diff.pixels
                                << " mismatched=" << result.diff.mismatched
                                << " max_delta=" << result.diff.max_channel_delta << "\n";
    }
    if (failures != 0) {
        tessera::testing::err() << "view_transition_golden: failed\n";
        return 1;
    }
    tessera::testing::out() << "view_transition_golden: ok\n";
    return 0;
}
