// SPDX-License-Identifier: MIT
//
// What a window-wide transition costs on the real window path, in counters (never in time):
//
//  1. a frame whose root composite hides the window paints no UI node, and a slide, whose images
//     can leave a gap, still paints them all;
//  2. the renderer's vertex/clip ring, lengthened for the captures, is back to its normal length
//     once the transition is over.
//
// Skips when the platform has no window backend or no presentation surface.

#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::app::WindowDevice;
using tessera::app::WindowDeviceOptions;
using tessera::app::WindowHost;
using tessera::app::WindowOptions;
using tessera::ui::Node;
using tessera::ui::animation::ViewTransitionEffect;
using tessera::ui::style::PropertyId;

constexpr std::uint32_t kMaxPumps = 200;
constexpr std::uint32_t kNodes = 7; // the root and six named children

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "app_window_transition_cost: " << message << "\n";
    }
    return condition;
}

bool present_one(WindowHost& host) {
    const std::uint32_t before = host.stats().presented;
    for (std::uint32_t attempt = 0; attempt < kMaxPumps; ++attempt) {
        (void)host.pump_once();
        if (host.stats().presented > before) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return expect(false, "no frame was presented");
}

// The old UI is red and the new one is blue, so a black or cleared pixel is a gap.
bool filled(WindowHost& host) {
    const auto frame = host.capture_frame_target();
    if (!frame.has_value()) {
        return false;
    }
    for (const std::uint32_t x : {2U, 32U, 60U}) {
        const std::size_t at = (static_cast<std::size_t>(24) * frame->width + x) * 4U;
        if (frame->rgba[at] < 100 && frame->rgba[at + 2] < 100) {
            return false;
        }
    }
    return true;
}

bool check_effect(ViewTransitionEffect effect, const std::string& name, bool paints_ui) {
    Node root(1);
    root.set_element_kind("View");
    root.set_inline_style(PropertyId::BackgroundColor, "#ff0000");
    std::string names;
    for (std::uint32_t id = 2; id <= kNodes; ++id) {
        Node& box = root.add_child(std::make_unique<Node>(id));
        box.set_element_kind("Box");
        box.set_class_name("box-" + std::to_string(id));
        names += ".box-" + std::to_string(id) + " { view-transition-name: box-" +
                 std::to_string(id) + "; }\n";
    }
    tessera::runtime::ManualClock clock(0.0);
    WindowDeviceOptions device_options;
    device_options.font_path = TESSERA_TEST_FONT;
    device_options.blocking_font_load = true;
    WindowDevice group(device_options); // no app name: the transition programs exist at once
    WindowOptions options;
    options.title = "Tessera transition cost";
    options.width = 64;
    options.height = 48;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.runtime.frame_target = tessera::FrameTargetMode::Always;
    options.runtime.adaptive_quality = false;
    options.view_transition_clock = &clock;
    WindowHost host(root,
                    tessera::ui::style::compile_stylesheet(
                        "View { width: 64px; height: 48px; }\n"
                        "Box { width: 8px; height: 8px; background-color: #ff0000; }\n" +
                        names),
                    options, group);
    if (!group.available() || !host.available()) {
        tessera::testing::out() << "app_window_transition_cost: skipped (no window backend)\n";
        return true;
    }
    if (!present_one(host)) {
        return false;
    }
    const std::uint32_t full = host.stats().painted_nodes;
    const std::uint32_t ring = group.renderer()->frame_slots();
    if (!expect(full >= kNodes, name + ": a plain frame paints every node")) {
        return false;
    }

    tessera::ui::animation::ViewTransitionSpec spec;
    spec.effect = effect;
    spec.duration_ms = 1000.0f;
    spec.easing = tessera::ui::animation::Easing{};
    // The update runs right after the old captures: the root and six groups, one pass each, more
    // than the ring holds.
    std::uint32_t longest_ring = 0;
    auto handle = host.start_view_transition(
        [&] {
            longest_ring = group.renderer()->frame_slots();
            root.set_inline_style(PropertyId::BackgroundColor, "#0000ff");
        },
        spec);
    for (int frame = 0; frame < 3; ++frame) {
        if (!present_one(host)) {
            return false;
        }
        const std::uint32_t painted = host.stats().painted_nodes;
        // A slide at progress 0 has not moved yet, so its old image still hides everything.
        const std::uint32_t expected = paints_ui && frame > 0 ? full : 0;
        if (!expect(painted == expected, name + ": frame " + std::to_string(frame) + " painted " +
                                             std::to_string(painted) + " nodes") ||
            !expect(filled(host), name + ": the images fill the window")) {
            return false;
        }
        clock.advance(0.25);
    }
    clock.advance(1.0);
    for (int idle = 0; idle < 100 && (!handle.finished.resolved() || idle < 5); ++idle) {
        (void)host.pump_once();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (!expect(handle.finished.resolved() &&
                    handle.finished.reason() ==
                        tessera::ui::animation::ViewTransitionSkipReason::None,
                name + ": the transition finished")) {
        return false;
    }
    // The next ordinary frame paints the UI again.
    root.set_inline_style(PropertyId::BackgroundColor, "#0000fe");
    root.mark_dirty(tessera::ui::Dirty::Style | tessera::ui::Dirty::Paint);
    return present_one(host) &&
           expect(host.stats().painted_nodes > 0, name + ": a later frame paints the UI") &&
           expect(longest_ring > ring, name + ": the captures needed a longer ring than " +
                                           std::to_string(ring) + ", got " +
                                           std::to_string(longest_ring)) &&
           expect(group.renderer()->frame_slots() == ring,
                  name + ": the ring is back to its normal length");
}

} // namespace

int main() {
    bool ok = check_effect(ViewTransitionEffect::Crossfade, "crossfade", false);
    ok = check_effect(ViewTransitionEffect::CircleReveal, "circle-reveal", false) && ok;
    ok = check_effect(ViewTransitionEffect::Wipe, "wipe", false) && ok;
    ok = check_effect(ViewTransitionEffect::Slide, "slide", true) && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "app_window_transition_cost: ok\n";
    return 0;
}
