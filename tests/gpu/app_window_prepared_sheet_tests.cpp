// SPDX-License-Identifier: MIT
//
// The re-resolvable sheet forms (issue #1251): a `PreparedStyleSheet` handed to `WindowHost` or
// `capture_frame` resolves `@media` against the window/capture rectangle and re-resolves when a
// resize crosses the breakpoint, where a `CompiledStyleSheet` froze the default 1280x720 answer.
// The probe is a full-bleed box whose background flips at 760px, so the answer is a pixel color in
// every capture and through `AppHost::styles()` in the window. Skips without a Vulkan device or a
// presentation surface (the established behavior of the app-window tests).

#include "tessera/app/host.hpp"
#include "tessera/app/window.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::CompiledStyleSheet;
using tessera::ui::style::prepare_stylesheet;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_prepared_sheet: " << message << "\n";
        ++failures;
    }
    return condition;
}

// Wide: green #00ff00. Under 760px wide: red #ff0000. The default 1280x720 context the historical
// bug froze is wider than the breakpoint, so a frozen compiled sheet always answers green.
constexpr const char* kCss = ".probe { width: 100%; height: 100%; background-color: #00ff00; }\n"
                             "@media (max-width: 760px) { .probe { background-color: #ff0000; } }";

struct Scene {
    Scene() {
        root.set_element_kind("View");
        auto probe_ptr = std::make_unique<Node>(2);
        probe = &root.add_child(std::move(probe_ptr));
        probe->set_element_kind("View");
        probe->set_class_name("probe");
    }

    Node root{1};
    Node* probe = nullptr;
};

tessera::app::CaptureOptions capture_options(std::uint32_t width) {
    tessera::app::CaptureOptions options;
    options.width = width;
    options.height = 200;
    options.font_path = TESSERA_TEST_FONT;
    return options;
}

// The probe's painted center: the `.rgba` layout is tightly packed RGBA8, origin top-left.
bool center_is(const tessera::app::CapturedFrame& frame, std::uint8_t r, std::uint8_t g,
               std::uint8_t b) {
    const std::size_t x = frame.width / 2;
    const std::size_t y = frame.height / 2;
    const std::size_t offset = (y * static_cast<std::size_t>(frame.width) + x) * 4;
    return frame.rgba[offset] == r && frame.rgba[offset + 1] == g && frame.rgba[offset + 2] == b &&
           frame.rgba[offset + 3] == 255;
}

std::string computed_background(tessera::app::AppHost& host, const Node& node) {
    const tessera::ui::style::ComputedStyle style = host.styles().compute(node);
    const auto value = style.find("background-color");
    return value == nullptr ? std::string{} : std::string(*value);
}

bool pump_until_presented(tessera::app::WindowHost& host) {
    for (int attempt = 0; attempt < 200; ++attempt) {
        if (host.pump_once()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

tessera::hal::WindowMetrics resized(std::uint32_t width, std::uint32_t height) {
    tessera::hal::WindowMetrics metrics;
    metrics.logical_width = width;
    metrics.logical_height = height;
    metrics.physical_width = width;
    metrics.physical_height = height;
    metrics.dpi_scale = 1.0f;
    metrics.focused = true;
    return metrics;
}

// (b) capture_frame with a PreparedStyleSheet resolves @media against the capture size, and the
// compiled form keeps proving the freeze it always had.
void capture_resolves_against_the_capture_size() {
    Scene scene;
    const auto prepared = prepare_stylesheet(kCss);

    const auto narrow = tessera::app::capture_frame(scene.root, prepared, capture_options(420));
    if (!expect(narrow.has_value(), "the narrow prepared capture runs")) {
        return;
    }
    expect(center_is(*narrow, 255, 0, 0), "a 420px capture resolves the narrow rule (red)");

    const auto wide = tessera::app::capture_frame(scene.root, prepared, capture_options(1000));
    if (!expect(wide.has_value(), "the wide prepared capture runs")) {
        return;
    }
    expect(center_is(*wide, 0, 255, 0), "a 1000px capture resolves the wide rule (green)");

    // The CSS-text form prepares and resolves in one call, against the same capture size.
    const auto from_css = tessera::app::capture_frame(scene.root, kCss, capture_options(420));
    if (!expect(from_css.has_value(), "the narrow CSS-text capture runs")) {
        return;
    }
    expect(center_is(*from_css, 255, 0, 0), "the CSS-text capture resolves the narrow rule");

    // The historical behavior, kept on purpose: a compiled sheet froze the default 1280x720
    // context, so at 420px wide it still paints the wide answer.
    const auto frozen =
        tessera::app::capture_frame(scene.root, compile_stylesheet(kCss), capture_options(420));
    if (!expect(frozen.has_value(), "the frozen compiled capture runs")) {
        return;
    }
    expect(center_is(*frozen, 0, 255, 0),
           "a compiled sheet keeps the frozen wide answer at a narrow capture");
}

// (b.2) a sequence frame resolves the same way, per frame.
void sequence_resolves_against_the_capture_size() {
    Scene scene;
    const auto prepared = prepare_stylesheet(kCss);
    bool saw_red = false;
    const auto produced =
        tessera::app::capture_sequence(scene.root, prepared, capture_options(420), 2, 1.0 / 30.0,
                                       nullptr, [&](const tessera::app::CapturedFrame& frame) {
                                           saw_red = saw_red || center_is(frame, 255, 0, 0);
                                       });
    expect(produced.has_value() && *produced == 2, "the prepared sequence yields its frames");
    expect(saw_red, "a sequence frame at 420px wide resolves the narrow rule");
}

// (a) a WindowHost built from a PreparedStyleSheet switches the rule when the window is resized
// across the breakpoint (and stays put inside one side), through apply_metrics/pump_once.
void window_reresolves_on_a_breakpoint_crossing() {
    Scene scene;
    const auto prepared = prepare_stylesheet(kCss);

    tessera::app::WindowOptions options;
    options.title = "Tessera prepared sheet";
    options.width = 1000;
    options.height = 400;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;

    tessera::app::WindowHost host(scene.root, prepared, options);
    if (!host.available()) {
        // No presentation surface on this lane (the app_window_resize skip): the window half
        // cannot run here, and treating it as a failure would fail every headless lane.
        tessera::testing::out()
            << "app_window_prepared_sheet: window half skipped (no presentation surface)\n";
        return;
    }
    if (!expect(pump_until_presented(host), "the prepared window presents its first frame")) {
        return;
    }
    tessera::app::AppHost& app_host = host.host();
    const std::uint64_t created = app_host.cascade_generation();
    expect(computed_background(app_host, *scene.probe) == "rgb(0, 255, 0)",
           "the wide window resolves the base rule");

    // A resize inside the wide side re-lays out without re-resolving.
    host.apply_metrics(resized(1040, 400));
    expect(pump_until_presented(host), "the in-breakpoint resize presents");
    expect(app_host.cascade_generation() == created,
           "an in-breakpoint resize does not rebuild the cascade");
    expect(computed_background(app_host, *scene.probe) == "rgb(0, 255, 0)",
           "and the base rule still applies");

    // Crossing to the narrow side re-resolves exactly once and paints the narrow answer.
    host.apply_metrics(resized(420, 400));
    expect(pump_until_presented(host), "the crossing resize presents");
    expect(app_host.cascade_generation() == created + 1,
           "crossing the breakpoint re-resolves the cascade once");
    expect(computed_background(app_host, *scene.probe) == "rgb(255, 0, 0)",
           "the narrow rule applies after the resize");
    expect(app_host.media_context().viewport_width == 420.0,
           "the host media context is the new window");

    // ... and crossing back restores the wide answer, one re-resolve again.
    host.apply_metrics(resized(1000, 400));
    expect(pump_until_presented(host), "the crossing back presents");
    expect(app_host.cascade_generation() == created + 2, "crossing back re-resolves once more");
    expect(computed_background(app_host, *scene.probe) == "rgb(0, 255, 0)",
           "the wide rule is back");
}

} // namespace

int main() {
    // One cheap capture decides the lane's capability: without a Vulkan device every case below
    // would only repeat the skip.
    {
        Scene probe_scene;
        const auto probe = tessera::app::capture_frame(probe_scene.root, prepare_stylesheet(kCss),
                                                       capture_options(420));
        if (!probe) {
            tessera::testing::out()
                << "app_window_prepared_sheet: skipped (Vulkan device unavailable)\n";
            return 0;
        }
    }

    capture_resolves_against_the_capture_size();
    sequence_resolves_against_the_capture_size();
    window_reresolves_on_a_breakpoint_crossing();

    if (failures != 0) {
        tessera::testing::err() << "app_window_prepared_sheet: " << failures
                                << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "app_window_prepared_sheet: ok\n";
    return 0;
}
