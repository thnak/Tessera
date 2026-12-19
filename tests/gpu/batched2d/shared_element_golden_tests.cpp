// SPDX-License-Identifier: MIT
//
// Lavapipe golden and headless assertions for shared-element view transitions (ADR-139,
// docs/specs/element-transitions-v1.md sections 4-8, issue #1811). A 5-column contact sheet at
// progress 0, 0.25, 0.5, 0.75 and 1.0 for paired move, only-old, only-new, fit-contain,
// common-ancestor clip, a developer ::view-transition-group override, a developer @keyframes
// override sampled per frame, and dark-theme, 2x-DPI and RTL variants. Every cell runs through the
// real AppHost begin_frame lifecycle and ViewTransitionGpu capture/compose path.

#include "tessera/app/host.hpp"
#include "tessera/app/view_transition_gpu.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/glass_blur_pipeline.hpp"
#include "tessera/rendering/vulkan/shared_element_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_SHARED_ELEMENT_GOLDEN_PATH
#error "TESSERA_SHARED_ELEMENT_GOLDEN_PATH must point at the committed baseline PNG"
#endif

#include "shared_element_golden_support.hpp"

using namespace shared_element_golden;

int main(int argc, char** argv) {
    bool update_goldens = false;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update_goldens = true;
            continue;
        }
        tessera::testing::err() << "shared_element_golden: unknown argument " << argv[index]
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
        tessera::testing::out() << "shared_element_golden: skipped (no Vulkan device: "
                                << error.what() << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*harness.device);
    if (!info || !info->software()) {
        tessera::testing::out()
            << "shared_element_golden: skipped (no software Vulkan device on this host"
            << (info ? ": " + info->describe() : std::string()) << ")\n";
        return 0;
    }
    tessera::testing::out() << "shared_element_golden: device " << info->describe() << "\n";
    const rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    harness.batched = harness.device->create_pipeline(
        tessera::rendering::vulkan::batched2d_pipeline_desc(format));
    harness.glass_blur = harness.device->create_pipeline(
        tessera::rendering::vulkan::glass_blur_pipeline_desc(format, rhi::BlendMode::None));
    harness.composite = harness.device->create_pipeline(
        tessera::rendering::vulkan::glass_blur_pipeline_desc(format, rhi::BlendMode::Alpha));
    harness.group_pipeline = harness.device->create_pipeline(
        tessera::rendering::vulkan::shared_element_group_pipeline_desc(format));
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    harness.white = harness.device->create_texture(white_desc);

    if (!expect(harness.device->supports_second_sampled_target(),
                "the device runs the two-sampled-target compositor")) {
        return 1;
    }

    const rhi::RenderTargetDesc tile = tile_desc();
    auto sheet = harness.device->create_render_target(sheet_desc());
    auto tile_target = harness.device->create_render_target(tile);

    auto finish_cell = [&](std::uint32_t column, std::uint32_t row) {
        auto commands = harness.device->create_command_list();
        commands->copy_target_region(*tile_target, rhi::Scissor{0, 0, kTileW, kTileH}, *sheet,
                                     rhi::Offset2D{static_cast<std::int32_t>(column * kTileW),
                                                   static_cast<std::int32_t>(row * kTileH)});
        commands->submit();
        harness.device->wait_idle();
    };

    // --- Row 0: paired move (fill) ------------------------------------------------------------
    {
        CellRig rig;
        init_rig(harness, rig);
        rig.card = &add_node(rig.root, 2, "View", "card");
        render_frame(harness, rig, *tile_target, tile, 0.0);
        rig.host->start_view_transition(
            [&]() {
                update_root_background(rig, kNewBg);
                set_box(*rig.card, "90px", "42px", "50px", "38px", kNewCard);
            },
            linear_spec());
        for (std::uint32_t column = 0; column < kColumns; ++column) {
            if (column > 0) {
                render_frame(harness, rig, *tile_target, tile, 0.25);
            } else {
                render_frame(harness, rig, *tile_target, tile, 0.0);
            }
            finish_cell(column, 0);
            if (column == 0) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                const std::uint8_t* center = pixel_at(pixels, 32, 34);
                expect(center[0] > 180 && center[1] < 120 && center[2] < 120,
                       "paired progress 0 shows the old card at its old rect");
                const std::uint8_t* corner = pixel_at(pixels, 120, 60);
                expect(corner[0] < 80 && corner[1] < 100 && corner[2] > 60,
                       "paired progress 0 keeps the old background");
            }
            if (column == 4) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                const std::uint8_t* center = pixel_at(pixels, 115, 61);
                expect(center[1] > 130 && center[0] < 100,
                       "paired progress 1 shows the new card at its new rect");
                const std::uint8_t* bg = pixel_at(pixels, 20, 10);
                expect(bg[0] > 200 && bg[1] > 180 && bg[2] > 160,
                       "paired progress 1 shows the new background");
            }
        }
        render_frame(harness, rig, *tile_target, tile, 0.25);
        expect(rig.host->view_transitions().state() ==
                   tessera::ui::animation::ViewTransitionState::Idle,
               "paired transition completes after progress 1");
    }

    // --- Row 1: only-old (named card disappears) ----------------------------------------------
    {
        CellRig rig;
        init_rig(harness, rig);
        rig.card = &add_node(rig.root, 2, "View", "badge");
        render_frame(harness, rig, *tile_target, tile, 0.0);
        rig.host->start_view_transition(
            [&]() {
                update_root_background(rig, kNewBg);
                rig.detached = rig.root.remove_child(*rig.card);
                rig.root.mark_subtree_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint |
                                            Dirty::Render);
            },
            linear_spec());
        for (std::uint32_t column = 0; column < kColumns; ++column) {
            render_frame(harness, rig, *tile_target, tile, column > 0 ? 0.25 : 0.0);
            finish_cell(column, 1);
            if (column == 0) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                const std::uint8_t* center = pixel_at(pixels, 44, 47);
                expect(center[0] > 180 && center[1] < 120,
                       "only-old progress 0 shows the old card before it fades");
            }
            if (column == 4) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                const std::uint8_t* center = pixel_at(pixels, 44, 47);
                expect(center[0] > 200 && center[1] > 180 && center[2] > 160,
                       "only-old progress 1 leaves only the new background");
            }
        }
    }

    // --- Row 2: only-new (named card appears) -------------------------------------------------
    {
        CellRig rig;
        init_rig(harness, rig);
        render_frame(harness, rig, *tile_target, tile, 0.0);
        rig.host->start_view_transition(
            [&]() {
                update_root_background(rig, kNewBg);
                auto child = std::make_unique<Node>(2);
                child->set_element_kind("View");
                child->set_class_name("card");
                child->set_inline_style_text("left", "70px");
                child->set_inline_style_text("top", "35px");
                child->set_inline_style_text("width", "48px");
                child->set_inline_style_text("height", "36px");
                child->set_inline_style_text("background-color", kNewCard);
                rig.card = &rig.root.add_child(std::move(child));
                rig.root.mark_subtree_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint |
                                            Dirty::Render);
            },
            linear_spec());
        for (std::uint32_t column = 0; column < kColumns; ++column) {
            render_frame(harness, rig, *tile_target, tile, column > 0 ? 0.25 : 0.0);
            finish_cell(column, 2);
            if (column == 0) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                const std::uint8_t* p = pixel_at(pixels, 94, 53);
                expect(p[0] < 80 && p[1] < 100 && p[2] > 60,
                       "only-new progress 0 shows the old background only");
            }
            if (column == 4) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                const std::uint8_t* p = pixel_at(pixels, 94, 53);
                expect(p[1] > 130 && p[0] < 100, "only-new progress 1 shows the new card");
            }
        }
    }

    // --- Row 3: fit contain -------------------------------------------------------------------
    {
        CellRig rig;
        init_rig(harness, rig);
        rig.card = &add_node(rig.root, 2, "View", "tall");
        render_frame(harness, rig, *tile_target, tile, 0.0);
        rig.host->start_view_transition(
            [&]() {
                update_root_background(rig, kNewBg);
                rig.card->set_class_name("wide");
                rig.card->mark_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render);
                set_box(*rig.card, "95px", "30px", "50px", "40px", kNewCard);
            },
            linear_spec());
        for (std::uint32_t column = 0; column < kColumns; ++column) {
            render_frame(harness, rig, *tile_target, tile, column > 0 ? 0.25 : 0.0);
            finish_cell(column, 3);
            if (column == 4) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                // contain: the 50x40 snapshot (aspect 1.25) sits centered in the 50x40 box; a
                // 50x40 box matches exactly, so check the old tall aspect at progress 0 instead.
                const std::uint8_t* center = pixel_at(pixels, 120, 50);
                expect(center[1] > 130 && center[0] < 100, "fit row progress 1 shows the new card");
            }
            if (column == 0) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                const std::uint8_t* center = pixel_at(pixels, 45, 50);
                expect(center[0] > 180 && center[1] < 120,
                       "fit row progress 0 shows the old tall card");
            }
        }
    }

    // --- Row 4: common-ancestor clip ----------------------------------------------------------
    {
        CellRig rig;
        init_rig(harness, rig);
        Node& box = add_node(rig.root, 3, "View", "box");
        Node& card = add_node(box, 2, "View", "clipcard");
        rig.card = &card;
        render_frame(harness, rig, *tile_target, tile, 0.0);
        rig.host->start_view_transition(
            [&]() {
                update_root_background(rig, kNewBg);
                card.set_class_name("clipcard-new");
                card.mark_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render);
                set_box(card, "50px", "30px", "80px", "30px", kNewCard);
            },
            linear_spec());
        for (std::uint32_t column = 0; column < kColumns; ++column) {
            render_frame(harness, rig, *tile_target, tile, column > 0 ? 0.25 : 0.0);
            finish_cell(column, 4);
            if (column == 4) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                // The card's new rect starts at x=60 and extends to x=140; the persistent box
                // ancestor ends at x=70, so x=65 is card and x=100 is clipped away.
                const std::uint8_t* inside = pixel_at(pixels, 65, 55);
                expect(inside[1] > 120, "clip row keeps the part inside the common ancestor");
                const std::uint8_t* clipped = pixel_at(pixels, 100, 55);
                expect(clipped[0] > 200 && clipped[1] > 180,
                       "clip row removes the part outside the common ancestor");
            }
        }
    }

    // --- Row 5: developer ::view-transition-group(card) opacity override -----------------------
    {
        CellRig rig;
        init_rig(harness, rig,
                 std::string(base_css()) + "\n::view-transition-group(card) { opacity: 0.5; }\n");
        rig.card = &add_node(rig.root, 2, "View", "card");
        render_frame(harness, rig, *tile_target, tile, 0.0);
        rig.host->start_view_transition(
            [&]() {
                update_root_background(rig, kNewBg);
                set_box(*rig.card, "90px", "42px", "50px", "38px", kNewCard);
            },
            linear_spec());
        for (std::uint32_t column = 0; column < kColumns; ++column) {
            render_frame(harness, rig, *tile_target, tile, column > 0 ? 0.25 : 0.0);
            finish_cell(column, 5);
            if (column == 0) {
                const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
                const std::uint8_t* center = pixel_at(pixels, 32, 34);
                // 0.5 group opacity over the dark-blue old root: red mixed with blue, so green
                // stays low but blue is visible (unlike the opaque old card in row 0).
                expect(center[0] > 80 && center[0] < 200 && center[2] > 60,
                       "the developer group opacity override blends the moving group");
            }
        }
    }

    // --- Row 6: developer @keyframes override sampled on the transition clock ------------------
    {
        CellRig rig;
        init_rig(harness, rig,
                 std::string(base_css()) +
                     "\n::view-transition-group(card) { animation: fade var(--vt-duration) linear "
                     "both; }\n"
                     "@keyframes fade { from { opacity: 0; } to { opacity: 1; } }\n");
        rig.card = &add_node(rig.root, 2, "View", "card");
        render_frame(harness, rig, *tile_target, tile, 0.0);
        rig.host->start_view_transition(
            [&]() {
                update_root_background(rig, kNewBg);
                set_box(*rig.card, "90px", "42px", "50px", "38px", kNewCard);
            },
            linear_spec());
        for (std::uint32_t column = 0; column < kColumns; ++column) {
            render_frame(harness, rig, *tile_target, tile, column > 0 ? 0.25 : 0.0);
            finish_cell(column, 6);
            const auto pixels = read_target(*harness.device, *tile_target, kTileW, kTileH);
            const std::uint8_t* center = pixel_at(pixels, 32, 34);
            if (column == 0) {
                // Group opacity 0 hides both snapshots, leaving the old root background.
                expect(center[0] < 80 && center[1] < 80 && center[2] > 60,
                       "the fading group starts invisible at progress 0");
            } else if (column == 2) {
                // Half way the moving group box sits around x=50..95: a translucent card mixes
                // into the root crossfade, so its blue is lower than the bare background there.
                const std::uint8_t* background = pixel_at(pixels, 20, 10);
                const std::uint8_t* card = pixel_at(pixels, 70, 50);
                expect(card[1] < background[1] && card[2] < background[2],
                       "the fading group blends at half time");
            } else if (column == 4) {
                const std::uint8_t* final_card = pixel_at(pixels, 115, 61);
                expect(final_card[1] > 130 && final_card[0] < 100,
                       "the fading group reaches full opacity at the last tick");
            }
        }
    }

    // --- Rows 7-9: dark theme, 2x DPI and RTL variants -----------------------------------------
    run_dark_theme_row(harness, *tile_target, tile,
                       [&](std::uint32_t column, std::uint32_t row) { finish_cell(column, row); });
    run_dpi_row(harness, *tile_target, tile,
                [&](std::uint32_t column, std::uint32_t row) { finish_cell(column, row); });
    run_rtl_row(harness, *tile_target, tile,
                [&](std::uint32_t column, std::uint32_t row) { finish_cell(column, row); });

    expect(tessera::rendering::vulkan::validation_message_count() == 0,
           "the run produced no validation messages");

    RgbaImage frame;
    frame.width = kWidth;
    frame.height = kHeight;
    frame.rgba = read_target(*harness.device, *sheet, kWidth, kHeight);
    if (update_goldens) {
        const auto png = tessera::harness::encode_png(frame);
        if (!expect(png.has_value(), "the frame encodes as PNG") ||
            !expect(
                [&] {
                    std::ofstream out(TESSERA_SHARED_ELEMENT_GOLDEN_PATH, std::ios::binary);
                    if (!out) {
                        return false;
                    }
                    out.write(reinterpret_cast<const char*>(png->data()),
                              static_cast<std::streamsize>(png->size()));
                    return static_cast<bool>(out);
                }(),
                "the baseline was written")) {
            return 1;
        }
        tessera::testing::out() << "shared_element_golden: wrote "
                                << TESSERA_SHARED_ELEMENT_GOLDEN_PATH << "\n";
        return failures == 0 ? 0 : 1;
    }

    std::ifstream in(TESSERA_SHARED_ELEMENT_GOLDEN_PATH, std::ios::binary);
    if (!expect(static_cast<bool>(in), "the committed baseline exists")) {
        return 1;
    }
    const std::vector<std::uint8_t> baseline_bytes{std::istreambuf_iterator<char>(in),
                                                   std::istreambuf_iterator<char>()};
    const auto baseline = tessera::harness::decode_png(baseline_bytes);
    if (!expect(baseline.has_value(), "the committed baseline decodes as PNG") ||
        !expect(baseline->width == kWidth && baseline->height == kHeight,
                "the baseline has the contact sheet's extent")) {
        return 1;
    }
    const ComparePolicy policy{0, 0.0};
    const tessera::harness::CompareResult result =
        tessera::harness::compare_images(CompareMode::Golden, frame, &*baseline, policy);
    if (!expect(result.passed(), "the shared-element sheet is bit-identical to the baseline")) {
        tessera::testing::err() << "shared_element_golden: pixels=" << result.diff.pixels
                                << " mismatched=" << result.diff.mismatched
                                << " max_delta=" << result.diff.max_channel_delta << "\n";
    }
    if (failures != 0) {
        tessera::testing::err() << "shared_element_golden: failed\n";
        return 1;
    }
    tessera::testing::out() << "shared_element_golden: ok\n";
    return 0;
}
