// SPDX-License-Identifier: MIT
//
// Gesture event props (issue #1328): `onWheel` bubbles through generated bindings like a click
// and a native listener's `prevent_default` suppresses the ancestor scroll chain; a long press
// claimed by the gesture arena dispatches one scene LongPress event (bubbling through bindings)
// only when the pressed chain hosts a handler, and never suppresses the release click.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/gesture.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Event;
using tessera::ui::EventType;
using tessera::ui::GestureEvent;
using tessera::ui::GestureKind;
using tessera::ui::GesturePhase;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputPump;
using tessera::ui::Modifier;
using tessera::ui::Node;
using tessera::ui::PointerButton;
using tessera::ui::PointerKind;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "wheel_long_press: " << message << "\n";
    }
    return condition;
}

struct Counter {
    int count = 0;
    float x = 0.0f;
    float y = 0.0f;
    float duration = 0.0f;
    float delta_y = 0.0f;
};

void on_event(void* context, const Event& event) {
    auto* counter = static_cast<Counter*>(context);
    ++counter->count;
    counter->x = event.x;
    counter->y = event.y;
    counter->duration = event.hold_duration_s;
    counter->delta_y = event.scroll_y;
}

class ConsumingNode : public Node {
public:
    using Node::Node;

    void on_event(Event& event) override {
        if (consume && event.type == EventType::Wheel) {
            event.prevent_default = true;
        }
    }

    bool consume = false;
};

InputEvent wheel_event(float x, float y, float dy) {
    InputEvent event;
    event.type = InputEventType::Wheel;
    event.x = x;
    event.y = y;
    event.dy = dy;
    event.pointer_id = 9;
    return event;
}

InputEvent pointer_event(InputEventType type, float x, float y, double timestamp_s) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.timestamp_s = timestamp_s;
    event.pointer_id = 1;
    event.pointer_kind = PointerKind::Touch;
    event.button = PointerButton::Left;
    event.is_primary = true;
    event.modifiers = Modifier::Shift;
    return event;
}

void collect_gesture(void* user, const GestureEvent& event) {
    static_cast<std::vector<GestureEvent>*>(user)->push_back(event);
}

bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) <= 0.001f;
}

// Wheel (issue #1328): an ancestor's generated binding hears a wheel over a descendant, and a
// native listener on the descendant cancelling the default stops the ancestor scroll entirely.
// The child is a plain View inside the scroll container (the ordinary-element shape): the wheel
// targets it, bubbles through the container's binding, then scrolls — unless cancelled. The
// second wheel re-aims at the child's scrolled position, as a stationary cursor would sit over
// whatever content moved under it.
bool wheel_bubbles_and_prevent_default() {
    Node root(1);
    root.set_bounds({0, 0, 300, 300});
    auto container_ptr = std::make_unique<Node>(2);
    Node& container = *container_ptr;
    container.set_bounds({0, 0, 200, 200});
    container.set_scrollable_y(true);
    container.set_content_size(200.0f, 500.0f);
    root.add_child(std::move(container_ptr));
    auto child_ptr = std::make_unique<ConsumingNode>(3);
    auto* child = static_cast<ConsumingNode*>(child_ptr.get());
    child->set_bounds({20, 20, 50, 50});
    container.add_child(std::move(child_ptr));

    Counter container_wheel;
    container.bind_event(EventType::Wheel, &on_event, &container_wheel);
    tessera::ui::InputRouter router;

    // Control: nothing cancels, the wheel bubbles to the container binding and scrolls it.
    if (!expect(router.dispatch(root, wheel_event(45.0f, 45.0f, 1.0f)).dispatched,
                "wheel over the child dispatched") ||
        !expect(container_wheel.count == 1 && near(container_wheel.delta_y, 1.0f),
                "the ancestor wheel binding fires with the delta") ||
        !expect(container.scroll_y() > 0.0f, "the unconsumed wheel scrolls the container")) {
        return false;
    }
    const float scrolled = container.scroll_y();

    // The child listener cancels the default: the binding still fires, the scroll does not move.
    child->consume = true;
    const float child_y = child->world_bounds().y + 25.0f;
    if (!expect(router.dispatch(root, wheel_event(45.0f, child_y, 1.0f)).dispatched,
                "prevented wheel still dispatched") ||
        !expect(container_wheel.count == 2, "the ancestor binding still fires") ||
        !expect(near(container.scroll_y(), scrolled),
                "prevent_default suppresses the ancestor scroll")) {
        return false;
    }
    return true;
}

struct PressScene {
    Node root{1};
    Node* child = nullptr;
    Counter child_long;
    Counter root_long;
    Counter child_click;

    PressScene() {
        root.set_bounds({0, 0, 300, 200});
        auto child_ptr = std::make_unique<Node>(2);
        child = child_ptr.get();
        child->set_bounds({10, 10, 80, 80});
        root.add_child(std::move(child_ptr));
        child->bind_event(EventType::LongPress, &on_event, &child_long);
        root.bind_event(EventType::LongPress, &on_event, &root_long);
        child->bind_event(EventType::Click, &on_event, &child_click);
    }
};

void feed(InputPump& pump, RuntimeLoop& loop, Node& root, const InputEvent& event) {
    pump.queue().push(event);
    pump.pump(root, loop);
}

// Long press (issue #1328): a held press fires one scene LongPress at Began (node-local,
// bubbling through bindings), the callback still sees the gesture, release does not re-fire
// it, and the release click is not suppressed.
bool long_press_dispatches_to_scene() {
    PressScene scene;
    ManualClock clock;
    RuntimeLoop loop(clock);
    InputPump pump;
    pump.enable_gestures();
    std::vector<GestureEvent> gestures;
    pump.set_gesture_callback(&collect_gesture, &gestures);

    feed(pump, loop, scene.root, pointer_event(InputEventType::PointerDown, 30.0f, 30.0f, 0.0));
    pump.tick(0.6);
    if (!expect(scene.child_long.count == 1, "the long press fires on the host binding") ||
        !expect(near(scene.child_long.x, 20.0f) && near(scene.child_long.y, 20.0f),
                "the position is in the bound node's box space") ||
        !expect(scene.child_long.duration >= 0.5f, "the held duration is reported") ||
        !expect(scene.root_long.count == 1, "the long press bubbles to the ancestor binding") ||
        !expect(gestures.size() == 1 && gestures[0].kind == GestureKind::LongPress &&
                    gestures[0].phase == GesturePhase::Began,
                "the gesture callback still sees Began")) {
        return false;
    }
    feed(pump, loop, scene.root, pointer_event(InputEventType::PointerUp, 30.0f, 30.0f, 0.7));
    return expect(scene.child_long.count == 1, "release does not re-fire the long press") &&
           expect(scene.child_click.count == 1,
                  "the release click is not suppressed by the long press");
}

// An unhosted chain (no LongPress binding) and a removed target dispatch no scene event, while
// the gesture callback still receives the gesture.
bool long_press_unhosted_and_removed() {
    Node root(1);
    root.set_bounds({0, 0, 300, 200});
    auto child_ptr = std::make_unique<Node>(2);
    Node* child = child_ptr.get();
    child->set_bounds({10, 10, 80, 80});
    root.add_child(std::move(child_ptr));

    ManualClock clock;
    RuntimeLoop loop(clock);
    InputPump pump;
    pump.enable_gestures();
    std::vector<GestureEvent> gestures;
    pump.set_gesture_callback(&collect_gesture, &gestures);

    feed(pump, loop, root, pointer_event(InputEventType::PointerDown, 30.0f, 30.0f, 0.0));
    pump.tick(0.6);
    if (!expect(gestures.size() == 1, "the unhosted long press still reaches the callback")) {
        return false;
    }
    feed(pump, loop, root, pointer_event(InputEventType::PointerUp, 30.0f, 30.0f, 0.7));

    // The pressed node is removed before the tick: resolution fails soft, nothing dispatches.
    Counter orphan_long;
    child->bind_event(EventType::LongPress, &on_event, &orphan_long);
    feed(pump, loop, root, pointer_event(InputEventType::PointerDown, 30.0f, 30.0f, 1.0));
    std::unique_ptr<Node> removed = root.remove_child(*child);
    removed.reset();
    gestures.clear();
    pump.tick(1.6);
    return expect(orphan_long.count == 0, "a removed target dispatches nothing") &&
           expect(gestures.size() == 1, "the callback still sees the orphan gesture");
}

} // namespace

int main() {
    if (!wheel_bubbles_and_prevent_default() || !long_press_dispatches_to_scene() ||
        !long_press_unhosted_and_removed()) {
        return 1;
    }
    tessera::testing::out() << "wheel_long_press: ok\n";
    return 0;
}
