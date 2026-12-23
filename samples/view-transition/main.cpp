// SPDX-License-Identifier: MIT
//
// view-transition: the TSX component `ThemeSwitch` (ThemeSwitch.tsx) calls `startViewTransition` in
// its click handler (ADR-151); this file only hosts it in a WindowHost.
//
//   view_transition_demo --windowed [--frames N]   interactive window
//   view_transition_demo --auto OUT_DIR            hidden window, scripted click and a manual
//   clock;
//                                                   writes before/mid/after PNGs and fails unless
//                                                   the transition composed and ended on the new
//                                                   theme

#include "ThemeSwitch.hpp"
#include "stb_image_write.h"
#include "tessera/app/window.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifndef TESSERA_SAMPLE_FONT
#define TESSERA_SAMPLE_FONT "tests/fixtures/fonts/NotoSans-Regular.ttf"
#endif

namespace {

using tessera::app::CapturedFrame;
using tessera::app::WindowHost;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::Node;

constexpr std::uint32_t kWidth = 360;
constexpr std::uint32_t kHeight = 240;

tessera::ui::style::CompiledStyleSheet sheet() {
    return tessera::ui::style::compile_stylesheet(R"(
View { display: flex; flex-direction: column; }
.page { width: 360px; height: 240px; padding: 28px; }
.light { background-color: #f4f1ea; }
.dark { background-color: #101826; }
.title { font-size: 34px; margin-bottom: 8px; }
.light .title { color: #1b2430; }
.dark .title { color: #f4f1ea; }
.hint { font-size: 14px; margin-bottom: 20px; }
.light .hint { color: #5b6676; }
.dark .hint { color: #9aa7bb; }
.toggle { width: 150px; height: 38px; border-radius: 8px; background-color: #2563eb; color: #ffffff; }
.toggle:hover { background-color: #1d4ed8; }
)");
}

struct Scene {
    Scene() {
        view.build(root);
        view.attach_scheduler(scheduler);
    }
    Node root{900};
    vt_sample::ThemeSwitch view;
    tessera::ui::UpdateScheduler scheduler;
};

Node* find_kind(Node& node, std::string_view kind) {
    if (node.element_kind() == kind) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = find_kind(*child, kind)) {
            return found;
        }
    }
    return nullptr;
}

InputEvent pointer(InputEventType type, float x, float y) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 0;
    event.pointer_kind = tessera::ui::PointerKind::Mouse;
    event.button = tessera::ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

bool write_png(const std::string& path, const CapturedFrame& frame) {
    // The frame target keeps the swapchain's channel order; PNG wants RGBA.
    std::vector<std::uint8_t> rgba = frame.rgba;
    for (std::size_t i = 0; frame.bgra && i + 3 < rgba.size(); i += 4) {
        std::swap(rgba[i], rgba[i + 2]);
    }
    return stbi_write_png(path.c_str(), static_cast<int>(frame.width),
                          static_cast<int>(frame.height), 4, rgba.data(),
                          static_cast<int>(frame.width) * 4) != 0;
}

// Luma of the pixel at (x, y); the channel order does not matter for the mean.
int luma(const CapturedFrame& frame, std::uint32_t x, std::uint32_t y) {
    const std::size_t index = (static_cast<std::size_t>(y) * frame.width + x) * 4U;
    return (frame.rgba[index] + frame.rgba[index + 1] + frame.rgba[index + 2]) / 3;
}

tessera::app::WindowOptions options(tessera::runtime::Clock* clock, bool visible) {
    tessera::app::WindowOptions result;
    result.title = "Tessera view-transition";
    result.width = kWidth;
    result.height = kHeight;
    result.visible = visible;
    result.vsync = true;
    result.font_path = TESSERA_SAMPLE_FONT;
    result.blocking_font_load = !visible; // scripted runs pump frame by frame
    result.view_transition_clock = clock;
    return result;
}

int run_windowed(std::uint32_t frames) {
    Scene scene;
    WindowHost host(scene.root, sheet(), options(nullptr, true), &scene.scheduler);
    if (!host.available()) {
        std::cout << "view-transition: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    scene.view.mount(host.services());
    const tessera::app::WindowFrameStats stats = host.run(frames);
    std::cout << "view-transition: frames=" << stats.frames << " presented=" << stats.presented
              << "\n";
    return 0;
}

bool pump_present(WindowHost& host) {
    const std::uint32_t before = host.stats().presented;
    for (int attempt = 0; attempt < 200; ++attempt) {
        (void)host.pump_once();
        if (host.stats().presented > before) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

int run_auto(const std::string& out_dir) {
    Scene scene;
    tessera::runtime::ManualClock clock(0.0);
    auto opts = options(&clock, false);
    opts.runtime.frame_target = tessera::FrameTargetMode::Always;
    opts.runtime.adaptive_quality = false;
    WindowHost host(scene.root, sheet(), opts, &scene.scheduler);
    if (!host.available()) {
        std::cout << "view-transition: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    scene.view.mount(host.services());
    if (!pump_present(host)) {
        std::cerr << "view-transition: the first frame never presented\n";
        return 1;
    }
    // The circle-clip pipeline is pre-warmed on a worker after the first frame (ADR-145); a
    // transition started before it is ready falls back to a crossfade, so let it finish first.
    for (int warm = 0; warm < 60; ++warm) {
        (void)host.pump_once();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const std::optional<CapturedFrame> before = host.capture_frame_target();
    Node* button = find_kind(scene.root, "Button");
    if (!before || button == nullptr) {
        std::cerr << "view-transition: no frame target or no Button\n";
        return 1;
    }
    const auto box = button->world_bounds();
    const float x = box.x + box.width * 0.5F;
    const float y = box.y + box.height * 0.5F;
    (void)host.post_input(pointer(InputEventType::PointerDown, x, y));
    (void)host.post_input(pointer(InputEventType::PointerUp, x, y));

    // Eight 80 ms steps cover the 320 ms "slow" transition; each presents one composed frame.
    std::optional<CapturedFrame> mid;
    for (int step = 0; step < 8; ++step) {
        (void)pump_present(host);
        clock.advance(0.08);
        if (step == 2) {
            mid = host.capture_frame_target();
        }
    }
    (void)pump_present(host);
    const std::optional<CapturedFrame> after = host.capture_frame_target();
    if (!mid || !after) {
        std::cerr << "view-transition: capture failed\n";
        return 1;
    }
    (void)write_png(out_dir + "/vt_before.png", *before);
    (void)write_png(out_dir + "/vt_mid.png", *mid);
    (void)write_png(out_dir + "/vt_after.png", *after);

    // Day is light, Night is dark. The circle grows from the button, so at a third of the way the
    // button area is already dark while the far corner (2, 2) still shows the old light image.
    const std::uint32_t far_x = kWidth - 3;
    const int before_luma = luma(*before, far_x, 2);
    const int after_luma = luma(*after, far_x, 2);
    const int mid_corner = luma(*mid, far_x, 2);
    const int mid_button = luma(*mid, 30, 200); // inside the circle, left of the button
    std::cout << "view-transition: corner luma before=" << before_luma << " mid=" << mid_corner
              << " after=" << after_luma << "; mid at the button=" << mid_button << "\n";
    if (!(before_luma > 150 && after_luma < 80)) {
        std::cerr << "view-transition: the theme did not switch\n";
        return 1;
    }
    if (!(mid_corner > 150 && mid_button < 120)) {
        std::cerr << "view-transition: no circle reveal in the middle frame\n";
        return 1;
    }
    std::cout << "view-transition: ok\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view arg = argv[index];
        if (arg == "--auto" && index + 1 < argc) {
            return run_auto(argv[index + 1]);
        }
        if (arg == "--windowed") {
            std::uint32_t frames = 0;
            if (index + 2 < argc && std::string_view(argv[index + 1]) == "--frames") {
                frames = static_cast<std::uint32_t>(std::atoi(argv[index + 2]));
            }
            return run_windowed(frames);
        }
    }
    std::cerr << "usage: view_transition_demo --windowed [--frames N] | --auto OUT_DIR\n";
    return 2;
}
