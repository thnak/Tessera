// SPDX-License-Identifier: MIT
//
// CSS Scroll Snap bound to the scroll controller (issue #1308, include/tessera/ui/scene/
// scroll_snap.hpp): target selection (start, center, end, scroll-padding, scroll-margin, mandatory
// versus proximity, nested containers), the computed-style path (`scroll-snap-type`,
// `scroll-snap-align`, `scroll-margin-*`, `scroll-padding-*` through the stylesheet and the scroll
// style sync), cleanup when a node dies, and the two settle hooks (a drag released slowly, a fling
// that comes to rest). Deterministic: scripted timestamps, a fixed dt, no clock.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/gesture.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/scene_style.hpp"
#include "tessera/ui/style/scroll_style_sync.hpp"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>

namespace {

using namespace tessera::ui;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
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

float snapped_y(const Scene& scene, float rest) {
    float x = 0.0f;
    float y = 0.0f;
    (void)scroll_snap::target(*scene.container, 0.0f, rest, x, y);
    return y;
}

void configure(Scene& scene, SnapStrictness strictness, SnapAlign align) {
    SnapContainer c;
    c.axis = SnapAxis::Y;
    c.strictness = strictness;
    scroll_snap::set_container(*scene.container, c);
    for (Node* item : scene.items) {
        scroll_snap::set_area(*item, SnapArea{align, align, {}});
    }
}

void selection() {
    {
        Scene scene(5, 100, 100); // content 500, max offset 400
        configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
        check(near(snapped_y(scene, 130), 100), "mandatory: the nearest start edge below");
        check(near(snapped_y(scene, 160), 200), "mandatory: the nearest start edge above");
        check(near(snapped_y(scene, 150), 100), "a tie goes to the lower position");
        check(near(snapped_y(scene, 400), 400), "the last position is reachable");
        float x = 0;
        float y = 0;
        check(!scroll_snap::target(*scene.container, 0, 200, x, y), "already snapped: no move");
    }
    {
        Scene scene(5, 100, 100);
        configure(scene, SnapStrictness::Proximity, SnapAlign::Start);
        check(near(snapped_y(scene, 120), 100), "proximity snaps within a quarter of the port");
        check(near(snapped_y(scene, 130), 130), "proximity leaves a farther rest alone");
    }
    {
        // Items 50 px tall every 200 px: start, center, end of a 100 px port.
        Scene scene(4, 50, 200);
        configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
        check(near(snapped_y(scene, 190), 200), "start alignment");
        configure(scene, SnapStrictness::Mandatory, SnapAlign::Center);
        check(near(snapped_y(scene, 190), 175), "center alignment: (200 + 250) / 2 - 50");
        configure(scene, SnapStrictness::Mandatory, SnapAlign::End);
        check(near(snapped_y(scene, 190), 150), "end alignment: 250 - 100");
        check(near(snapped_y(scene, 0), 0), "an end position below zero clamps to the start");
        // scroll-padding-top 10 px moves the start line down: the item sits 10 px below the edge.
        SnapContainer c;
        c.axis = SnapAxis::Y;
        c.strictness = SnapStrictness::Mandatory;
        c.padding.top.value = 10.0f;
        scroll_snap::set_container(*scene.container, c);
        for (Node* item : scene.items) {
            scroll_snap::set_area(*item, SnapArea{SnapAlign::Start, SnapAlign::Start, {}});
        }
        check(near(snapped_y(scene, 190), 190), "scroll-padding: 200 - 10");
        c.padding.top.value = 10.0f;
        c.padding.top.percent = true; // 10 % of the 100 px port
        scroll_snap::set_container(*scene.container, c);
        check(near(snapped_y(scene, 190), 190), "scroll-padding in percent");
        // scroll-margin-top 20 px: the area reaches 20 px above the item.
        SnapArea a{SnapAlign::Start, SnapAlign::Start, {}};
        a.margin.top.value = 20.0f;
        for (Node* item : scene.items) {
            scroll_snap::set_area(*item, a);
        }
        c.padding = {};
        scroll_snap::set_container(*scene.container, c);
        check(near(snapped_y(scene, 190), 180), "scroll-margin: 200 - 20");
    }
    {
        // A nested scroller owns its areas: the outer container sees only the nested node itself.
        Scene scene(2, 100, 100);
        configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
        scene.items[1]->set_scrollable_y(true);
        auto inner = std::make_unique<Node>(99);
        inner->set_bounds({0, 30, 100, 10});
        Node& inner_ref = scene.items[1]->add_child(std::move(inner));
        scroll_snap::set_area(inner_ref, SnapArea{SnapAlign::Start, SnapAlign::Start, {}});
        check(near(snapped_y(scene, 60), 100), "an area inside a nested scroller is not ours");
    }
    {
        // An axis the container does not snap, or a scroller with no range, is left alone.
        Scene scene(3, 100, 100);
        SnapContainer c;
        c.axis = SnapAxis::X;
        c.strictness = SnapStrictness::Mandatory;
        scroll_snap::set_container(*scene.container, c);
        for (Node* item : scene.items) {
            scroll_snap::set_area(*item, SnapArea{SnapAlign::Start, SnapAlign::Start, {}});
        }
        check(near(snapped_y(scene, 130), 130), "snap-type x does not snap the y axis");
    }
}

void style_path() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    auto owner = std::make_unique<Node>(2);
    owner->set_class_name("scroller");
    owner->set_bounds({0, 0, 100, 100});
    owner->set_scrollable_y(true);
    owner->set_content_size(100, 400);
    Node& scroller = root.add_child(std::move(owner));
    for (int i = 0; i < 4; ++i) {
        auto item = std::make_unique<Node>(static_cast<NodeId>(10 + i));
        item->set_class_name("item");
        item->set_bounds({0, 100.0f * static_cast<float>(i), 100, 100});
        scroller.add_child(std::move(item));
    }
    const auto sheet = tessera::ui::style::compile_stylesheet(
        ".scroller { scroll-snap-type: y mandatory; scroll-padding: 10px 0 0; }\n"
        ".item { scroll-snap-align: start; scroll-margin-top: 5px; }\n");
    tessera::ui::style::SceneStyleTree tree(root);
    (void)tessera::ui::style::sync_scroll_style(root, tree, sheet);

    const SnapContainer* container = scroll_snap::container(scroller);
    check(container != nullptr && container->axis == SnapAxis::Y &&
              container->strictness == SnapStrictness::Mandatory,
          "scroll-snap-type: y mandatory reaches the container");
    check(container != nullptr && container->padding.top.value == 10.0f &&
              !container->padding.top.percent && container->padding.left.value == 0.0f,
          "scroll-padding reaches the container");
    const SnapArea* area = scroll_snap::area(*scroller.children()[1]);
    check(area != nullptr && area->y == SnapAlign::Start && area->x == SnapAlign::Start &&
              area->margin.top.value == 5.0f,
          "scroll-snap-align and scroll-margin reach the area (one value is both axes)");
    check(scroll_snap::area(root) == nullptr && scroll_snap::container(root) == nullptr,
          "an unstyled node stores nothing");
    float x = 0;
    float y = 0;
    check(scroll_snap::target(scroller, 0, 60, x, y) && near(y, 85),
          "the styled container snaps item 1 to 100 - 5 (margin) - 10 (padding)");

    // Changing the sheet to `none` erases both records.
    const auto none = tessera::ui::style::compile_stylesheet(
        ".scroller { scroll-snap-type: none; }\n.item { scroll-snap-align: none; }\n");
    tessera::ui::style::SceneStyleTree tree2(root);
    (void)tessera::ui::style::sync_scroll_style(root, tree2, none);
    check(scroll_snap::size() == 0, "scroll-snap-type/align: none erase the records");

    // Two-value align: block then inline.
    const auto two =
        tessera::ui::style::compile_stylesheet(".item { scroll-snap-align: end center; }\n");
    tessera::ui::style::SceneStyleTree tree3(root);
    (void)tessera::ui::style::sync_scroll_style(root, tree3, two);
    const SnapArea* both = scroll_snap::area(*scroller.children()[0]);
    check(both != nullptr && both->y == SnapAlign::End && both->x == SnapAlign::Center,
          "scroll-snap-align: <block> <inline>");
}

void cleanup() {
    {
        Scene scene(3, 100, 100);
        configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
        check(scroll_snap::size() == 4, "one container and three areas are recorded");
    }
    check(scroll_snap::size() == 0, "destroying the nodes drops their records");
}

void settle_after_fling() {
    Scene scene(5, 100, 100);
    configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
    Node& c = *scene.container;
    check(start_fling(c, 0.0f, 600.0f), "a fling starts");
    int frames = 0;
    while (advance_scroll_motion(c, 1.0 / 60.0) && frames++ < 600) {
    }
    check(frames < 600, "the fling comes to rest");
    check(c.scroll_animation_active(), "the rest of the fling starts a snap move");
    check(near(std::fmod(c.scroll_animation_target_y(), 100.0f), 0.0f),
          "the target is a snap position");
    frames = 0;
    while (advance_scroll_animation(c, 1.0 / 60.0) && frames++ < 600) {
    }
    check(near(std::fmod(c.scroll_y(), 100.0f), 0.0f) && c.scroll_y() > 0.0f,
          "the container rests on a snap position");

    // Reduced motion jumps straight to it.
    Scene quiet(5, 100, 100);
    configure(quiet, SnapStrictness::Mandatory, SnapAlign::Start);
    (void)start_fling(*quiet.container, 0.0f, 600.0f);
    (void)scroll_to(*quiet.container, 0.0f, 130.0f);
    (void)advance_scroll_motion(*quiet.container, 1.0 / 60.0, true);
    (void)advance_scroll_animation(*quiet.container, 1.0 / 60.0, true);
    check(near(quiet.container->scroll_y(), 100.0f), "reduced motion: an immediate jump to 100");
}

InputEvent touch(InputEventType type, float y, double t) {
    InputEvent event;
    event.type = type;
    event.x = 25.0f;
    event.y = y;
    event.timestamp_s = t;
    event.pointer_id = 7;
    event.pointer_kind = PointerKind::Touch;
    event.is_primary = true;
    return event;
}

void settle_after_slow_release() {
    Scene scene(5, 100, 100);
    configure(scene, SnapStrictness::Mandatory, SnapAlign::Start);
    ManualClock clock;
    RuntimeLoop loop{clock};
    InputPump pump;
    pump.enable_gestures();
    const auto feed = [&](const InputEvent& event) {
        pump.queue().push(event);
        pump.pump(scene.root, loop);
    };
    // Drag 70 px up the screen slowly (the content moves to 70), release long after the last move.
    float y = 90.0f;
    double t = 0.0;
    feed(touch(InputEventType::PointerDown, y, t));
    for (int i = 0; i < 14; ++i) {
        t += 0.05;
        y -= 5.0f;
        feed(touch(InputEventType::PointerMove, y, t));
    }
    feed(touch(InputEventType::PointerUp, y, t + 0.5));
    Node& c = *scene.container;
    // The recognizer swallows the first few px as slop, so read the offset it reached.
    const float rest = c.scroll_y();
    check(rest > 55.0f && rest < 80.0f,
          "the drag moved the content past the midpoint: " + std::to_string(rest));
    check(c.scroll_animation_active() && near(c.scroll_animation_target_y(), 100.0f),
          "a slow release starts a move to the nearest position (100)");
    int frames = 0;
    while (advance_scroll_animation(c, 1.0 / 60.0) && frames++ < 600) {
    }
    check(near(c.scroll_y(), 100.0f), "and gets there");
}

} // namespace

int main() {
    selection();
    style_path();
    cleanup();
    settle_after_fling();
    settle_after_slow_release();
    return failures == 0 ? 0 : 1;
}
