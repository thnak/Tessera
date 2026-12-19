// SPDX-License-Identifier: MIT
//
// The #1809 remainder signals (element-transitions-v1.md sections 3.6, 3.7 and 6): a change inside
// a startViewTransition update lands at once, AppHost::snap_layout_motion is the hidden-window
// seam, and the runtime low-power signal keeps position slides while dropping size tweens. The
// production host frame over a ManualClock is driven exactly as in the slice 1/2 tests; no GPU.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::ui::Node;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "layout_animation_signal: " << message << "\n";
        ++failures;
    }
}

bool near(float actual, float expected, float tolerance = 0.75f) {
    return std::abs(actual - expected) <= tolerance;
}

constexpr std::string_view kSheet =
    ".list { display: flex; flex-direction: column; width: 200px; height: 300px; }\n"
    ".item { height: 40px; layout-animation: position; }\n"
    ".all { height: 40px; layout-animation: all; }\n"
    ".big { height: 100px; }\n"
    ".size { height: 40px; layout-animation: size; }\n"
    ".tall { height: 120px; }\n";

struct Fixture {
    Node root{1};
    Node* list = nullptr;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    tessera::app::HostConfig config;
    std::uint64_t next_id = 10;

    Fixture() {
        auto list_ptr = std::make_unique<Node>(2);
        list = &root.add_child(std::move(list_ptr));
        list->set_element_kind("div");
        list->set_class_name("list");
        config.width = 320.0f;
        config.height = 400.0f;
    }

    Node& add(std::string_view class_name) {
        auto item = std::make_unique<Node>(next_id++);
        item->set_element_kind("div");
        item->set_class_name(std::string(class_name));
        return list->add_child(std::move(item));
    }
};

void step(tessera::app::AppHost& host, double dt) {
    (void)host.begin_frame(dt, 1.0);
    host.end_frame();
}

void settle(tessera::app::AppHost& host) {
    step(host, 0.0);
    step(host, 0.0);
    step(host, 0.0);
}

tessera::app::AppHost make_host(Fixture& fixture) {
    return tessera::app::AppHost(fixture.root, tessera::ui::style::prepare_stylesheet(kSheet),
                                 fixture.loop, fixture.config);
}

float painted_y(tessera::app::AppHost& host, const Node& node) {
    const tessera::ui::frame::InterpolationPaintView view = host.interpolation_view();
    if (const auto matrix = view.local_transform(node.id())) {
        return matrix->m[5];
    }
    return 0.0f;
}

// An update inside startViewTransition lands at once: the new layout is final and no slide is
// queued for it. The same removal outside the transition still slides.
void view_transition_update_snaps_layout_motion() {
    Fixture fixture;
    Node& a = fixture.add("item");
    Node& b = fixture.add("item");
    Node& c = fixture.add("item");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    check(near(b.bounds().y, 40.0f) && near(c.bounds().y, 80.0f), "the initial layout is stacked");

    (void)host.start_view_transition([&] { (void)fixture.list->remove_child(a); });
    step(host, 0.0);
    check(near(b.bounds().y, 0.0f) && near(c.bounds().y, 40.0f), "the update layout is final");
    check(host.animations().active() == 0, "no slide started inside the view-transition update");
    check(near(painted_y(host, b), 0.0f) && near(painted_y(host, c), 0.0f),
          "the update frame draws at the final layout");
    host.view_transitions().shutdown();

    (void)fixture.list->remove_child(b);
    step(host, 0.0);
    check(host.animations().active() == 1, "a plain removal afterwards still slides");
    check(near(painted_y(host, c), 40.0f), "the plain slide starts at the old position");
}

// AppHost::snap_layout_motion is the hidden-window seam: the next layout round lands at once and
// cancels a running move instead of retargeting it.
void snap_layout_motion_lands_at_once() {
    Fixture fixture;
    Node& a = fixture.add("item");
    Node& b = fixture.add("item");
    Node& c = fixture.add("item");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);

    (void)fixture.list->remove_child(a);
    step(host, 0.0);
    check(host.animations().active() == 2, "the removal starts a slide");
    step(host, 0.05);
    check(painted_y(host, b) > 1.0f && painted_y(host, b) < 39.0f, "b is mid slide");

    host.snap_layout_motion();
    step(host, 0.0);
    check(host.animations().active() == 0, "snap cancelled the running slides");
    check(near(painted_y(host, b), 0.0f) && near(painted_y(host, c), 0.0f),
          "the snapped nodes draw at their layout positions");
}

// Low power keeps `position` and drops `size`: a node that both moves and resizes snaps to its
// final height on the commit frame while its slide still plays the old origin.
void low_power_signal_keeps_position_and_drops_size() {
    Fixture fixture;
    Node& a = fixture.add("all");
    Node& b = fixture.add("all");
    Node& c = fixture.add("all");
    (void)c;
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    check(!host.low_power(), "low power starts off");
    host.set_low_power(true);
    check(host.low_power(), "the low-power signal is recorded");

    (void)fixture.list->remove_child(a);
    b.set_class_name("all big");
    step(host, 0.0);
    check(near(b.bounds().height, 100.0f), "the size change lands at once under low power");
    check(near(b.bounds().y, 0.0f) && near(c.bounds().y, 100.0f), "the layout is final");
    check(host.animations().active() >= 1, "the position slide still starts under low power");
    check(near(painted_y(host, b), 40.0f), "the slide starts from the old origin");
    step(host, 0.1);
    const float mid = painted_y(host, b);
    check(mid > 0.0f && mid < 40.0f, "the slide is mid way and eased out");
    step(host, 0.3);
    check(near(painted_y(host, b), 0.0f), "the slide settles on the layout position");
}

// Entering low power mid-tween drops the running size tween and lands the natural size.
void low_power_signal_drops_a_running_size_tween() {
    Fixture fixture;
    Node& item = fixture.add("size");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    item.set_class_name("size tall");
    step(host, 0.0);
    step(host, 0.05);
    const float shown = item.bounds().height;
    check(shown > 41.0f && shown < 119.0f, "the size tween is mid way");

    host.set_low_power(true);
    step(host, 0.0);
    check(near(item.bounds().height, 120.0f), "low power ends the tween at the natural size");
}

// The host view-transition environment reads the same low-power signal: the root effect becomes
// a crossfade (names are ignored by the controller when the environment says low power).
void low_power_signal_reaches_view_transitions() {
    Fixture fixture;
    Node& item = fixture.add("item");
    (void)item;
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    check(!host.view_transitions().environment().low_power,
          "the view-transition environment starts at full power");

    host.set_low_power(true);
    step(host, 0.0);
    check(host.view_transitions().environment().low_power,
          "the environment follows the low-power signal");

    tessera::ui::animation::ViewTransitionSpec spec;
    spec.effect = tessera::ui::animation::ViewTransitionEffect::Slide;
    spec.duration_ms = 200.0f;
    spec.easing = tessera::ui::animation::Easing{};
    (void)host.start_view_transition([&] { (void)fixture.list->remove_child(item); }, spec);
    step(host, 0.0);
    check(host.view_transitions().active_effect() ==
              tessera::ui::animation::ViewTransitionEffect::Crossfade,
          "low power runs the root effect as a crossfade");
    host.view_transitions().shutdown();
}

} // namespace

int main() {
    view_transition_update_snaps_layout_motion();
    snap_layout_motion_lands_at_once();
    low_power_signal_keeps_position_and_drops_size();
    low_power_signal_drops_a_running_size_tween();
    low_power_signal_reaches_view_transitions();
    return failures == 0 ? 0 : 1;
}
