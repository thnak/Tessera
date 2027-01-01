// SPDX-License-Identifier: MIT
//
// Scroll snap from the input side (include/tessera/ui/scene/scroll_snap.hpp): `scroll-margin-*` /
// `scroll-padding-*` inside `scroll_into_view` (CSSOM View), the directional settle after a wheel
// notch or keyboard step, and `scroll-snap-stop: always` capping that settle. Deterministic: a
// fixed dt, no clock, no GPU.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/key_scroll.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"
#include "tessera/ui/scene_style/scroll_style_sync.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool near(float a, float b) {
    return std::abs(a - b) < 0.01f;
}

// A 100 x 100 vertical scroller at (10, 10) holding `count` items of `height` px, `pitch` apart.
struct Scene {
    Scene(int count, float height, float pitch) {
        root.set_bounds({0, 0, 200, 200});
        auto owner = std::make_unique<Node>(2);
        container = owner.get();
        container->set_bounds({10, 10, 100, 100});
        container->set_scrollable_y(true);
        container->set_content_size(100.0f, pitch * static_cast<float>(count - 1) + height);
        root.add_child(std::move(owner));
        for (int i = 0; i < count; ++i) {
            auto item = std::make_unique<Node>(static_cast<NodeId>(10 + i));
            item->set_bounds({0, pitch * static_cast<float>(i), 100, height});
            items.push_back(&container->add_child(std::move(item)));
        }
    }
    Node root{1};
    Node* container = nullptr;
    std::vector<Node*> items;
};

void configure(Scene& scene, SnapStrictness strictness, SnapAlign align) {
    SnapContainer c;
    c.axis = SnapAxis::Y;
    c.strictness = strictness;
    scroll_snap::set_container(*scene.container, c);
    for (Node* item : scene.items) {
        scroll_snap::set_area(*item, SnapArea{align, align, {}});
    }
}

// A 40 px move, shorter than the 100 px pitch of most scenes here.
constexpr float kShort = 40.0f / tessera::ui::kPixelsPerWheelUnit;

void run_scroll_animation(Node& node) {
    int frames = 0;
    while (advance_scroll_animation(node, 1.0 / 60.0) && frames++ < 1200) {
    }
}

// ---------------------------------------------------------------------------------------------
// scroll-margin / scroll-padding in scroll-into-view (CSSOM View). The target's margin expands the
// rect that must become visible; the scroller's padding shrinks the effective window. Both sit
// inside the start/end alignment math, not bolted on afterwards.
// ---------------------------------------------------------------------------------------------

SnapInsets inset(float top, float right, float bottom, float left) {
    return SnapInsets{SnapLength{top, false}, SnapLength{right, false}, SnapLength{bottom, false},
                      SnapLength{left, false}};
}

// Root > 100x100 scroller (content 100x500) > a 20 px focus-sized target.
struct RevealScene {
    RevealScene() {
        root.set_bounds({0, 0, 200, 200});
        auto owner = std::make_unique<Node>(2);
        container = owner.get();
        container->set_bounds({10, 10, 100, 100});
        container->set_scrollable_y(true);
        container->set_content_size(100.0f, 500.0f);
        root.add_child(std::move(owner));
        auto child = std::make_unique<Node>(3);
        target = child.get();
        target->set_bounds({0, 300, 20, 20});
        target->set_focusable(true);
        container->add_child(std::move(child));
    }
    Node root{1};
    Node* container = nullptr;
    Node* target = nullptr;
};

void scroll_into_view_margins() {
    {
        RevealScene scene;
        check(scroll_into_view(*scene.target) && near(scene.container->scroll_y(), 220.0f),
              "without insets the target's end edge aligns with the port end (320 - 100)");
    }
    {
        RevealScene scene;
        // The margin expands the target to [290, 350]; the end edge lands on the port end.
        scroll_snap::set_scroll_margin(*scene.target, inset(10.0f, 0.0f, 30.0f, 0.0f));
        check(scroll_into_view(*scene.target) && near(scene.container->scroll_y(), 250.0f),
              "scroll-margin-bottom expands the rect: 350 - 100");
    }
    {
        RevealScene scene;
        // Padding shrinks the window to [10, 80]; the target's bottom (320) leaves 240.
        scroll_snap::set_scroll_padding(*scene.container, inset(10.0f, 0.0f, 20.0f, 0.0f));
        check(scroll_into_view(*scene.target) && near(scene.container->scroll_y(), 240.0f),
              "scroll-padding shrinks the effective viewport: 320 - 80");
    }
    {
        RevealScene scene;
        // Margins and padding together: rect bottom 350, window bottom 80 -> 270.
        scroll_snap::set_scroll_margin(*scene.target, inset(10.0f, 0.0f, 30.0f, 0.0f));
        scroll_snap::set_scroll_padding(*scene.container, inset(10.0f, 0.0f, 20.0f, 0.0f));
        check(scroll_into_view(*scene.target) && near(scene.container->scroll_y(), 270.0f),
              "margin and padding compose inside the alignment math");
    }
    {
        RevealScene scene;
        // The start side: the rect starts at 40 (margin-top 10), the snapport at 10 (padding-top):
        // aligning the start edge gives 40 - 10 = 30.
        scene.target->set_bounds({0, 50, 20, 20});
        scroll_snap::set_scroll_margin(*scene.target, inset(10.0f, 0.0f, 0.0f, 0.0f));
        scroll_snap::set_scroll_padding(*scene.container, inset(10.0f, 0.0f, 0.0f, 0.0f));
        (void)scroll_to(*scene.container, 0.0f, 200.0f);
        check(scroll_into_view(*scene.target) && near(scene.container->scroll_y(), 30.0f),
              "the start edge honours margin and padding too");
    }
    {
        RevealScene scene;
        // A percentage resolves against the scrollport extent on the axis (100 px here): a
        // margin-bottom of 20 % is 20 px, so the bottom becomes 340 -> 240.
        scroll_snap::set_scroll_margin(
            *scene.target, SnapInsets{SnapLength{0.0f, false}, SnapLength{0.0f, false},
                                      SnapLength{20.0f, true}, SnapLength{0.0f, false}});
        check(scroll_into_view(*scene.target) && near(scene.container->scroll_y(), 240.0f),
              "scroll-margin percentages resolve against the scrollport");
    }
}

// The same insets through the stylesheet seam, for both callers that share scroll_into_view
// (focus navigation and the programmatic ref action).
void scroll_into_view_style_and_focus() {
    RevealScene scene;
    scene.container->set_class_name("scroller");
    scene.target->set_class_name("item");
    const auto sheet = tessera::ui::style::compile_stylesheet(
        ".scroller { scroll-padding-top: 10px; }\n.item { scroll-margin-bottom: 20px; }\n");
    tessera::ui::style::SceneStyleTree tree(scene.root);
    (void)tessera::ui::style::sync_scroll_style(scene.root, tree, sheet);
    check(scroll_snap::scroll_margin(*scene.target) != nullptr &&
              scroll_snap::scroll_padding(*scene.container) != nullptr,
          "the style sync records the insets without a snap role");
    // Rect bottom 340, snapport [10, 100] -> 240.
    check(scroll_into_view(*scene.target) && near(scene.container->scroll_y(), 240.0f),
          "the style-recorded insets reach the programmatic scroll-into-view");
    (void)scroll_to(*scene.container, 0.0f, 0.0f);
    FocusManager focus;
    focus.set_root(scene.root);
    check(focus.request_focus(scene.target) && near(scene.container->scroll_y(), 240.0f),
          "focus navigation honours the same margins and padding");
}

// ---------------------------------------------------------------------------------------------
// Directional snap for wheel/keyboard: after the gestural move settles, land on the next position
// in the direction of travel, not the nearest one in absolute distance.
// ---------------------------------------------------------------------------------------------

void wheel_directional_settle() {
    Scene scene(5, 100, 100);
    configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
    Node& c = *scene.container;
    check(apply_wheel_scroll_smooth(c, 0.0f, kShort), "a notch starts a move");
    run_scroll_animation(c);
    check(near(c.scroll_y(), 100.0f),
          "one notch forward lands on the next position (100), not the nearest (0)");

    check(apply_wheel_scroll_smooth(c, 0.0f, kShort), "a second notch starts a move");
    run_scroll_animation(c);
    check(near(c.scroll_y(), 200.0f), "another forward notch advances to 200");

    check(apply_wheel_scroll_smooth(c, 0.0f, -kShort), "a backward notch starts a move");
    run_scroll_animation(c);
    check(near(c.scroll_y(), 100.0f), "a backward notch lands on the previous position, not 200");

    // Reachability and clamping: forward from the last position consumes nothing.
    (void)scroll_to(c, 0.0f, 400.0f);
    check(!apply_wheel_scroll_smooth(c, 0.0f, kShort), "a notch at the end cannot move further");
    run_scroll_animation(c);
    check(near(c.scroll_y(), 400.0f), "there is no position past the end");
}

void wheel_directional_at_a_snap_position() {
    // 40 px pitch: one 40 px step lands exactly on the following position, so it must stay there
    // instead of being carried on by the "overshoot the midpoint" rule.
    Scene scene(5, 40, 40);
    configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
    Node& c = *scene.container;
    check(apply_wheel_scroll_smooth(c, 0.0f, kShort), "a notch starts a move");
    run_scroll_animation(c);
    check(near(c.scroll_y(), 40.0f) && !c.scroll_animation_active(),
          "landing exactly on a position stays there (no overshoot, no extra move)");
}

void wheel_directional_proximity() {
    Scene scene(5, 100, 100);
    configure(scene, SnapStrictness::Proximity, SnapAlign::Start);
    Node& c = *scene.container;
    (void)apply_wheel_scroll_smooth(c, 0.0f, kShort);
    run_scroll_animation(c);
    check(near(c.scroll_y(), 40.0f),
          "proximity leaves the offset alone when the next position is out of reach");
}

void keyboard_directional_settle() {
    Scene scene(5, 100, 100);
    configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
    Node& c = *scene.container;
    check(apply_key_scroll(*scene.items[0], tessera::ui::key::kArrowDown, true),
          "an arrow key starts a smooth step");
    run_scroll_animation(c);
    check(near(c.scroll_y(), 100.0f), "a smooth arrow settles on the next position (100)");

    check(apply_key_scroll(*scene.items[0], tessera::ui::key::kPageDown, true),
          "page down starts a smooth step");
    run_scroll_animation(c);
    check(near(c.scroll_y(), 200.0f), "page down (90 px from 100) settles on 200");

    (void)scroll_to(c, 0.0f, 0.0f);
    check(apply_key_scroll(*scene.items[0], tessera::ui::key::kArrowDown, false),
          "an immediate arrow step scrolls now");
    run_scroll_animation(c);
    check(near(c.scroll_y(), 100.0f), "the immediate arrow path settles directionally too");
}

void wheel_without_snap_is_unchanged() {
    Scene scene(5, 100, 100); // no snap records
    Node& c = *scene.container;
    (void)apply_wheel_scroll_smooth(c, 0.0f, kShort);
    run_scroll_animation(c);
    check(near(c.scroll_y(), 40.0f), "no snap container: the notch lands on its raw 40 px step");
}

// `scroll-snap-stop: always` on the position at 100: a gesture that would settle on 200 (or 300)
// must stop there instead, and the directional settle must not skip it.
void snap_stop_always_caps_the_settle() {
    {
        Scene scene(5, 100, 100);
        configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
        Node& c = *scene.container;
        (void)apply_wheel_scroll_smooth(c, 0.0f, 5.0f * kShort); // asks for 200
        run_scroll_animation(c);
        check(near(c.scroll_y(), 200.0f), "without stop-always the gesture reaches 200");
    }
    {
        Scene scene(5, 100, 100);
        configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
        scroll_snap::set_area(*scene.items[1],
                              SnapArea{SnapAlign::Start, SnapAlign::Start, {}, true});
        Node& c = *scene.container;
        (void)apply_wheel_scroll_smooth(c, 0.0f, 5.0f * kShort); // asks for 200, past the stop
        run_scroll_animation(c);
        check(near(c.scroll_y(), 100.0f),
              "scroll-snap-stop: always caps the settle at the first such position");
    }
}

} // namespace

int main() {
    scroll_into_view_margins();
    scroll_into_view_style_and_focus();
    wheel_directional_settle();
    wheel_directional_at_a_snap_position();
    wheel_directional_proximity();
    keyboard_directional_settle();
    wheel_without_snap_is_unchanged();
    snap_stop_always_caps_the_settle();
    return failures == 0 ? 0 : 1;
}
