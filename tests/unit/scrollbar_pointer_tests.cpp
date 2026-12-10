// SPDX-License-Identifier: MIT
//
// The pointer half of the overlay scrollbar (docs/specs/interaction-defaults-v1.md section 7.4,
// issue #1274): hover shows and pins the thumb, a press on the thumb drags it with the pointer
// captured, a press on the track moves one page, and none of it reaches the content. Deterministic:
// scripted pointer events, a fixed dt, no clock.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scrollbar.hpp"

#include <cmath>
#include <cstddef>
#include <memory>

namespace {

using tessera::ui::advance_scroll_animation;
using tessera::ui::advance_scrollbar;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::kScrollbarHold;
using tessera::ui::Node;
using tessera::ui::PointerButton;
using tessera::ui::PointerKind;
using tessera::ui::scroll_to;

constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scrollbar_pointer: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) < 0.5f;
}

// Counts the presses that reach it, so a test can tell content from scrollbar.
struct PressCounter final : Node {
    PressCounter(tessera::ui::NodeId id, int* count)
        : Node(id),
          count_(count) {}
    void on_event(tessera::ui::Event& event) override {
        if (event.type == tessera::ui::EventType::PointerDown) {
            ++*count_;
        }
        Node::on_event(event);
    }
    int* count_;
};

// A 100x200 scroller at the origin holding 1000 px of content: thumb 40 px, max offset 800. The
// hit target is x in [76, 100); the thumb is x in [90, 98).
struct Scene {
    Node root{1};
    Node* scroller = nullptr;
    int content_downs = 0;

    Scene() {
        root.set_bounds({0, 0, 100, 200});
        auto ptr = std::make_unique<Node>(2);
        ptr->set_bounds({0, 0, 100, 200});
        ptr->set_scrollable_y(true);
        ptr->set_content_size(100.0f, 1000.0f);
        scroller = &root.add_child(std::move(ptr));
        auto row = std::make_unique<PressCounter>(3, &content_downs);
        row->set_bounds({0, 0, 100, 1000});
        scroller->add_child(std::move(row));
    }
};

InputEvent pointer(InputEventType type, float x, float y,
                   PointerButton button = PointerButton::None,
                   PointerKind kind = PointerKind::Mouse) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 1;
    event.is_primary = true;
    event.button = button;
    event.pointer_kind = kind;
    return event;
}

bool hover_shows_and_pins() {
    Scene scene;
    InputRouter router;
    if (!expect(scene.scroller->scrollbar_alpha() == 0.0f, "hidden before any pointer")) {
        return false;
    }
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 20.0f, 50.0f));
    if (!expect(scene.scroller->scrollbar_alpha() == 1.0f,
                "hovering the container shows the thumb") ||
        !expect(!scene.scroller->scrollbar_held(), "away from the track it is not pinned")) {
        return false;
    }
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 90.0f, 50.0f));
    if (!expect(scene.scroller->scrollbar_held(), "over the track it is pinned")) {
        return false;
    }
    for (int i = 0; i < 300; ++i) {
        (void)advance_scrollbar(*scene.scroller, kStep);
    }
    if (!expect(scene.scroller->scrollbar_alpha() == 1.0f, "a pinned thumb does not fade")) {
        return false;
    }
    // Leaving the container releases the pin and restarts the hold.
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 500.0f, 500.0f));
    return expect(!scene.scroller->scrollbar_held(), "leaving releases the pin") &&
           expect(std::abs(scene.scroller->scrollbar_hold() - kScrollbarHold) < 0.001f,
                  "and restarts the hold");
}

bool thumb_drag() {
    Scene scene;
    InputRouter router;
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 94.0f, 20.0f));
    const auto down = router.dispatch(
        scene.root, pointer(InputEventType::PointerDown, 94.0f, 20.0f, PointerButton::Left));
    if (!expect(!down.dispatched && scene.content_downs == 0,
                "the press does not reach the content") ||
        !expect(router.captured(1) == scene.scroller, "the scroller captures the pointer")) {
        return false;
    }
    // The thumb is 40 px and travels 160 px for 800 px of offset: 5 px of offset per pixel.
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 94.0f, 60.0f));
    if (!expect(near(scene.scroller->scroll_y(), 200.0f), "40 px of drag is 200 px of offset")) {
        return false;
    }
    // Dragging past the end clamps, even with the pointer outside the container.
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 300.0f, 900.0f));
    if (!expect(near(scene.scroller->scroll_y(), 800.0f), "the drag clamps at the maximum")) {
        return false;
    }
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 94.0f, -400.0f));
    if (!expect(near(scene.scroller->scroll_y(), 0.0f), "and at zero")) {
        return false;
    }
    (void)router.dispatch(scene.root,
                          pointer(InputEventType::PointerUp, 94.0f, 20.0f, PointerButton::Left));
    return expect(router.captured(1) == nullptr, "the capture ends with the release") &&
           expect(!scene.scroller->scrollbar_held(), "and the pin is released");
}

bool thumb_drag_keeps_the_grab_point() {
    Scene scene;
    InputRouter router;
    (void)scroll_to(*scene.scroller, 0.0f, 400.0f); // thumb at y 80..120
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 94.0f, 100.0f));
    (void)router.dispatch(scene.root,
                          pointer(InputEventType::PointerDown, 94.0f, 100.0f, PointerButton::Left));
    // Press the middle of the thumb and do not move: nothing changes.
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 94.0f, 100.0f));
    return expect(near(scene.scroller->scroll_y(), 400.0f), "grabbing does not jump the thumb");
}

bool track_click_pages() {
    Scene scene;
    InputRouter router;
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 90.0f, 150.0f));
    (void)router.dispatch(scene.root,
                          pointer(InputEventType::PointerDown, 90.0f, 150.0f, PointerButton::Left));
    if (!expect(scene.content_downs == 0, "a track click does not reach the content") ||
        !expect(near(scene.scroller->scroll_y(), 180.0f),
                "below the thumb moves one 90% page down")) {
        return false;
    }
    (void)router.dispatch(scene.root,
                          pointer(InputEventType::PointerUp, 90.0f, 150.0f, PointerButton::Left));
    // The thumb is now at y 36..76: a click above it pages up.
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 90.0f, 10.0f));
    (void)router.dispatch(scene.root,
                          pointer(InputEventType::PointerDown, 90.0f, 10.0f, PointerButton::Left));
    return expect(near(scene.scroller->scroll_y(), 0.0f), "above the thumb moves a page up");
}

bool track_click_smooth_with_a_smoothing_router() {
    Scene scene;
    InputRouter router;
    router.set_wheel_smoothing(true);
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerMove, 90.0f, 150.0f));
    (void)router.dispatch(scene.root,
                          pointer(InputEventType::PointerDown, 90.0f, 150.0f, PointerButton::Left));
    if (!expect(near(scene.scroller->scroll_y(), 0.0f), "a smoothing router does not jump") ||
        !expect(scene.scroller->scroll_animation_active(), "it starts a move") ||
        !expect(near(scene.scroller->scroll_animation_target_y(), 180.0f), "toward one page")) {
        return false;
    }
    std::size_t ticks = 0;
    while (scene.scroller->scroll_animation_active() && ticks < 600) {
        (void)advance_scroll_animation(*scene.scroller, kStep);
        ++ticks;
    }
    return expect(near(scene.scroller->scroll_y(), 180.0f), "and lands on the page");
}

bool hidden_thumb_has_no_hit_target() {
    Scene scene;
    InputRouter router;
    // No hover yet, so the thumb is hidden: the press belongs to the content.
    (void)router.dispatch(scene.root,
                          pointer(InputEventType::PointerDown, 94.0f, 20.0f, PointerButton::Left));
    return expect(scene.content_downs == 1, "a hidden scrollbar leaves the click to the content") &&
           expect(near(scene.scroller->scroll_y(), 0.0f), "and does not scroll");
}

bool touch_and_other_buttons_are_content() {
    Scene scene;
    InputRouter router;
    (void)scroll_to(*scene.scroller, 0.0f, 100.0f); // shows the thumb
    (void)router.dispatch(scene.root, pointer(InputEventType::PointerDown, 94.0f, 20.0f,
                                              PointerButton::Left, PointerKind::Touch));
    if (!expect(scene.content_downs == 1, "a touch contact on the track reaches the content")) {
        return false;
    }
    Scene other;
    InputRouter right;
    (void)scroll_to(*other.scroller, 0.0f, 100.0f);
    (void)right.dispatch(other.root,
                         pointer(InputEventType::PointerDown, 94.0f, 20.0f, PointerButton::Right));
    return expect(other.content_downs == 1, "a secondary button reaches the content");
}

} // namespace

int main() {
    int failures = 0;
    const auto check = [&failures](bool condition) {
        if (!condition) {
            ++failures;
        }
    };
    check(hover_shows_and_pins());
    check(thumb_drag());
    check(thumb_drag_keeps_the_grab_point());
    check(track_click_pages());
    check(track_click_smooth_with_a_smoothing_router());
    check(hidden_thumb_has_no_hit_target());
    check(touch_and_other_buttons_are_content());
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "scrollbar_pointer: ok\n";
    return 0;
}
