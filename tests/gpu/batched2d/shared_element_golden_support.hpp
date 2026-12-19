// SPDX-License-Identifier: MIT
//
// Support types and helpers for the shared-element lavapipe golden test
// (docs/specs/element-transitions-v1.md sections 4-8, issue #1811): the Vulkan harness, a
// one-cell AppHost/ViewTransitionGpu rig, and the sheet/scene setup shared by every contact-sheet
// row. Kept in a header so the row scenes stay inside the source-size limit.

#pragma once

#include "tessera/app/host.hpp"
#include "tessera/app/view_transition_gpu.hpp"
#include "tessera/hal/appearance.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace shared_element_golden {

namespace rhi = tessera::rendering::rhi;
namespace gpu = tessera::rendering::gpu;
using tessera::app::AppHost;
using tessera::app::HostConfig;
using tessera::app::ViewTransitionGpu;
using tessera::app::ViewTransitionGpuConfig;
using tessera::harness::CompareMode;
using tessera::harness::ComparePolicy;
using tessera::harness::RgbaImage;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

constexpr std::uint32_t kTileW = 160;
constexpr std::uint32_t kTileH = 100;
constexpr std::uint32_t kColumns = 5;
constexpr std::uint32_t kRows = 10;
constexpr std::uint32_t kWidth = kTileW * kColumns;
constexpr std::uint32_t kHeight = kTileH * kRows;
constexpr std::array<float, kColumns> kProgress = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
constexpr const char* kOldBg = "#1a2a52";
constexpr const char* kNewBg = "#e8ddc8";
constexpr const char* kOldCard = "#d64040";
constexpr const char* kNewCard = "#309c5c";

inline int failures = 0;

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "shared_element_golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

struct Harness {
    std::unique_ptr<rhi::Device> device;
    std::unique_ptr<rhi::Pipeline> batched;
    std::unique_ptr<rhi::Pipeline> glass_blur;
    std::unique_ptr<rhi::Pipeline> composite;
    std::unique_ptr<rhi::Pipeline> group_pipeline;
    std::unique_ptr<rhi::Texture> white;
};

inline rhi::RenderTargetDesc sheet_desc() {
    rhi::RenderTargetDesc desc;
    desc.extent = {kWidth, kHeight};
    desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.load_op = rhi::LoadOp::Clear;
    desc.clear_color = rhi::rgba8(0, 0, 0);
    return desc;
}

inline rhi::RenderTargetDesc tile_desc() {
    rhi::RenderTargetDesc desc;
    desc.extent = {kTileW, kTileH};
    desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.load_op = rhi::LoadOp::Clear;
    desc.clear_color = rhi::rgba8(255, 255, 255);
    return desc;
}

struct CellCapture {
    std::vector<std::uint8_t> pixels;
};

inline std::vector<std::uint8_t> read_target(rhi::Device& device, rhi::RenderTarget& target,
                                             std::uint32_t width, std::uint32_t height) {
    const std::size_t bytes = static_cast<std::size_t>(width) * height * 4;
    auto buffer = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto commands = device.create_command_list();
    commands->copy_target_to_buffer(target, *buffer);
    commands->submit();
    std::vector<std::uint8_t> pixels(bytes);
    buffer->read(pixels.data(), pixels.size());
    return pixels;
}

inline const std::uint8_t* pixel_at(const std::vector<std::uint8_t>& pixels, std::uint32_t x,
                                    std::uint32_t y, std::uint32_t width = kTileW) {
    const std::size_t offset = (static_cast<std::size_t>(y) * width + x) * 4;
    return pixels.data() + offset;
}

struct CellRig {
    Node root{1};
    Node* card = nullptr;
    std::unique_ptr<Node> detached;
    std::unique_ptr<Node> added;
    ManualClock clock;
    std::unique_ptr<RuntimeLoop> loop;
    std::unique_ptr<AppHost> host;
    std::unique_ptr<gpu::Batched2DRenderer> renderer;
    std::unique_ptr<tessera::ui::paint::Batched2DSink> sink;
    std::unique_ptr<ViewTransitionGpu> vt;
    std::uint64_t frame_index = 0;
    std::uint64_t tick = 0;

    ~CellRig() = default;
};

inline void render_frame(Harness& harness, CellRig& rig, rhi::RenderTarget& destination,
                         const rhi::RenderTargetDesc& destination_desc, double dt) {
    ++rig.frame_index;
    rig.vt->begin_frame(rig.frame_index);
    (void)rig.host->begin_frame(dt);
    auto commands = rig.vt->has_pending_commands() ? rig.vt->take_pending_commands()
                                                   : harness.device->create_command_list();
    rig.renderer->begin(*commands, destination, destination_desc);
    rig.sink->begin_text_frame();
    tessera::ui::paint::PaintContext context;
    context.device_scale = 1.0f;
    rig.host->paint_scene(*rig.sink, context);
    rig.renderer->end();
    if (rig.host->view_transitions().state() ==
        tessera::ui::animation::ViewTransitionState::Composing) {
        rhi::RenderTargetDesc load = destination_desc;
        load.load_op = rhi::LoadOp::Load;
        (void)rig.vt->compose(*commands, destination, load);
    }
    commands->submit();
    harness.device->wait_idle();
}

inline std::string base_css() {
    return R"(
.card { position: absolute; left: 14px; top: 20px; width: 36px; height: 28px;
        background-color: #d64040; view-transition-name: card; }
.badge { position: absolute; left: 22px; top: 30px; width: 44px; height: 34px;
         background-color: #d64040; view-transition-name: badge; }
.box { position: absolute; left: 10px; top: 10px; width: 60px; height: 80px;
       background-color: #405080; }
.tall { position: absolute; left: 30px; top: 25px; width: 30px; height: 50px;
        background-color: #d64040; view-transition-name: tall;
        view-transition-fit: contain; }
.wide { position: absolute; left: 95px; top: 30px; width: 50px; height: 40px;
        background-color: #309c5c; view-transition-name: tall;
        view-transition-fit: contain; }
.clipcard { position: absolute; left: 10px; top: 20px; width: 30px; height: 30px;
            background-color: #d64040; view-transition-name: moved;
            view-transition-clip: common-ancestor; }
.clipcard-new { position: absolute; left: 50px; top: 30px; width: 80px; height: 30px;
                background-color: #309c5c; view-transition-name: moved;
                view-transition-clip: common-ancestor; }
)";
}

inline HostConfig host_config(
    float width = static_cast<float>(kTileW), float height = static_cast<float>(kTileH),
    float dpi_scale = 1.0f,
    tessera::hal::ColorSchemePreference scheme = tessera::hal::ColorSchemePreference::Unspecified) {
    HostConfig config;
    config.width = width;
    config.height = height;
    config.dpi_scale = dpi_scale;
    config.appearance.color_scheme = scheme;
    if (scheme != tessera::hal::ColorSchemePreference::Unspecified) {
        config.appearance.assumed.color_scheme = 0;
    }
    config.view_transition_max_shared_elements = 8;
    config.view_transition_max_mb = 8;
    config.logger = nullptr;
    return config;
}

inline void init_rig(Harness& harness, CellRig& rig, std::string css = base_css(),
                     HostConfig config = host_config(), bool prepared = false) {
    rig.root.set_inline_style_text("background-color", kOldBg);
    rig.loop = std::make_unique<RuntimeLoop>(rig.clock);
    if (prepared) {
        const tessera::ui::style::PreparedStyleSheet sheet =
            tessera::ui::style::prepare_stylesheet(css);
        rig.host = std::make_unique<AppHost>(rig.root, sheet, *rig.loop, config);
    } else {
        rig.host = std::make_unique<AppHost>(rig.root, compile_stylesheet(css), *rig.loop, config);
    }
    gpu::Batched2DConfig renderer_config;
    renderer_config.enable_aa = false;
    renderer_config.golden_mode = true;
    renderer_config.frames_in_flight = 32;
    gpu::GlassPipelines glass_pipelines;
    glass_pipelines.blur = harness.glass_blur.get();
    glass_pipelines.composite = harness.composite.get();
    rig.renderer = std::make_unique<gpu::Batched2DRenderer>(
        *harness.device, *harness.batched, *harness.white, renderer_config, glass_pipelines);
    rig.sink = std::make_unique<tessera::ui::paint::Batched2DSink>(*rig.renderer, nullptr, nullptr);
    ViewTransitionGpuConfig vt_config;
    vt_config.max_bytes = 8ull * 1024ull * 1024ull;
    vt_config.frames_in_flight = 2;
    vt_config.max_shared_elements = 8;
    vt_config.clear_color = rhi::rgba8(255, 255, 255);
    rig.vt = std::make_unique<ViewTransitionGpu>(*harness.device, *rig.renderer, *rig.sink,
                                                 harness.group_pipeline.get(), vt_config);
    rig.vt->attach(*rig.host, rig.root);
    rig.vt->set_paint_context(nullptr, config.dpi_scale);
}

inline Node& add_node(Node& parent, tessera::ui::NodeId id, const char* kind, const char* cls) {
    Node& node = parent.add_child(std::make_unique<Node>(id));
    node.set_element_kind(kind);
    node.set_class_name(cls);
    return node;
}

// Inline style values are borrowed (Node inline styles store string_views), so callers pass
// persistent literals rather than formatted stack buffers.
inline Node& set_box(Node& node, const char* left, const char* top, const char* width,
                     const char* height, const char* background) {
    (void)node.set_inline_style_text("left", left);
    (void)node.set_inline_style_text("top", top);
    (void)node.set_inline_style_text("width", width);
    (void)node.set_inline_style_text("height", height);
    if (background != nullptr) {
        (void)node.set_inline_style_text("background-color", background);
    }
    node.mark_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render);
    return node;
}

inline tessera::ui::animation::ViewTransitionSpec linear_spec() {
    tessera::ui::animation::ViewTransitionSpec spec;
    spec.duration_ms = 1000.0f;
    spec.easing = tessera::ui::animation::Easing{};
    return spec;
}

inline void update_root_background(CellRig& rig, const char* color) {
    (void)rig.root.set_inline_style_text("background-color", color);
    rig.root.mark_subtree_dirty(Dirty::Style | Dirty::Paint | Dirty::Render);
}

// Rows 7-9 (issue #1811): dark colour-scheme media rules, 2x DPI capture/compose and RTL
// inset-inline-start layout. Kept here so the contact-sheet TU stays inside its line budget.
using FinishCell = std::function<void(std::uint32_t column, std::uint32_t row)>;

inline void run_dark_theme_row(Harness& harness, rhi::RenderTarget& tile_target,
                               const rhi::RenderTargetDesc& tile, const FinishCell& finish_cell) {
    CellRig rig;
    const std::string css =
        base_css() +
        "\n@media (prefers-color-scheme: dark) { .card { background-color: #ff8a3d; } }\n";
    init_rig(harness, rig, css,
             host_config(static_cast<float>(kTileW), static_cast<float>(kTileH), 1.0f,
                         tessera::hal::ColorSchemePreference::Dark),
             true);
    rig.card = &add_node(rig.root, 2, "View", "card");
    update_root_background(rig, "#101a2e");
    render_frame(harness, rig, tile_target, tile, 0.0);
    rig.host->start_view_transition(
        [&]() {
            update_root_background(rig, "#202636");
            set_box(*rig.card, "90px", "42px", "50px", "38px", "#58c08a");
        },
        linear_spec());
    for (std::uint32_t column = 0; column < kColumns; ++column) {
        render_frame(harness, rig, tile_target, tile, column > 0 ? 0.25 : 0.0);
        finish_cell(column, 7);
        const auto pixels = read_target(*harness.device, tile_target, kTileW, kTileH);
        if (column == 0) {
            const std::uint8_t* card = pixel_at(pixels, 32, 34);
            expect(card[0] > 200 && card[1] > 80 && card[1] < 180 && card[2] < 110,
                   "dark media rule colours the old card");
            const std::uint8_t* bg = pixel_at(pixels, 120, 60);
            expect(bg[0] < 70 && bg[2] > 30, "dark old root background");
        } else if (column == 4) {
            const std::uint8_t* card = pixel_at(pixels, 115, 61);
            expect(card[1] > 150 && card[0] < 120, "dark new card at its new rect");
            const std::uint8_t* bg = pixel_at(pixels, 20, 10);
            expect(bg[0] < 80 && bg[2] < 100, "dark new root background");
        }
    }
}

inline void run_dpi_row(Harness& harness, rhi::RenderTarget& tile_target,
                        const rhi::RenderTargetDesc& tile, const FinishCell& finish_cell) {
    CellRig rig;
    const std::string css = R"(
.card { position: absolute; left: 7px; top: 10px; width: 18px; height: 14px;
        background-color: #d64040; view-transition-name: card; }
)";
    init_rig(
        harness, rig, css,
        host_config(static_cast<float>(kTileW) * 0.5f, static_cast<float>(kTileH) * 0.5f, 2.0f));
    rig.card = &add_node(rig.root, 2, "View", "card");
    render_frame(harness, rig, tile_target, tile, 0.0);
    rig.host->start_view_transition(
        [&]() {
            update_root_background(rig, kNewBg);
            set_box(*rig.card, "45px", "21px", "25px", "19px", "#309c5c");
        },
        linear_spec());
    for (std::uint32_t column = 0; column < kColumns; ++column) {
        render_frame(harness, rig, tile_target, tile, column > 0 ? 0.25 : 0.0);
        finish_cell(column, 8);
        const auto pixels = read_target(*harness.device, tile_target, kTileW, kTileH);
        if (column == 0) {
            const std::uint8_t* card = pixel_at(pixels, 32, 34);
            expect(card[0] > 180 && card[1] < 120,
                   "2x DPI old card lands at double physical pixels");
        } else if (column == 4) {
            const std::uint8_t* card = pixel_at(pixels, 115, 61);
            expect(card[1] > 130 && card[0] < 100,
                   "2x DPI new card lands at double physical pixels");
            const std::uint8_t* bg = pixel_at(pixels, 20, 10);
            expect(bg[0] > 200 && bg[1] > 180, "2x DPI new background fills the physical tile");
        }
    }
}

inline void run_rtl_row(Harness& harness, rhi::RenderTarget& tile_target,
                        const rhi::RenderTargetDesc& tile, const FinishCell& finish_cell) {
    CellRig rig;
    const std::string css = R"(
.card { position: absolute; inset-inline-start: 14px; top: 20px; width: 36px; height: 28px;
        background-color: #d64040; view-transition-name: card; }
.card-new { position: absolute; inset-inline-start: 70px; top: 42px; width: 50px; height: 38px;
            background-color: #309c5c; view-transition-name: card; }
)";
    init_rig(harness, rig, css);
    rig.card = &add_node(rig.root, 2, "View", "card");
    (void)rig.root.set_inline_style_text("direction", "rtl");
    rig.root.mark_subtree_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render);
    render_frame(harness, rig, tile_target, tile, 0.0);
    rig.host->start_view_transition(
        [&]() {
            update_root_background(rig, kNewBg);
            rig.card->set_class_name("card-new");
            rig.card->mark_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render);
        },
        linear_spec());
    for (std::uint32_t column = 0; column < kColumns; ++column) {
        render_frame(harness, rig, tile_target, tile, column > 0 ? 0.25 : 0.0);
        finish_cell(column, 9);
        const auto pixels = read_target(*harness.device, tile_target, kTileW, kTileH);
        if (column == 0) {
            const std::uint8_t* card = pixel_at(pixels, 128, 34);
            expect(card[0] > 180 && card[1] < 120,
                   "RTL inset-inline-start places the old card on the right");
            const std::uint8_t* ltr = pixel_at(pixels, 32, 34);
            expect(ltr[0] < 80 && ltr[2] > 60,
                   "RTL leaves the LTR old-card position as background");
        } else if (column == 4) {
            const std::uint8_t* card = pixel_at(pixels, 65, 61);
            expect(card[1] > 130 && card[0] < 100,
                   "RTL inset-inline-start moves the card leftwards");
            const std::uint8_t* right = pixel_at(pixels, 115, 61);
            expect(right[0] > 200 && right[1] > 180, "RTL new card is not at the LTR position");
        }
    }
}

} // namespace shared_element_golden
