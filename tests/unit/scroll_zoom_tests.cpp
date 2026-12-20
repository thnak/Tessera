// SPDX-License-Identifier: MIT
//
// Scroll built-in pinch zoom (issue #1861, docs/specs/scroll-and-gestures-v1.md section 5.4):
// zoom in/out clamps, focal-point anchoring, scaled pan/scroll clamping, cancellation at a limit,
// idle leaving the state untouched, and a deterministic synthetic two-pointer stream through
// InputPump. No wall clock, no device, no paint.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/gesture.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_zoom.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace {

using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::GestureEvent;
using tessera::ui::GestureKind;
using tessera::ui::GesturePhase;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputPump;
using tessera::ui::Node;
using tessera::ui::PointerKind;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_zoom: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) <= 0.001f;
}

// A 200x200 root holding a 100x100 scroll container at (10,10) with 100x300 content, and a hit
// target at the container's top-left area.
struct ZoomScene {
    explicit ZoomScene(bool zoomable = true) {
        root.set_bounds({0, 0, 200, 200});
        auto container_owner = std::make_unique<Node>(2);
        container = container_owner.get();
        container->set_bounds({10, 10, 100, 100});
        container->set_scrollable_y(true);
        container->set_content_size(100.0f, 300.0f);
        if (zoomable) {
            container->set_zoomable(true);
        }
        root.add_child(std::move(container_owner));

        auto child_owner = std::make_unique<Node>(3);
        child = child_owner.get();
        child->set_bounds({0, 0, 40, 40});
        container->add_child(std::move(child_owner));
    }

    Node root{1};
    Node* container = nullptr;
    Node* child = nullptr;
};

InputEvent pointer_event(InputEventType type, float x, float y, double timestamp_s,
                         std::uint32_t pointer_id, PointerKind kind = PointerKind::Touch) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.timestamp_s = timestamp_s;
    event.pointer_id = pointer_id;
    event.pointer_kind = kind;
    event.is_primary = true;
    return event;
}

struct Harness {
    Harness() {
        pump.enable_gestures();
        pump.set_gesture_callback(&collect, &gestures);
    }

    static void collect(void* user, const GestureEvent& event) {
        static_cast<std::vector<GestureEvent>*>(user)->push_back(event);
    }

    void feed(Node& root, const InputEvent& event) {
        pump.queue().push(event);
        pump.pump(root, loop);
    }

    [[nodiscard]] std::size_t pinch_events(GesturePhase phase) const {
        std::size_t count = 0;
        for (const GestureEvent& event : gestures) {
            if (event.kind == GestureKind::Pinch && event.phase == phase) {
                ++count;
            }
        }
        return count;
    }

    ManualClock clock;
    RuntimeLoop loop{clock};
    InputPump pump;
    std::vector<GestureEvent> gestures;
};

bool defaults_and_limits() {
    ZoomScene scene{false};
    if (!expect(!scene.container->zoomable(), "zoom is opt-in") ||
        !expect(near(scene.container->zoom(), 1.0f), "default scale is 1") ||
        !expect(near(scene.container->min_zoom(), 1.0f) && near(scene.container->max_zoom(), 4.0f),
                "default limits are 1..4") ||
        !expect(!scene.container->scrollable_x(), "axis stays as configured before zoom")) {
        return false;
    }
    scene.container->set_zoomable(true);
    if (!expect(scene.container->zoomable(), "zoomable stores the opt-in") ||
        !expect(scene.container->scrollable_x() && scene.container->scrollable_y(),
                "a zoomable container pans on both axes")) {
        return false;
    }
    scene.container->set_zoom_limits(0.5f, 2.0f);
    if (!expect(near(scene.container->min_zoom(), 0.5f) && near(scene.container->max_zoom(), 2.0f),
                "limits are stored") ||
        !expect(scene.container->set_zoom(10.0f) && near(scene.container->zoom(), 2.0f),
                "zoom in clamps to maxZoom") ||
        !expect(scene.container->set_zoom(0.01f) && near(scene.container->zoom(), 0.5f),
                "zoom out clamps to minZoom")) {
        return false;
    }
    // A container that is not zoomable ignores a direct scale request.
    Node plain(9);
    plain.set_scrollable_y(true);
    plain.set_content_size(100.0f, 300.0f);
    return expect(!plain.set_zoom(2.0f) && near(plain.zoom(), 1.0f),
                  "a non-zoomable scroll container never scales");
}

bool scaled_range_and_pan() {
    ZoomScene scene;
    scene.container->set_zoomable(true);
    if (!expect(near(tessera::ui::max_scroll_y(*scene.container), 200.0f),
                "unzoomed range is content - viewport")) {
        return false;
    }
    scene.container->set_zoom(2.0f);
    if (!expect(near(tessera::ui::max_scroll_x(*scene.container), 100.0f),
                "zoom widens the horizontal pan range") ||
        !expect(near(tessera::ui::max_scroll_y(*scene.container), 500.0f),
                "zoom scales the vertical pan range")) {
        return false;
    }
    // Programmatic scrolling clamps against the scaled content, not the intrinsic size.
    tessera::ui::scroll_to(*scene.container, 0.0f, 1000.0f);
    if (!expect(near(scene.container->scroll_y(), 500.0f), "scroll_to clamps to the scaled max")) {
        return false;
    }
    // Panning the zoomed content moves the offset one-to-one in painted pixels. A downward drag
    // decreases the offset (content follows the pointer).
    Harness harness;
    harness.feed(scene.root, pointer_event(InputEventType::PointerDown, 30.0f, 30.0f, 0.0, 1));
    harness.feed(scene.root, pointer_event(InputEventType::PointerMove, 30.0f, 40.0f, 0.1, 1));
    harness.feed(scene.root, pointer_event(InputEventType::PointerMove, 30.0f, 60.0f, 0.2, 1));
    const float expected = 500.0f - 20.0f;
    return expect(near(scene.container->scroll_y(), expected),
                  "a drag pans the zoomed content by its delta");
}

bool focal_point_anchoring() {
    ZoomScene scene;
    scene.container->set_zoomable(true);
    scene.container->set_content_size(200.0f, 200.0f);
    tessera::ui::scroll_to(*scene.container, 20.0f, 30.0f);
    const float focus_x = 40.0f;
    const float focus_y = 25.0f;
    const float content_x_before =
        (focus_x + scene.container->scroll_x()) / scene.container->zoom();
    const float content_y_before =
        (focus_y + scene.container->scroll_y()) / scene.container->zoom();
    const tessera::ui::ScrollZoomState out =
        tessera::ui::scroll_zoom_about(*scene.container, 2.0f, focus_x, focus_y);
    if (!expect(near(out.zoom, 2.0f), "requested scale applies")) {
        return false;
    }
    const float content_x_after = (focus_x + out.scroll_x) / out.zoom;
    const float content_y_after = (focus_y + out.scroll_y) / out.zoom;
    if (!expect(near(content_x_before, content_x_after), "the focal x point stays anchored") ||
        !expect(near(content_y_before, content_y_after), "the focal y point stays anchored")) {
        return false;
    }
    if (!expect(tessera::ui::apply_scroll_zoom(*scene.container, 2.0f, focus_x, focus_y),
                "apply_scroll_zoom stores the result") ||
        !expect(near(scene.container->zoom(), 2.0f) &&
                    near(scene.container->scroll_x(), out.scroll_x) &&
                    near(scene.container->scroll_y(), out.scroll_y),
                "the stored offset is the anchored one")) {
        return false;
    }
    // Repeating the same request is a no-op (idle does not drift the offset).
    return expect(!tessera::ui::apply_scroll_zoom(*scene.container, 2.0f, focus_x, focus_y),
                  "a repeated request changes nothing");
}

bool clamp_limits_and_cancel() {
    ZoomScene scene;
    scene.container->set_zoomable(true);
    if (!expect(tessera::ui::apply_scroll_zoom(*scene.container, 100.0f, 40.0f, 40.0f),
                "zooming past the max applies the clamp") ||
        !expect(near(scene.container->zoom(), 4.0f), "zoom stops at maxZoom")) {
        return false;
    }
    const float offset_at_max = scene.container->scroll_x();
    if (!expect(!tessera::ui::apply_scroll_zoom(*scene.container, 50.0f, 40.0f, 40.0f),
                "a further pinch at the max changes nothing") ||
        !expect(near(scene.container->scroll_x(), offset_at_max),
                "the offset stays put at the max")) {
        return false;
    }
    scene.container->set_zoom_limits(1.0f, 4.0f);
    if (!expect(tessera::ui::apply_scroll_zoom(*scene.container, 0.01f, 40.0f, 40.0f),
                "zooming below the min applies the clamp") ||
        !expect(near(scene.container->zoom(), 1.0f), "zoom stops at minZoom")) {
        return false;
    }
    return expect(!tessera::ui::apply_scroll_zoom(*scene.container, 0.5f, 40.0f, 40.0f),
                  "a further pinch-out at the min changes nothing");
}

bool pinch_stream_zooms_and_cancels() {
    ZoomScene scene;
    scene.container->set_zoomable(true);
    Harness harness;

    harness.feed(scene.root, pointer_event(InputEventType::PointerDown, 35.0f, 35.0f, 0.0, 1));
    harness.feed(scene.root, pointer_event(InputEventType::PointerDown, 65.0f, 35.0f, 0.0, 2));
    // One pointer moves beyond the recognition threshold: Pinch Began, scale already 40/30. The
    // claim consumes that movement, so it does not jump the zoom.
    harness.feed(scene.root, pointer_event(InputEventType::PointerMove, 25.0f, 35.0f, 0.1, 1));
    if (!expect(harness.pinch_events(GesturePhase::Began) == 1, "pinch begins") ||
        !expect(near(scene.container->zoom(), 1.0f), "the claim movement does not zoom")) {
        return false;
    }
    // The second pointer completes a 50 px span: 50/40 relative to the claim scale 40/30 gives a
    // 1.25x zoom.
    harness.feed(scene.root, pointer_event(InputEventType::PointerMove, 75.0f, 35.0f, 0.2, 2));
    if (!expect(harness.pinch_events(GesturePhase::Changed) == 1, "pinch changes") ||
        !expect(near(scene.container->zoom(), 1.25f), "pinch scales the container")) {
        return false;
    }
    // Zoom far past the maximum: it clamps and the offset stays inside the scaled range.
    harness.feed(scene.root, pointer_event(InputEventType::PointerMove, 400.0f, 35.0f, 0.3, 2));
    if (!expect(near(scene.container->zoom(), 4.0f), "the pulse clamps at maxZoom") ||
        !expect(scene.container->scroll_x() <= tessera::ui::max_scroll_x(*scene.container) + 0.001f,
                "the anchored offset is clamped")) {
        return false;
    }
    // Pinching further changes nothing, and canceling keeps the scale reached so far.
    harness.feed(scene.root, pointer_event(InputEventType::PointerMove, 500.0f, 35.0f, 0.4, 2));
    if (!expect(near(scene.container->zoom(), 4.0f), "a pinch at the limit changes nothing")) {
        return false;
    }
    harness.feed(scene.root, pointer_event(InputEventType::PointerCancel, 500.0f, 35.0f, 0.5, 2));
    harness.feed(scene.root, pointer_event(InputEventType::PointerCancel, 25.0f, 35.0f, 0.5, 1));
    if (!expect(harness.pinch_events(GesturePhase::Canceled) == 1, "cancel reaches the callback") ||
        !expect(near(scene.container->zoom(), 4.0f), "cancel keeps the reached scale")) {
        return false;
    }
    const float offset = scene.container->scroll_y();
    harness.feed(scene.root, pointer_event(InputEventType::PointerMove, 25.0f, 200.0f, 0.6, 1));
    return expect(near(scene.container->scroll_y(), offset), "moves after a cancel do not zoom");
}

bool non_zoomable_ignores_pinch() {
    ZoomScene scene{false};
    Harness harness;
    harness.feed(scene.root, pointer_event(InputEventType::PointerDown, 35.0f, 35.0f, 0.0, 1));
    harness.feed(scene.root, pointer_event(InputEventType::PointerDown, 65.0f, 35.0f, 0.0, 2));
    harness.feed(scene.root, pointer_event(InputEventType::PointerMove, 25.0f, 35.0f, 0.1, 1));
    harness.feed(scene.root, pointer_event(InputEventType::PointerMove, 75.0f, 35.0f, 0.2, 2));
    return expect(near(scene.container->zoom(), 1.0f), "a plain scroll container ignores pinch") &&
           expect(harness.pinch_events(GesturePhase::Began) == 1,
                  "the gesture callback still sees the pinch");
}

bool transform_and_hit_test() {
    // Content maps to the port as `content * zoom - scroll`; hit testing inverts the same mapping.
    ZoomScene scene;
    scene.container->set_bounds({0, 0, 100, 100});
    scene.child->set_bounds({30, 30, 20, 20});
    scene.container->set_zoomable(true);
    scene.container->set_zoom(2.0f);
    tessera::ui::scroll_to(*scene.container, 20.0f, 10.0f);

    float world_x = 0.0f;
    float world_y = 0.0f;
    scene.container->content_transform().transform_point(30.0f, 30.0f, world_x, world_y);
    if (!expect(near(world_x, 40.0f) && near(world_y, 50.0f),
                "content_transform applies scale then scroll")) {
        return false;
    }
    // (75, 85) is inside the child only after scaling; (35, 35) was inside it before scaling.
    if (!expect(scene.root.hit_test_deep(75.0f, 85.0f) == scene.child,
                "hit testing follows the zoomed child")) {
        return false;
    }
    return expect(scene.root.hit_test_deep(35.0f, 35.0f) != scene.child,
                  "an unscaled point no longer hits the child");
}

bool idle_leaves_state_untouched() {
    ZoomScene scene;
    scene.container->set_zoomable(true);
    scene.container->set_zoom(2.0f);
    tessera::ui::scroll_to(*scene.container, 30.0f, 40.0f);
    const float zoom = scene.container->zoom();
    const float x = scene.container->scroll_x();
    const float y = scene.container->scroll_y();
    Harness harness;
    return expect(near(scene.container->zoom(), zoom) && near(scene.container->scroll_x(), x) &&
                      near(scene.container->scroll_y(), y),
                  "no events leave zoom and offset untouched");
}

} // namespace

int main() {
    struct Case {
        const char* name;
        bool (*run)();
    };
    const Case cases[] = {
        {"defaults_and_limits", defaults_and_limits},
        {"scaled_range_and_pan", scaled_range_and_pan},
        {"focal_point_anchoring", focal_point_anchoring},
        {"clamp_limits_and_cancel", clamp_limits_and_cancel},
        {"pinch_stream_zooms_and_cancels", pinch_stream_zooms_and_cancels},
        {"non_zoomable_ignores_pinch", non_zoomable_ignores_pinch},
        {"transform_and_hit_test", transform_and_hit_test},
        {"idle_leaves_state_untouched", idle_leaves_state_untouched},
    };
    int failures = 0;
    for (const Case& test : cases) {
        if (!test.run()) {
            tessera::testing::err() << "FAIL: " << test.name << "\n";
            ++failures;
        }
    }
    if (failures != 0) {
        tessera::testing::err() << failures << " scroll_zoom case(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "scroll_zoom: all cases passed\n";
    return 0;
}
