// SPDX-License-Identifier: MIT
//
// A resized window repaints in full: the swapchain behind it is recreated, so its images are
// undefined and a damage-clipped frame would leave stale or uninitialised regions on screen (the
// half white / half black window of a drag resize). Drives a hidden window through the
// deterministic WindowHost::pump_once() seam with metrics snapshots of a new size, and proves each
// size change presents exactly one full-repaint frame and a settled window then presents nothing.
// Skips when the platform has no window backend or presentation surface.

#include "tessera/app/host.hpp"
#include "tessera/app/window.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::app::WindowHost;
using tessera::hal::WindowMetrics;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_resize: " << message << "\n";
    }
    return condition;
}

bool pump_until_presented(WindowHost& host) {
    for (int attempt = 0; attempt < 200; ++attempt) {
        if (host.pump_once()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

WindowMetrics resized(WindowHost& host, std::uint32_t width, std::uint32_t height) {
    (void)host;
    WindowMetrics metrics;
    metrics.logical_width = width;
    metrics.logical_height = height;
    metrics.physical_width = width;
    metrics.physical_height = height;
    metrics.dpi_scale = 1.0f;
    metrics.focused = true;
    return metrics;
}

} // namespace

int main() {
    tessera::ui::Node root(1);
    auto label_ptr = std::make_unique<tessera::ui::Node>(2);
    tessera::ui::Node& label = root.add_child(std::move(label_ptr));
    label.set_element_kind("Text");
    tessera::ui::PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    data.text = "Resize";
    label.set_paint_data(std::move(data));

    tessera::app::WindowOptions options;
    options.title = "Tessera resize repaint";
    options.width = 320;
    options.height = 200;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;

    WindowHost host(root, tessera::ui::style::compile_stylesheet("Text { font-size: 16px; }"),
                    options);
    if (!host.available()) {
        tessera::testing::out()
            << "app_window_resize: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    const tessera::app::WindowFrameStats& stats = host.stats();
    if (!expect(pump_until_presented(host), "a fresh host presents its first frame")) {
        return 1;
    }

    // Every size change, growing or shrinking, repaints the whole target on the recreated images.
    const std::uint32_t sizes[][2] = {{480, 300}, {200, 120}, {640, 400}};
    for (const auto& size : sizes) {
        const std::uint32_t presented = stats.presented;
        const std::uint32_t full = stats.full_repaints;
        host.apply_metrics(resized(host, size[0], size[1]));
        if (!expect(pump_until_presented(host), "a size change presents a frame") ||
            !expect(stats.presented == presented + 1, "a size change presents exactly one frame") ||
            !expect(stats.full_repaints == full + 1, "the resized frame is a full repaint") ||
            !expect(host.host().last_render().full_redraw,
                    "the pipeline planned a full redraw after the resize")) {
            return 2;
        }
        // Idle rule: once the resize settled, nothing presents.
        if (!expect(!host.pump_once(), "a settled window presents nothing after a resize") ||
            !expect(stats.presented == presented + 1, "no extra present at rest")) {
            return 3;
        }
    }

    // A window sized to nothing (not minimized) pauses instead of throwing from the zero-sized
    // relayout or touching a zero swapchain extent (the notes crash on a tiny window). Degenerate
    // snapshots in every shape must neither throw nor present; the next real size repaints in full.
    const std::uint32_t tiny[][2] = {{0, 0},   {1, 1},   {0, 200}, {200, 0},
                                     {1, 500}, {500, 1}, {3, 2}};
    for (const auto& size : tiny) {
        try {
            host.apply_metrics(resized(host, size[0], size[1]));
            (void)host.pump_once();
        } catch (...) {
            tessera::testing::err() << "app_window_resize: a tiny window threw\n";
            return 4;
        }
    }
    host.apply_metrics(resized(host, 0, 0));
    const std::uint32_t presented_at_zero = stats.presented;
    for (int i = 0; i < 5; ++i) {
        if (!expect(!host.pump_once(), "a zero-area window presents nothing")) {
            return 5;
        }
    }
    if (!expect(stats.presented == presented_at_zero, "no present while the area is zero")) {
        return 6;
    }
    // A high-DPI window whose logical size rounds to zero is a zero area too.
    WindowMetrics high_dpi = resized(host, 1, 1);
    high_dpi.logical_width = 0;
    high_dpi.dpi_scale = 2.0f;
    host.apply_metrics(high_dpi);
    if (!expect(!host.pump_once(), "a zero-logical window presents nothing")) {
        return 7;
    }
    // The live-resize path (the modal drag loop and its timer) must follow the same rules: a
    // zero-area window presents nothing from it, and a held static window presents nothing from
    // timer ticks.
    host.apply_metrics(resized(host, 0, 0));
    const std::uint32_t live_zero = stats.presented;
    for (int i = 0; i < 3; ++i) {
        host.pump_live_frame();
    }
    if (!expect(stats.presented == live_zero, "the live path presents nothing at zero area")) {
        return 9;
    }
    const std::uint32_t before_restore = stats.full_repaints;
    host.apply_metrics(resized(host, 400, 260));
    if (!expect(pump_until_presented(host), "the first real size after a zero area presents") ||
        !expect(stats.full_repaints > before_restore, "and repaints in full")) {
        return 8;
    }
    // Timer ticks of a held drag: nothing is dirty, so the live path presents nothing.
    const std::uint32_t held = stats.presented;
    for (int i = 0; i < 5; ++i) {
        host.pump_live_frame();
    }
    if (!expect(stats.presented == held, "held-drag timer ticks present nothing when static")) {
        return 10;
    }
    // A size change seen by the live path presents once at the new size, then settles.
    host.apply_metrics(resized(host, 520, 330));
    host.pump_live_frame();
    if (!expect(stats.presented == held + 1, "a live frame after a size change presents once")) {
        return 11;
    }
    host.pump_live_frame();
    if (!expect(stats.presented == held + 1, "and the next timer tick presents nothing")) {
        return 12;
    }

    tessera::testing::out() << "app_window_resize: ok\n";
    return 0;
}
