// SPDX-License-Identifier: MIT
//
// The window's answer to an OS memory-pressure hint (issue #1859, docs/design/disk-saturation.md):
// its rebuildable GPU memory and free heap pages are released once the scene is settled, without
// presenting a frame, and the next repaint rebuilds the released textures to the same pixels.

#include "tessera/app/window.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#if !defined(TESSERA_TEST_FONT) || !defined(TESSERA_CHECKER_PNG)
#error "TESSERA_TEST_FONT and TESSERA_CHECKER_PNG must point at the repository fixtures"
#endif

namespace {

namespace app = tessera::app;
namespace hal = tessera::hal;
namespace ui = tessera::ui;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_memory_pressure: " << message << "\n";
    }
    return condition;
}

// The driver drains process events only for a window that has a sink.
struct Sink final : app::LifecycleSink {
    std::uint32_t system_events = 0;
    void on_window_lifecycle(const hal::WindowEvent& /*event*/) override {}
    void on_system_events(std::span<const hal::SystemEvent> events) override {
        system_events += static_cast<std::uint32_t>(events.size());
    }
};

void pump(app::WindowHost& host, std::uint32_t iterations) {
    for (std::uint32_t iteration = 0; iteration < iterations; ++iteration) {
        (void)host.pump_once();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

// Pumps until nothing was presented for a while, so an asynchronous image decode has landed too.
void settle(app::WindowHost& host) {
    std::uint32_t quiet = 0;
    for (std::uint32_t attempt = 0; attempt < 600 && quiet < 40; ++attempt) {
        const std::uint32_t before = host.stats().presented;
        pump(host, 1);
        quiet = host.stats().presented == before ? quiet + 1 : 0;
    }
}

} // namespace

int main() {
    std::ifstream in(TESSERA_CHECKER_PNG, std::ios::binary);
    const std::vector<char> png{std::istreambuf_iterator<char>(in),
                                std::istreambuf_iterator<char>()};
    if (!expect(!png.empty(), "the image fixture is missing")) {
        return 1;
    }
    const std::array<ui::assets::AssetEntry, 1> entries{ui::assets::AssetEntry{
        "checker.png", 0, static_cast<std::uint32_t>(png.size()), "image/png"}};
    const ui::assets::AssetBundle bundle(entries, std::as_bytes(std::span(png)));

    ui::Node root(1);
    ui::Node& image = root.add_child(std::make_unique<ui::Node>(2));
    image.set_element_kind("Image");
    ui::PaintData data;
    data.kind = ui::PaintKind::Image;
    data.image_mut().asset = "checker.png";
    image.set_paint_data(std::move(data));

    app::WindowOptions options;
    options.title = "Tessera memory pressure";
    options.width = 240;
    options.height = 240;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.image_assets = &bundle;
    options.runtime.frame_target = tessera::FrameTargetMode::Always;

    Sink sink;
    app::WindowHost host(
        root, ui::style::compile_stylesheet("Image { width: 160px; height: 160px; margin: 20px; }"),
        options);
    if (!host.available()) {
        tessera::testing::out() << "app_window_memory_pressure: skipped (no window backend)\n";
        return 0;
    }
    host.set_lifecycle_sink(&sink);
    // The image decodes off the UI thread: the placeholder presents first, and the arrival must
    // present on its own.
    for (std::uint32_t attempt = 0; attempt < 2000 && host.stats().presented < 2; ++attempt) {
        pump(host, 1);
    }
    if (host.stats().presented == 1) {
        tessera::testing::err()
            << "app_window_memory_pressure: the decoded image never presented\n";
        return 1;
    }
    settle(host);
    const auto before = host.capture_frame_target();
    if (!before.has_value()) {
        tessera::testing::out()
            << "app_window_memory_pressure: skipped (the frame target is not readable)\n";
        return 0;
    }

    bool ok = expect(host.stats().memory_pressure_trims == 0, "nothing is trimmed unasked");
    const std::uint32_t presented = host.stats().presented;
    hal::SystemEvent hint;
    hint.type = hal::OsEventType::MemoryPressure;
    ok = expect(host.platform() != nullptr && host.platform()->inject_system_event(hint),
                "the hint is queued") &&
         ok;
    pump(host, 40);
    ok = expect(sink.system_events == 1, "the sink still receives the hint") && ok;
    ok = expect(host.stats().memory_pressure_trims == 1, "one hint is answered once") && ok;
    ok = expect(host.stats().presented == presented, "releasing memory presents nothing") && ok;

    host.host().request_full_repaint();
    settle(host);
    ok = expect(host.stats().presented > presented, "the repaint presents") && ok;
    const auto after = host.capture_frame_target();
    ok = expect(after.has_value() && after->rgba == before->rgba,
                "the released textures rebuild to the same pixels") &&
         ok;
    if (ok) {
        tessera::testing::out() << "app_window_memory_pressure: passed\n";
    }
    return ok ? 0 : 1;
}
