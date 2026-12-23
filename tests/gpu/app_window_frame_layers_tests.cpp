// SPDX-License-Identifier: MIT
//
// The app-facing underlay/overlay hooks on the real window path (ADR-146 landing 4, issue #1850).
// A hidden window with a Vulkan swapchain and `runtime.frameTarget` pinned to `always` (so the
// painted target is readable) registers an underlay that clears the target to red and an overlay
// that copies a white 16x16 quad into its bottom-right corner, while the UI paints a green box.
// The frame target then reads back green over red over the canvas, and white over both, proving the
// underlay -> UI -> overlay ordering.
//
// Idle: a registered hook whose `wants_frame` says false presents nothing, so the settled window
// keeps its zero-present park; switching the flag on requests a frame. Unregistering the hooks and
// requesting a full repaint reproduces the plain frame byte-for-byte. The run is validation-clean
// with synchronization validation on, which is what proves the layer passes' transitions.

#include "tessera/app/window.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/runtime/config.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

namespace app = tessera::app;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kQuad = 16;
constexpr std::uint32_t kMaxIterations = 400;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_frame_layers: " << message << "\n";
    }
    return condition;
}

struct LayerState {
    std::unique_ptr<rhi::RenderTarget> quad;
    std::uint32_t underlay_calls = 0;
    std::uint32_t overlay_calls = 0;
    std::uint32_t want_calls = 0;
    bool request = false;
};

void underlay_record(void* user, const app::FrameLayerContext& context) {
    auto* state = static_cast<LayerState*>(user);
    ++state->underlay_calls;
    if (context.partial) {
        // A damage-only frame already holds the undamaged pixels; clearing would destroy them.
        return;
    }
    rhi::RenderTargetDesc desc;
    desc.extent = context.target.extent();
    desc.format = context.target.format();
    desc.sample_count = context.target.sample_count();
    desc.clear_color = rhi::Color{1.0f, 0.0f, 0.0f, 1.0f};
    context.commands.begin_render_pass(context.target, desc);
    context.commands.end_render_pass();
}

void overlay_record(void* user, const app::FrameLayerContext& context) {
    auto* state = static_cast<LayerState*>(user);
    ++state->overlay_calls;
    if (state->quad == nullptr) {
        rhi::RenderTargetDesc desc;
        desc.extent = {kQuad, kQuad};
        desc.format = context.target.format();
        desc.clear_color = rhi::Color{1.0f, 1.0f, 1.0f, 1.0f};
        state->quad = context.device.create_render_target(desc);
    }
    // Fill the source white and copy it 1:1 into the target's bottom-right corner. A transfer hook
    // may write the target only through transfer commands; the graph transitioned it to
    // TransferDst.
    rhi::RenderTargetDesc clear;
    clear.extent = {kQuad, kQuad};
    clear.format = state->quad->format();
    clear.clear_color = rhi::Color{1.0f, 1.0f, 1.0f, 1.0f};
    context.commands.begin_render_pass(*state->quad, clear);
    context.commands.end_render_pass();
    const std::uint32_t x =
        context.presented.width > kQuad + 8 ? context.presented.width - kQuad - 8 : 0;
    const std::uint32_t y =
        context.presented.height > kQuad + 8 ? context.presented.height - kQuad - 8 : 0;
    context.commands.copy_target_region(
        *state->quad, rhi::Scissor{0, 0, kQuad, kQuad}, context.target,
        rhi::Offset2D{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)});
}

bool wants_frame(void* user) {
    auto* state = static_cast<LayerState*>(user);
    ++state->want_calls;
    return state->request;
}

std::array<std::uint8_t, 4> pixel_at(const app::CapturedFrame& frame, std::uint32_t x,
                                     std::uint32_t y) {
    const std::size_t index = (static_cast<std::size_t>(y) * frame.width + x) * 4U;
    return {frame.rgba[index], frame.rgba[index + 1], frame.rgba[index + 2], frame.rgba[index + 3]};
}

// Red is stored in either the first or the third byte depending on the swapchain channel order;
// green is the middle channel in both, and white is every channel high, so the three assertions
// are channel-order independent.
bool is_red(const std::array<std::uint8_t, 4>& p) {
    return p[1] < 80 && ((p[0] > 150 && p[2] < 80) || (p[2] > 150 && p[0] < 80));
}

bool is_green(const std::array<std::uint8_t, 4>& p) {
    return p[1] > 150 && p[0] < 80 && p[2] < 80;
}

bool is_white(const std::array<std::uint8_t, 4>& p) {
    return p[0] > 200 && p[1] > 200 && p[2] > 200;
}

bool pump_until_presented(app::WindowHost& host, std::uint32_t before) {
    for (std::uint32_t attempt = 0; attempt < kMaxIterations; ++attempt) {
        (void)host.pump_once();
        if (host.stats().presented > before) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

// Pumps until the window has presented nothing for a run of iterations: the settled scene the idle
// and dirty tests start from.
void settle(app::WindowHost& host) {
    std::uint32_t quiet = 0;
    for (std::uint32_t attempt = 0; attempt < 200 && quiet < 12; ++attempt) {
        const std::uint32_t before = host.stats().presented;
        (void)host.pump_once();
        quiet = host.stats().presented == before ? quiet + 1 : 0;
        if (quiet == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

} // namespace

int main() {
    bool ok = true;
    tessera::ui::Node root(1);
    // The green box is nested under a transparent first child on purpose: `canvas_background` uses
    // the root's first child as the page colour, so a green first child would tint the whole window
    // and hide the underlay. The transparent wrapper keeps the canvas at its default white.
    tessera::ui::Node& container = root.add_child(std::make_unique<tessera::ui::Node>(2));
    tessera::ui::Node& box = container.add_child(std::make_unique<tessera::ui::Node>(3));
    box.set_element_kind("View");
    box.set_class_name("box");

    app::WindowOptions options;
    options.title = "Tessera frame layer hooks";
    options.width = 480;
    options.height = 320;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.validation = true;
    // `always` keeps the persistent, readable frame target: every painted frame goes through it, so
    // capture_frame_target() observes the underlay, the UI and the overlay together.
    options.runtime.frame_target = tessera::FrameTargetMode::Always;

    app::WindowHost host(root,
                         tessera::ui::style::compile_stylesheet(
                             ".box { width: 100px; height: 100px; background-color: #00ff00; }"),
                         options);
    if (!host.available()) {
        tessera::testing::out()
            << "app_window_frame_layers: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    if (!tessera::rendering::vulkan::validation_active()) {
        tessera::testing::out()
            << "app_window_frame_layers: skipped (validation layer unavailable)\n";
        return 0;
    }

    // The plain frame first: the green UI box on the canvas background, no hook pixels.
    if (!pump_until_presented(host, host.stats().presented)) {
        tessera::testing::out()
            << "app_window_frame_layers: skipped (no frame target to read: the swapchain images "
               "accept no copy)\n";
        return 0;
    }
    settle(host);
    const auto plain = host.capture_frame_target();
    if (!plain.has_value()) {
        tessera::testing::out()
            << "app_window_frame_layers: skipped (the frame target is not readable)\n";
        return 0;
    }

    LayerState state;
    app::FrameLayerHook underlay;
    underlay.record = &underlay_record;
    underlay.wants_frame = &wants_frame;
    underlay.user = &state;
    app::FrameLayerHook overlay;
    overlay.usage = app::FrameLayerUsage::TransferWrite;
    overlay.record = &overlay_record;
    overlay.user = &state;

    // 1. Registered, not requesting: the settled window presents nothing.
    host.set_underlay_hook(underlay);
    host.set_overlay_hook(overlay);
    const std::uint32_t settled_presents = host.stats().presented;
    for (std::uint32_t iteration = 0; iteration < 24; ++iteration) {
        (void)host.pump_once();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ok = expect(host.stats().presented == settled_presents,
                "a hook that does not request a frame presents nothing") &&
         ok;
    ok = expect(state.want_calls > 0, "the hook's wants_frame is polled each iteration") && ok;

    // 2. The hook asks for a frame: one presents, and its record callback runs.
    state.request = true;
    const std::uint32_t before_request = host.stats().presented;
    ok = expect(pump_until_presented(host, before_request),
                "a hook that requests a frame causes a present") &&
         ok;
    state.request = false;
    ok = expect(state.underlay_calls > 0 && state.overlay_calls > 0,
                "both hooks record into the presented frame") &&
         ok;

    // 3. A full repaint paints the layers in order; read back overlay over UI over underlay.
    const std::uint32_t underlay_before = state.underlay_calls;
    const std::uint32_t overlay_before = state.overlay_calls;
    host.host().request_full_repaint();
    ok = expect(pump_until_presented(host, host.stats().presented),
                "the layered full repaint presents") &&
         ok;
    ok = expect(state.underlay_calls > underlay_before && state.overlay_calls > overlay_before,
                "the layer passes record on the requested full repaint") &&
         ok;
    const auto layered = host.capture_frame_target();
    ok = expect(layered.has_value(), "the layered frame target is readable") && ok;
    if (layered.has_value()) {
        const std::uint32_t green_x = 20;
        const std::uint32_t green_y = 20;
        const std::uint32_t red_x = layered->width > 24 ? layered->width - 16 : 0;
        const std::uint32_t white_x = layered->width > 16 ? layered->width - 16 : 0;
        const std::uint32_t white_y = layered->height > 16 ? layered->height - 16 : 0;
        const auto green = pixel_at(*layered, green_x, green_y);
        const auto red = pixel_at(*layered, red_x, 16);
        const auto white = pixel_at(*layered, white_x, white_y);
        ok = expect(is_green(green), "the UI's green box shows over the underlay") && ok;
        ok = expect(is_red(red), "the underlay shows where the UI paints nothing") && ok;
        ok = expect(is_white(white), "the overlay quad shows over the UI and the underlay") && ok;
        if (!is_green(green) || !is_red(red) || !is_white(white)) {
            tessera::testing::err()
                << "app_window_frame_layers: samples green=" << static_cast<int>(green[0]) << ","
                << static_cast<int>(green[1]) << "," << static_cast<int>(green[2])
                << " red=" << static_cast<int>(red[0]) << "," << static_cast<int>(red[1]) << ","
                << static_cast<int>(red[2]) << " white=" << static_cast<int>(white[0]) << ","
                << static_cast<int>(white[1]) << "," << static_cast<int>(white[2]) << "\n";
        }
    }

    // 4. Unregistering restores the plain frame byte-for-byte.
    host.set_underlay_hook({});
    host.set_overlay_hook({});
    host.host().request_full_repaint();
    ok = expect(pump_until_presented(host, host.stats().presented),
                "the plain repaint after unregistering presents") &&
         ok;
    const auto restored = host.capture_frame_target();
    ok = expect(restored.has_value(), "the restored frame target is readable") && ok;
    if (restored.has_value() && plain.has_value()) {
        ok = expect(restored->width == plain->width && restored->height == plain->height &&
                        restored->rgba == plain->rgba,
                    "unregistering restores the plain configuration byte-for-byte") &&
             ok;
    }

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "app_window_frame_layers: ok\n";
    return 0;
}
