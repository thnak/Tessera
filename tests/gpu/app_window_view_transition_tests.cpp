// SPDX-License-Identifier: MIT
//
// The view-transition compositor on the real window path (docs/specs/view-transitions-v1.md
// sections 4, 6, 8 and 9; issue #1810): a hidden window with the persistent readable frame target
// drives the window-wide transition through WindowHost::pump_once and a ManualClock:
//
//  1. circle-reveal: at progress 0 the old image fills the window, at 0.5 the centre shows the new
//     image and a corner still the old image (the SDF clip), at 1.0 the new image fills it;
//  2. after Finished the loop presents nothing and the images are released, so a static window
//     stays at zero presents;
//  3. a zero `viewTransitionMaxMb` skips with `budget` and a Warn record, still applying the state
//     change and drawing the new UI directly;
//  4. hiding the window skips with `hidden` (never pause) and resuming draws the new UI directly;
//  5. a window without a readable frame target still transitions.
//
// Skips when the platform has no window backend or no presentation surface (and the lavapipe lane
// runs it under a virtual display, like the other app-window tests).

#include "tessera/app/window.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "window_frame_pixels.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::FrameTargetMode;
using tessera::app::CapturedFrame;
using tessera::app::WindowHost;
using tessera::app::WindowOptions;
using tessera::testing::beside_center;
using tessera::testing::center_pixel;
using tessera::testing::corner_pixel;
using tessera::testing::hex_color;
using tessera::testing::pixel_at;
using tessera::ui::Node;
using tessera::ui::animation::ViewTransitionEffect;
using tessera::ui::animation::ViewTransitionSkipReason;
using tessera::ui::animation::ViewTransitionSpec;
using tessera::ui::style::compile_stylesheet;

constexpr std::uint32_t kW = 64;
constexpr std::uint32_t kH = 48;
constexpr std::uint32_t kMaxPumps = 200;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_view_transition: " << message << "\n";
    }
    return condition;
}

bool pump_until_present(WindowHost& host, std::uint32_t before, const char* message) {
    for (std::uint32_t attempt = 0; attempt < kMaxPumps; ++attempt) {
        (void)host.pump_once();
        if (host.stats().presented > before) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return expect(false, message);
}

WindowOptions base_options(tessera::runtime::Clock* transition_clock) {
    WindowOptions options;
    options.title = "Tessera view transition";
    options.width = kW;
    options.height = kH;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.runtime.frame_target = FrameTargetMode::Always;
    // Deterministic: the adaptive-quality controller's effect flip latches an unrelated full
    // repaint on the next tick, which would break the zero-presents-after-Finished assertion.
    options.runtime.adaptive_quality = false;
    options.view_transition_clock = transition_clock;
    return options;
}

// The two transition programs are pre-warmed on a worker after the first frame (ADR-145); a
// transition started before they are installed degrades, so give the builds time to finish.
void let_prewarm_finish(WindowHost& host) {
    for (int warm = 0; warm < 100; ++warm) {
        (void)host.pump_once();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

ViewTransitionSpec linear_spec(ViewTransitionEffect effect, float duration_ms) {
    ViewTransitionSpec spec;
    spec.effect = effect;
    spec.duration_ms = duration_ms;
    spec.easing = tessera::ui::animation::Easing{};
    return spec;
}

void style_old_root(Node& root) {
    root.set_element_kind("View");
    root.set_inline_style(tessera::ui::style::PropertyId::BackgroundColor, "#ff0000");
}

// 1 and 2: the circle-reveal SDF mask frames, the finished transition and same-offset presents.
bool check_circle_reveal_frames_and_zero_presents_after_finish() {
    Node root(1);
    style_old_root(root);
    tessera::runtime::ManualClock clock(0.0);
    WindowHost host(root, compile_stylesheet("View { width: 64px; height: 48px; }"),
                    base_options(&clock));
    if (!host.available()) {
        tessera::testing::out() << "app_window_view_transition: skipped (no window backend)\n";
        return true;
    }
    const std::uint32_t initial_presents = host.stats().presented;
    if (!pump_until_present(host, initial_presents, "the initial frame presented")) {
        return false;
    }
    const auto old_frame = host.capture_frame_target();
    if (!expect(old_frame.has_value() && old_frame->width >= kW && old_frame->height >= kH,
                "the readable frame target holds the old UI")) {
        return false;
    }
    const auto old_corner = corner_pixel(host, *old_frame);
    const auto old_center = center_pixel(host, *old_frame);

    let_prewarm_finish(host);

    int applied = 0;
    auto handle = host.start_view_transition(
        [&root, &applied] {
            root.set_inline_style(tessera::ui::style::PropertyId::BackgroundColor, "#0000ff");
            ++applied;
        },
        linear_spec(ViewTransitionEffect::CircleReveal, 1000.0f));

    // Frame 1 at progress 0: capture the old UI, update, render B, compose a zero-radius circle.
    std::uint32_t before = host.stats().presented;
    if (!pump_until_present(host, before, "the first composed frame presented")) {
        return false;
    }
    if (!expect(applied == 1 && handle.ready.resolved() && !handle.finished.resolved(),
                "the update ran and ready resolved; finished waits")) {
        return false;
    }
    const auto at_zero = host.capture_frame_target();
    if (!expect(at_zero.has_value() && center_pixel(host, *at_zero) == old_center,
                "at progress 0 only the old image shows")) {
        return false;
    }

    // Frame 2 at progress 0.5: the centre is the new UI, the corner still the old UI.
    clock.advance(0.5);
    before = host.stats().presented;
    if (!pump_until_present(host, before, "the mid-progress frame presented")) {
        return false;
    }
    const auto at_half = host.capture_frame_target();
    if (!expect(at_half.has_value(), "the mid-progress frame is readable")) {
        return false;
    }
    const auto mid_center = center_pixel(host, *at_half);
    const auto mid_corner = corner_pixel(host, *at_half);
    if (!expect(mid_center != old_center,
                "at progress 0.5 the circle centre shows the new image") ||
        !expect(mid_corner == old_corner, "at progress 0.5 the corner still shows the old image")) {
        tessera::testing::err() << "app_window_view_transition: pixels old_center="
                                << hex_color(old_center) << " mid_center=" << hex_color(mid_center)
                                << " old_corner=" << hex_color(old_corner)
                                << " mid_corner=" << hex_color(mid_corner) << "\n";
        return false;
    }
    // The circle is centred on the window and half its final radius (the distance to a corner).
    const float radius = 0.5f * std::hypot(host.host().width() * 0.5f, host.host().height() * 0.5f);
    const auto inside = beside_center(host, *at_half, radius * 0.8f);
    const auto outside = beside_center(host, *at_half, radius * 1.2f);
    if (!expect(inside[0] == mid_center && inside[1] == mid_center,
                "at progress 0.5 the new image shows up to the circle's radius") ||
        !expect(outside[0] == old_center && outside[1] == old_center,
                "at progress 0.5 the old image shows past the circle's radius")) {
        return false;
    }

    // Frame 3 at progress 1: the new image fills the window.
    clock.advance(0.5);
    before = host.stats().presented;
    if (!pump_until_present(host, before, "the last composed frame presented")) {
        return false;
    }
    const auto full_new = host.capture_frame_target();
    if (!expect(full_new.has_value() && center_pixel(host, *full_new) == mid_center &&
                    corner_pixel(host, *full_new) == mid_center,
                "at progress 1 the new image covers the window")) {
        return false;
    }

    root.set_inline_style(tessera::ui::style::PropertyId::BackgroundColor, "#00ff00");
    clock.advance(0.1);
    const std::uint32_t presents_before_end = host.stats().presented;
    (void)host.pump_once();
    const std::uint32_t presents_at_end = host.stats().presented;
    const auto live = host.capture_frame_target();
    if (!expect(presents_at_end == presents_before_end + 1 && live.has_value() &&
                    center_pixel(host, *live) != mid_center,
                "the finishing tick presents the live UI")) {
        return false;
    }
    const bool finished = handle.finished.resolved() &&
                          handle.finished.reason() == ViewTransitionSkipReason::None &&
                          handle.ready.resolved();
    if (!expect(finished, "finished resolved normally at the tick after the last frame")) {
        return false;
    }
    for (int frame = 0; frame < 3; ++frame) {
        clock.advance(0.1);
        (void)host.pump_once();
    }
    return expect(host.stats().presented == presents_at_end,
                  "zero presents after Finished: a static window stays idle");
}

// 3: `viewTransitionMaxMb = 0` skips with the budget reason and a Warn diagnostic.
bool check_budget_skip_and_diagnostic() {
    Node root(1);
    style_old_root(root);
    tessera::runtime::ManualClock clock(0.0);
    WindowOptions options = base_options(&clock);
    options.runtime.view_transition_max_mb = 0;
    tessera::diagnostics::Logger logger;
    tessera::diagnostics::MemoryLogSink sink;
    logger.set_config(tessera::diagnostics::LogConfig{
        tessera::diagnostics::LogLevel::Debug, tessera::diagnostics::all_categories(), true});
    logger.add_sink(sink);
    options.logger = &logger;
    WindowHost host(root, compile_stylesheet("View { width: 64px; height: 48px; }"), options);
    if (!host.available()) {
        return true;
    }
    const std::uint32_t initial = host.stats().presented;
    if (!pump_until_present(host, initial, "the initial budget frame presented")) {
        return false;
    }
    const auto old_frame = host.capture_frame_target();
    if (!expect(old_frame.has_value(), "old frame readable")) {
        return false;
    }
    const auto old_center = center_pixel(host, *old_frame);

    int applied = 0;
    auto handle = host.start_view_transition(
        [&root, &applied] {
            root.set_inline_style(tessera::ui::style::PropertyId::BackgroundColor, "#00ff00");
            ++applied;
        },
        linear_spec(ViewTransitionEffect::Crossfade, 1000.0f));
    const std::uint32_t before = host.stats().presented;
    if (!pump_until_present(host, before, "the updated UI presented directly after the skip")) {
        return false;
    }
    const auto new_frame = host.capture_frame_target();
    bool logged = false;
    for (const auto& record : sink.records()) {
        if (record.message.find("TESSERA_VIEW_TRANSITION_SKIPPED") != std::string::npos &&
            record.message.find("reason=budget") != std::string::npos &&
            record.level == tessera::diagnostics::LogLevel::Warn) {
            logged = true;
        }
    }
    return expect(applied == 1 && handle.finished.resolved() &&
                      handle.finished.reason() == ViewTransitionSkipReason::Budget,
                  "the update ran and the skip reason is budget") &&
           expect(new_frame.has_value() && center_pixel(host, *new_frame) != old_center,
                  "the new UI was drawn directly") &&
           expect(logged, "a Warn record names the budget skip");
}

// 4: hiding the window ends a composing transition with `hidden`, not a pause.
bool check_hidden_skip_and_resume_redraw() {
    Node root(1);
    style_old_root(root);
    tessera::runtime::ManualClock clock(0.0);
    WindowHost host(root, compile_stylesheet("View { width: 64px; height: 48px; }"),
                    base_options(&clock));
    if (!host.available()) {
        return true;
    }
    const std::uint32_t initial = host.stats().presented;
    if (!pump_until_present(host, initial, "the initial hidden frame presented")) {
        return false;
    }
    const auto old_frame = host.capture_frame_target();
    if (!expect(old_frame.has_value(), "old frame readable")) {
        return false;
    }
    const auto old_center = center_pixel(host, *old_frame);
    auto handle = host.start_view_transition(
        [&root] {
            root.set_inline_style(tessera::ui::style::PropertyId::BackgroundColor, "#00ffff");
        },
        linear_spec(ViewTransitionEffect::CircleReveal, 1000.0f));
    std::uint32_t before = host.stats().presented;
    if (!pump_until_present(host, before, "the composing frame presented")) {
        return false;
    }

    host.set_visible(false);
    before = host.stats().presented;
    clock.advance(0.5);
    (void)host.pump_once();
    if (!expect(handle.finished.resolved() &&
                    handle.finished.reason() == ViewTransitionSkipReason::Hidden,
                "hiding the window skips with hidden") ||
        !expect(host.stats().presented == before, "the hidden window presents nothing")) {
        return false;
    }

    host.set_visible(true);
    if (!pump_until_present(host, before, "resume drew the new UI directly")) {
        return false;
    }
    const auto resumed = host.capture_frame_target();
    return expect(resumed.has_value() && center_pixel(host, *resumed) != old_center,
                  "resume shows the committed new UI, never the stale image");
}

// 5: the old image is captured offscreen, so a window without a readable frame target still
// transitions (it used to end with `capture`).
bool check_transition_without_a_readable_target() {
    Node root(1);
    style_old_root(root);
    tessera::runtime::ManualClock clock(0.0);
    WindowOptions options = base_options(&clock);
    options.runtime.frame_target = FrameTargetMode::Off;
    WindowHost host(root, compile_stylesheet("View { width: 64px; height: 48px; }"), options);
    if (!host.available()) {
        return true;
    }
    const std::uint32_t initial = host.stats().presented;
    if (!pump_until_present(host, initial, "the initial direct frame presented")) {
        return false;
    }
    int applied = 0;
    auto handle = host.start_view_transition(
        [&root, &applied] {
            root.set_inline_style(tessera::ui::style::PropertyId::BackgroundColor, "#00ff00");
            ++applied;
        },
        linear_spec(ViewTransitionEffect::Crossfade, 1000.0f));
    std::uint32_t before = host.stats().presented;
    if (!pump_until_present(host, before, "the first composed frame presented")) {
        return false;
    }
    if (!expect(applied == 1 && !handle.finished.resolved(),
                "the transition is composing, not skipped")) {
        return false;
    }
    clock.advance(1.0);
    before = host.stats().presented;
    if (!pump_until_present(host, before, "the last composed frame presented")) {
        return false;
    }
    clock.advance(0.1);
    (void)host.pump_once();
    return expect(handle.finished.resolved() &&
                      handle.finished.reason() == ViewTransitionSkipReason::None,
                  "a window without a readable frame target finishes the transition normally");
}

// 6: a named element moves through the window driver (ADR-139 shared elements): the root images
// omit it, and its group snapshot travels from the old to the new rectangle while the root
// cross-fades. At the midpoint the group covers a spot neither rectangle touches.
bool check_shared_element_moves() {
    Node root(1);
    root.set_element_kind("View");
    root.set_inline_style(tessera::ui::style::PropertyId::BackgroundColor, "#ffffff");
    Node& card = root.add_child(std::make_unique<Node>(2));
    card.set_element_kind("View");
    card.set_class_name("card");
    tessera::runtime::ManualClock clock(0.0);
    WindowHost host(root,
                    compile_stylesheet("View { width: 64px; height: 48px; }\n"
                                       ".card { position: absolute; left: 4px; top: 16px;"
                                       " width: 16px; height: 16px; background-color: #ff0000;"
                                       " view-transition-name: card; }"),
                    base_options(&clock));
    if (!host.available()) {
        return true;
    }
    const std::uint32_t initial = host.stats().presented;
    if (!pump_until_present(host, initial, "the initial shared-element frame presented")) {
        return false;
    }
    let_prewarm_finish(host);
    // Captured frames keep the swapchain's channel order, BGRA or RGBA depending on the driver
    // (an RTX 4060 on Windows picks RGBA), so red is whichever outer byte is high.
    const auto is_red = [](std::array<std::uint8_t, 4> p) {
        return p[1] < 120 && std::max(p[0], p[2]) > 180 && std::min(p[0], p[2]) < 120;
    };
    const auto is_white = [](std::array<std::uint8_t, 4> p) { return p[0] > 220 && p[1] > 220; };
    auto handle = host.start_view_transition(
        [&card] {
            (void)card.set_inline_style_text("left", "44px");
            card.mark_dirty(tessera::ui::Dirty::Style | tessera::ui::Dirty::Layout |
                            tessera::ui::Dirty::Paint | tessera::ui::Dirty::Render);
        },
        linear_spec(ViewTransitionEffect::Crossfade, 1000.0f));

    std::uint32_t before = host.stats().presented;
    if (!pump_until_present(host, before, "the first shared-element frame presented")) {
        return false;
    }
    const auto at_zero = host.capture_frame_target();
    if (!expect(at_zero.has_value() && is_red(pixel_at(host, *at_zero, 12.0f, 24.0f)) &&
                    is_white(pixel_at(host, *at_zero, 30.0f, 24.0f)),
                "at progress 0 the group sits at its old rectangle")) {
        return false;
    }
    clock.advance(0.5);
    before = host.stats().presented;
    if (!pump_until_present(host, before, "the mid shared-element frame presented")) {
        return false;
    }
    const auto at_half = host.capture_frame_target();
    if (!expect(at_half.has_value() && is_red(pixel_at(host, *at_half, 30.0f, 24.0f)) &&
                    is_white(pixel_at(host, *at_half, 12.0f, 24.0f)) &&
                    is_white(pixel_at(host, *at_half, 52.0f, 24.0f)),
                "at progress 0.5 the group is between the old and the new rectangle")) {
        return false;
    }
    clock.advance(0.5);
    before = host.stats().presented;
    if (!pump_until_present(host, before, "the last shared-element frame presented")) {
        return false;
    }
    const auto at_end = host.capture_frame_target();
    return expect(at_end.has_value() && is_red(pixel_at(host, *at_end, 52.0f, 24.0f)) &&
                      is_white(pixel_at(host, *at_end, 12.0f, 24.0f)),
                  "at progress 1 the group sits at its new rectangle");
}

// 7: back to back across the pre-warm: submitted frames may still read the previous images.
bool check_transitions_across_the_prewarm() {
    Node root(1);
    style_old_root(root);
    tessera::runtime::ManualClock clock(0.0);
    WindowHost host(root, compile_stylesheet("View { width: 64px; height: 48px; }"),
                    base_options(&clock));
    bool ok = true;
    for (int run = 0; ok && host.available() && run < 12; ++run) {
        const char* const color = run % 2 == 0 ? "#0000ff" : "#ff0000";
        auto handle = host.start_view_transition(
            [&root, color] {
                root.set_inline_style(tessera::ui::style::PropertyId::BackgroundColor, color);
            },
            linear_spec(ViewTransitionEffect::CircleReveal, 10.0f));
        for (std::uint32_t pump = 0; pump < kMaxPumps && !handle.finished.resolved(); ++pump) {
            (void)host.pump_once();
            clock.advance(0.01);
        }
        ok = handle.finished.resolved() &&
             handle.finished.reason() == ViewTransitionSkipReason::None;
    }
    return expect(ok, "every transition finishes normally");
}

} // namespace

int main() {
    bool ok = true;
    ok = check_circle_reveal_frames_and_zero_presents_after_finish() && ok;
    ok = check_budget_skip_and_diagnostic() && ok;
    ok = check_hidden_skip_and_resume_redraw() && ok;
    ok = check_transition_without_a_readable_target() && ok;
    ok = check_shared_element_moves() && ok;
    ok = check_transitions_across_the_prewarm() && ok;
    if (!ok) {
        tessera::testing::err() << "app_window_view_transition: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "app_window_view_transition: ok\n";
    return 0;
}
