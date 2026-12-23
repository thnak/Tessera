// SPDX-License-Identifier: MIT
//
// The window-driver seams of layout animation (element-transitions-v1.md section 3.7, issue
// #1809): a hidden window lands layout changes at once, a WindowHost::start_view_transition update
// lands layout changes at once, and WindowHost::set_low_power forwards the low-power signal
// (position slides kept, size tweens dropped). Drives the production WindowHost through
// pump_once() on a hidden/offscreen window; skips without a window backend or presentation surface.

#include "tessera/app/host.hpp"
#include "tessera/app/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::app::WindowHost;
using tessera::app::WindowOptions;
using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_layout_motion: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool near(float actual, float expected, float tolerance = 0.75f) {
    return std::abs(actual - expected) <= tolerance;
}

constexpr std::string_view kSheet =
    ".list { display: flex; flex-direction: column; width: 100%; height: 120px; }\n"
    ".item { height: 30px; layout-animation: position; }\n"
    ".all { height: 30px; layout-animation: all; }\n"
    ".big { height: 70px; }\n";

struct Scene {
    Node root{1};
    Node* list = nullptr;
    std::uint64_t next_id = 10;

    Scene() {
        auto list_ptr = std::make_unique<Node>(2);
        list = &root.add_child(std::move(list_ptr));
        list->set_element_kind("View");
        list->set_class_name("list");
    }

    Node& add(std::string_view class_name) {
        auto item = std::make_unique<Node>(next_id++);
        item->set_element_kind("View");
        item->set_class_name(std::string(class_name));
        return list->add_child(std::move(item));
    }
};

WindowOptions window_options() {
    WindowOptions options;
    options.title = "Tessera layout motion";
    options.width = 160;
    options.height = 120;
    options.visible = false; // offscreen/CI pattern: still presents
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.runtime.adaptive_quality = false;
    return options;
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

// A change made while the window is hidden lands at once when it is shown again.
bool hidden_window_snaps_layout_motion() {
    Scene scene;
    Node& a = scene.add("item");
    Node& b = scene.add("item");
    Node& c = scene.add("item");
    WindowHost host(scene.root, compile_stylesheet(kSheet), window_options());
    if (!host.available()) {
        tessera::testing::out() << "app_window_layout_motion: skipped (no presentation surface)\n";
        return true;
    }
    if (!expect(pump_until_presented(host), "the initial frame presented")) {
        return false;
    }
    host.set_visible(false);
    (void)scene.list->remove_child(a);
    (void)host.pump_once(); // paused: nothing is acquired or painted
    host.set_visible(true);
    if (!expect(pump_until_presented(host), "showing the window presents the change")) {
        return false;
    }
    expect(host.host().animations().active() == 0, "the hidden change started no slide");
    expect(near(b.bounds().y, 0.0f) && near(c.bounds().y, 30.0f),
           "the hidden change landed at its final layout");
    return failures == 0;
}

// An update inside WindowHost::start_view_transition lands at once too.
bool view_transition_update_snaps_layout_motion() {
    Scene scene;
    Node& a = scene.add("item");
    Node& b = scene.add("item");
    WindowHost host(scene.root, compile_stylesheet(kSheet), window_options());
    if (!host.available()) {
        tessera::testing::out() << "app_window_layout_motion: skipped (no presentation surface)\n";
        return true;
    }
    if (!expect(pump_until_presented(host), "the initial frame presented")) {
        return false;
    }
    tessera::ui::animation::ViewTransitionSpec spec;
    spec.duration_ms = 500.0f;
    spec.easing = tessera::ui::animation::Easing{};
    (void)host.start_view_transition([&] { (void)scene.list->remove_child(a); }, spec);
    (void)host.pump_once(); // ticks the transition (runs the update) then the host frame
    expect(host.host().animations().active() == 0, "the view-transition update started no slide");
    expect(near(b.bounds().y, 0.0f), "the update's layout landed at its final position");
    return failures == 0;
}

// The window's low-power signal reaches the AppHost: position slides keep running while a size
// change snaps to its final height.
bool low_power_signal_reaches_the_host() {
    Scene scene;
    Node& a = scene.add("all");
    Node& b = scene.add("all");
    WindowHost host(scene.root, compile_stylesheet(kSheet), window_options());
    if (!host.available()) {
        tessera::testing::out() << "app_window_layout_motion: skipped (no presentation surface)\n";
        return true;
    }
    if (!expect(pump_until_presented(host), "the initial frame presented")) {
        return false;
    }
    expect(!host.host().low_power(), "the window starts at full power");
    host.set_low_power(true);
    expect(host.host().low_power(), "the window forwards the low-power signal to its host");

    (void)scene.list->remove_child(a);
    b.set_class_name("all big");
    if (!expect(pump_until_presented(host), "the low-power change presented")) {
        return false;
    }
    expect(near(b.bounds().height, 70.0f), "low power drops the size tween (height lands at once)");
    expect(near(b.bounds().y, 0.0f), "the layout itself is final");
    expect(host.host().animations().active() >= 1, "low power keeps the position slide");
    const auto view = host.host().interpolation_view();
    const auto matrix = view.local_transform(b.id());
    expect(matrix.has_value() && matrix->m[5] > 0.5f, "the slide starts from the old origin");
    return failures == 0;
}

} // namespace

int main() {
    bool ok = hidden_window_snaps_layout_motion();
    ok = view_transition_update_snaps_layout_motion() && ok;
    ok = low_power_signal_reaches_the_host() && ok;
    if (failures != 0) {
        tessera::testing::err() << "app_window_layout_motion: FAILED\n";
        return 1;
    }
    if (ok) {
        tessera::testing::out() << "app_window_layout_motion: ok\n";
    }
    return 0;
}
