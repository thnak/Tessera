// SPDX-License-Identifier: MIT

// Gesture props in the scene and InputPump (issue #1861, docs/specs/scroll-and-gestures-v1.md
// section 5.3): synthetic multi-touch streams reach the Tap/DoubleTap/Drag/Swipe/Pinch/Rotate
// bindings with a GestureEvent payload, capture forms run in capture order and can claim a gesture
// with stop_propagation, and a handler's prevent_default suppresses the scroll-pan default.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/gesture.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/event_payloads.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/layout/touch_action.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Event;
using tessera::ui::EventType;
using tessera::ui::GestureEvent;
using tessera::ui::GestureEventInfo;
using tessera::ui::GesturePhase;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputPump;
using tessera::ui::Node;
using tessera::ui::PointerKind;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "gesture_scene: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) <= 0.01f;
}

InputEvent pointer(InputEventType type, float x, float y, double timestamp_s,
                   std::uint32_t pointer_id = 1, PointerKind kind = PointerKind::Touch,
                   bool primary = true) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.timestamp_s = timestamp_s;
    event.pointer_id = pointer_id;
    event.pointer_kind = kind;
    event.is_primary = primary;
    return event;
}

struct PayloadLog {
    std::vector<GestureEventInfo> events;
};

void collect_payload(void* context, const Event& event) {
    static_cast<PayloadLog*>(context)->events.push_back(tessera::ui::gesture_event_info(event));
}

struct Harness {
    Harness() {
        pump.enable_gestures();
    }

    void feed(Node& root, const InputEvent& event) {
        pump.queue().push(event);
        pump.pump(root, loop);
    }

    ManualClock clock;
    RuntimeLoop loop{clock};
    InputPump pump;
};

struct Scene {
    Scene() {
        root.set_bounds({0, 0, 300, 200});
        auto child_owner = std::make_unique<Node>(2);
        child = child_owner.get();
        child->set_bounds({10, 10, 80, 80});
        root.add_child(std::move(child_owner));
    }

    Node root{1};
    Node* child = nullptr;
};

bool tap_and_double_tap_props() {
    Scene scene;
    Harness harness;
    PayloadLog taps;
    PayloadLog doubles;
    scene.child->bind_event(EventType::Tap, &collect_payload, &taps);
    scene.child->bind_event(EventType::DoubleTap, &collect_payload, &doubles);

    harness.feed(scene.root, pointer(InputEventType::PointerDown, 20.0f, 20.0f, 0.0));
    harness.feed(scene.root, pointer(InputEventType::PointerUp, 20.0f, 20.0f, 0.05));
    if (!expect(taps.events.size() == 1, "one tap scene event") ||
        !expect(taps.events[0].phase == GesturePhase::Ended, "tap phase is ended") ||
        !expect(near(taps.events[0].x, 10.0f) && near(taps.events[0].y, 10.0f),
                "tap position is node-local") ||
        !expect(taps.events[0].pointer_kind == PointerKind::Touch, "tap pointer kind") ||
        !expect(near(taps.events[0].scale, 1.0f) && near(taps.events[0].rotation, 0.0f),
                "tap scale/rotation defaults")) {
        return false;
    }

    harness.feed(scene.root, pointer(InputEventType::PointerDown, 20.0f, 20.0f, 0.10));
    harness.feed(scene.root, pointer(InputEventType::PointerUp, 20.0f, 20.0f, 0.15));
    if (!expect(doubles.events.size() == 1, "one double-tap scene event") ||
        !expect(doubles.events[0].phase == GesturePhase::Ended, "double-tap phase") ||
        !expect(taps.events.size() == 1, "the second tap fires double-tap, not tap")) {
        return false;
    }

    harness.feed(scene.root,
                 pointer(InputEventType::PointerDown, 20.0f, 20.0f, 1.0, 2, PointerKind::Pen));
    harness.feed(scene.root,
                 pointer(InputEventType::PointerUp, 20.0f, 20.0f, 1.05, 2, PointerKind::Pen));
    return expect(taps.events.size() == 2 && taps.events[1].pointer_kind == PointerKind::Pen,
                  "a pen tap carries pointerKind pen");
}

bool drag_and_swipe_props() {
    Scene scene;
    Harness harness;
    PayloadLog drags;
    PayloadLog swipes;
    scene.child->bind_event(EventType::Drag, &collect_payload, &drags);
    scene.child->bind_event(EventType::Swipe, &collect_payload, &swipes);

    harness.feed(scene.root, pointer(InputEventType::PointerDown, 20.0f, 20.0f, 0.0));
    harness.feed(scene.root, pointer(InputEventType::PointerMove, 30.0f, 20.0f, 0.10));
    harness.feed(scene.root, pointer(InputEventType::PointerMove, 60.0f, 20.0f, 0.20));
    harness.feed(scene.root, pointer(InputEventType::PointerUp, 60.0f, 20.0f, 0.30));
    if (!expect(drags.events.size() == 3, "drag reaches the scene with three phases") ||
        !expect(drags.events[0].phase == GesturePhase::Began &&
                    drags.events[1].phase == GesturePhase::Changed &&
                    drags.events[2].phase == GesturePhase::Ended,
                "drag phase order") ||
        !expect(near(drags.events[1].x, 50.0f) && near(drags.events[1].y, 10.0f),
                "drag position is node-local") ||
        !expect(near(drags.events[1].velocity_x, 300.0f),
                "drag reports the pointer velocity in px/s") ||
        !expect(near(drags.events[1].scale, 1.0f) && near(drags.events[1].rotation, 0.0f),
                "drag scale/rotation defaults") ||
        !expect(swipes.events.empty(), "a slow drag does not claim swipe")) {
        return false;
    }

    harness.feed(scene.root, pointer(InputEventType::PointerDown, 20.0f, 20.0f, 1.0));
    harness.feed(scene.root, pointer(InputEventType::PointerMove, 120.0f, 20.0f, 1.05));
    harness.feed(scene.root, pointer(InputEventType::PointerUp, 120.0f, 20.0f, 1.10));
    return expect(swipes.events.size() == 2, "swipe reaches the scene began/ended") &&
           expect(swipes.events[0].phase == GesturePhase::Began &&
                      swipes.events[1].phase == GesturePhase::Ended,
                  "swipe phase order") &&
           expect(near(swipes.events[0].x, 110.0f) && swipes.events[0].velocity_x > 500.0f,
                  "swipe position and velocity");
}

bool pinch_and_rotate_props() {
    const auto run = [](bool allowed, std::size_t& pinches, std::size_t& rotates,
                        GestureEventInfo& first_pinch, GestureEventInfo& last_rotate) {
        Scene scene;
        if (!allowed) {
            scene.child->set_touch_action(tessera::ui::style::parse_touch_action("manipulation"));
        }
        Harness harness;
        PayloadLog pinch_log;
        PayloadLog rotate_log;
        scene.child->bind_event(EventType::Pinch, &collect_payload, &pinch_log);
        scene.child->bind_event(EventType::Rotate, &collect_payload, &rotate_log);

        harness.feed(scene.root, pointer(InputEventType::PointerDown, 20.0f, 20.0f, 0.0, 1));
        harness.feed(scene.root, pointer(InputEventType::PointerDown, 60.0f, 20.0f, 0.05, 2,
                                         PointerKind::Touch, false));
        harness.feed(scene.root, pointer(InputEventType::PointerMove, 10.0f, 20.0f, 0.10, 1));
        harness.feed(scene.root, pointer(InputEventType::PointerMove, 70.0f, 20.0f, 0.15, 2,
                                         PointerKind::Touch, false));
        harness.feed(scene.root, pointer(InputEventType::PointerMove, 10.0f, 10.0f, 0.20, 1));
        harness.feed(scene.root, pointer(InputEventType::PointerMove, 70.0f, 30.0f, 0.25, 2,
                                         PointerKind::Touch, false));
        harness.feed(scene.root, pointer(InputEventType::PointerUp, 10.0f, 10.0f, 0.30, 1));
        pinches = pinch_log.events.size();
        rotates = rotate_log.events.size();
        if (pinches > 0) {
            first_pinch = pinch_log.events.front();
        }
        if (rotates > 0) {
            last_rotate = rotate_log.events.back();
        }
    };

    std::size_t pinches = 0;
    std::size_t rotates = 0;
    GestureEventInfo first{};
    GestureEventInfo last_rotate{};
    run(true, pinches, rotates, first, last_rotate);
    if (!expect(pinches == 5, "pinch reaches the scene began/changed/ended") ||
        !expect(rotates == 5, "rotate reaches the scene began/changed/ended") ||
        !expect(first.phase == GesturePhase::Began, "pinch begins") ||
        !expect(near(first.x, 25.0f) && near(first.y, 10.0f),
                "pinch position is the midpoint in node space") ||
        !expect(first.scale > 1.2f && first.pointer_kind == PointerKind::Touch,
                "pinch scale and pointer kind") ||
        !expect(last_rotate.phase == GesturePhase::Ended && last_rotate.rotation > 0.2f,
                "rotate reports the angle in radians")) {
        return false;
    }

    run(false, pinches, rotates, first, last_rotate);
    return expect(pinches == 0 && rotates == 0,
                  "touch-action manipulation refuses pinch and rotate scene events");
}

bool capture_claim_and_order() {
    Node root(1);
    root.set_bounds({0, 0, 100, 100});
    auto child_owner = std::make_unique<Node>(2);
    Node& child = *child_owner;
    child.set_bounds({10, 10, 50, 50});
    root.add_child(std::move(child_owner));

    std::vector<std::string> log;
    std::vector<float> local_x;
    struct Entry {
        std::vector<std::string>* log = nullptr;
        std::vector<float>* xs = nullptr;
        const char* label = "";
        bool stop = false;
        bool prevent = false;
    };
    const auto handler = [](void* context, const Event& event) {
        auto* entry = static_cast<Entry*>(context);
        entry->log->push_back(entry->label);
        entry->xs->push_back(tessera::ui::gesture_event_info(event).x);
        if (entry->stop) {
            event.stop_propagation();
        }
        if (entry->prevent) {
            event.prevent_default = true;
        }
    };
    Entry root_capture{&log, &local_x, "root-capture"};
    Entry child_capture{&log, &local_x, "child-capture"};
    Entry child_target{&log, &local_x, "child-target"};
    Entry root_bubble{&log, &local_x, "root-bubble"};
    root.bind_capture_event(EventType::Drag, +handler, &root_capture);
    child.bind_capture_event(EventType::Drag, +handler, &child_capture);
    child.bind_event(EventType::Drag, +handler, &child_target);
    root.bind_event(EventType::Drag, +handler, &root_bubble);

    GestureEvent gesture;
    gesture.kind = tessera::ui::GestureKind::Drag;
    gesture.phase = GesturePhase::Changed;
    gesture.x = 20.0f;
    gesture.y = 30.0f;
    gesture.pointer_kind = PointerKind::Touch;
    Event event;
    event.type = EventType::Drag;
    event.x = 20.0f;
    event.y = 30.0f;
    event.pointer_kind = PointerKind::Touch;
    event.gesture = &gesture;
    (void)tessera::ui::dispatch_event_to(child, event);
    const std::vector<std::string> expected{"root-capture", "child-capture", "child-target",
                                            "root-bubble"};
    if (!expect(log == expected, "capture, target and bubble order for a gesture event") ||
        !expect(local_x.size() == 4 && near(local_x[0], 20.0f) && near(local_x[1], 10.0f) &&
                    near(local_x[2], 10.0f) && near(local_x[3], 20.0f),
                "each binding reads x in its own node's box space")) {
        return false;
    }

    log.clear();
    root_capture.stop = true;
    const Event copy = event;
    event.stopped = false;
    event.prevent_default = false;
    (void)tessera::ui::dispatch_event_to(child, event);
    if (!expect(log.size() == 1 && log[0] == "root-capture",
                "a capture binding claims the gesture with stop_propagation") ||
        !expect(event.stopped, "the stop request is visible on the dispatched event")) {
        return false;
    }

    log.clear();
    root_capture.stop = false;
    child_capture.prevent = true;
    event.stopped = false;
    event.prevent_default = false;
    (void)tessera::ui::dispatch_event_to(child, event);
    return expect(log.size() == 4 && event.prevent_default,
                  "a target capture binding sets prevent_default without ending propagation") &&
           expect(copy.type == EventType::Drag && copy.gesture == &gesture,
                  "the borrowed gesture payload survives a copy");
}

struct DragHandler {
    std::vector<std::string>* order = nullptr;
    const char* label = "";
    bool prevent = false;
    bool stop = false;
    int count = 0;
};

void on_drag_handler(void* context, const Event& event) {
    auto* handler = static_cast<DragHandler*>(context);
    ++handler->count;
    if (handler->order != nullptr) {
        handler->order->push_back(handler->label);
    }
    if (handler->prevent) {
        event.prevent_default = true;
    }
    if (handler->stop) {
        event.stop_propagation();
    }
}

struct ScrollScene {
    ScrollScene() {
        root.set_bounds({0, 0, 300, 200});
        auto container_owner = std::make_unique<Node>(2);
        container = container_owner.get();
        container->set_bounds({0, 0, 200, 200});
        container->set_scrollable_y(true);
        container->set_content_size(200.0f, 500.0f);
        root.add_child(std::move(container_owner));
        auto child_owner = std::make_unique<Node>(3);
        child = child_owner.get();
        child->set_bounds({20, 20, 40, 40});
        container->add_child(std::move(child_owner));
    }

    Node root{1};
    Node* container = nullptr;
    Node* child = nullptr;
};

bool slow_upward_drag(Harness& harness, Node& root) {
    harness.feed(root, pointer(InputEventType::PointerDown, 30.0f, 50.0f, 0.0));
    harness.feed(root, pointer(InputEventType::PointerMove, 30.0f, 40.0f, 0.10));
    harness.feed(root, pointer(InputEventType::PointerMove, 30.0f, 30.0f, 0.20));
    harness.feed(root, pointer(InputEventType::PointerUp, 30.0f, 30.0f, 0.30));
    return true;
}

bool scroll_ancestor_conflict() {
    {
        ScrollScene scene;
        Harness harness;
        PayloadLog child_log;
        PayloadLog container_log;
        scene.child->bind_event(EventType::Drag, &collect_payload, &child_log);
        scene.container->bind_event(EventType::Drag, &collect_payload, &container_log);
        (void)slow_upward_drag(harness, scene.root);
        if (!expect(near(scene.container->scroll_y(), 10.0f),
                    "an unclaimed drag still pans the scroll ancestor") ||
            !expect(child_log.events.size() == 3 && container_log.events.size() == 3,
                    "the target and the bubbling ancestor both see the drag")) {
            return false;
        }
    }
    {
        ScrollScene scene;
        Harness harness;
        DragHandler child;
        child.prevent = true;
        scene.child->bind_event(EventType::Drag, &on_drag_handler, &child);
        (void)slow_upward_drag(harness, scene.root);
        if (!expect(child.count == 3, "the target handler still sees every drag event") ||
            !expect(near(scene.container->scroll_y(), 0.0f),
                    "prevent_default on the drag suppresses the scroll-pan default")) {
            return false;
        }
    }
    {
        ScrollScene scene;
        Harness harness;
        std::vector<std::string> order;
        DragHandler child;
        child.order = &order;
        child.label = "child";
        DragHandler container_capture;
        container_capture.label = "container-capture";
        container_capture.stop = true;
        container_capture.prevent = true;
        DragHandler container_bubble;
        container_bubble.order = &order;
        container_bubble.label = "container";
        scene.child->bind_event(EventType::Drag, &on_drag_handler, &child);
        scene.container->bind_capture_event(EventType::Drag, &on_drag_handler, &container_capture);
        scene.container->bind_event(EventType::Drag, &on_drag_handler, &container_bubble);
        (void)slow_upward_drag(harness, scene.root);
        if (!expect(child.count == 0 && container_bubble.count == 0,
                    "a capture claim stops the target and bubble handlers") ||
            !expect(container_capture.count == 3, "the capture handler sees every drag phase") ||
            !expect(near(scene.container->scroll_y(), 0.0f),
                    "the claimant's prevent_default suppresses the pan") ||
            !expect(order.empty(), "no bubble handler runs after the capture claim")) {
            return false;
        }
    }
    {
        ScrollScene scene;
        Harness harness;
        std::vector<std::string> order;
        DragHandler child;
        child.order = &order;
        child.label = "child";
        DragHandler container;
        container.order = &order;
        container.label = "container";
        scene.child->bind_event(EventType::Drag, &on_drag_handler, &child);
        scene.container->bind_event(EventType::Drag, &on_drag_handler, &container);
        (void)slow_upward_drag(harness, scene.root);
        if (!expect(order.size() == 6, "six bubble deliveries for three phases") ||
            !expect(order[0] == "child" && order[1] == "container" && order[4] == "child" &&
                        order[5] == "container",
                    "the innermost target runs before its ancestor in the bubble phase")) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    if (!tap_and_double_tap_props()) {
        return 1;
    }
    if (!drag_and_swipe_props()) {
        return 2;
    }
    if (!pinch_and_rotate_props()) {
        return 3;
    }
    if (!capture_claim_and_order()) {
        return 4;
    }
    if (!scroll_ancestor_conflict()) {
        return 5;
    }
    tessera::testing::out() << "gesture_scene: ok\n";
    return 0;
}
