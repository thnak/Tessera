// SPDX-License-Identifier: MIT
//
// DoubleClick synthesis (issue #1328): the second pointer click on one node within the time and
// slop window dispatches EventType::DoubleClick right after that click, bubbling through bindings.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <memory>

namespace {

using tessera::ui::Event;
using tessera::ui::EventType;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Node;
using tessera::ui::PointerButton;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "double_click: " << message << "\n";
    }
    return condition;
}

struct Counter {
    int count = 0;
    float x = 0.0f;
};

void on_event(void* context, const Event& event) {
    auto* counter = static_cast<Counter*>(context);
    ++counter->count;
    counter->x = event.x;
}

struct Scene {
    Node root{1};
    Node* a = nullptr;
    Node* b = nullptr;
    Counter a_click;
    Counter a_double;
    Counter root_double;

    Scene() {
        root.set_bounds({0, 0, 300, 100});
        auto a_node = std::make_unique<Node>(2);
        a_node->set_bounds({0, 0, 100, 100});
        a = &root.add_child(std::move(a_node));
        auto b_node = std::make_unique<Node>(3);
        b_node->set_bounds({150, 0, 100, 100});
        b = &root.add_child(std::move(b_node));
        a->bind_event(EventType::Click, &on_event, &a_click);
        a->bind_event(EventType::DoubleClick, &on_event, &a_double);
        root.bind_event(EventType::DoubleClick, &on_event, &root_double);
    }
};

InputEvent pointer(InputEventType type, float x, double t) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = 10.0f;
    event.pointer_id = 1;
    event.button = PointerButton::Left;
    event.is_primary = true;
    event.timestamp_s = t;
    return event;
}

void click(InputRouter& router, Node& root, float x, double t) {
    (void)router.dispatch(root, pointer(InputEventType::PointerDown, x, t));
    (void)router.dispatch(root, pointer(InputEventType::PointerUp, x, t + 0.01));
}

bool double_click_rules() {
    Scene scene;
    InputRouter router;
    click(router, scene.root, 20, 1.0);
    if (!expect(scene.a_click.count == 1 && scene.a_double.count == 0, "one click is not double")) {
        return false;
    }
    click(router, scene.root, 22, 1.2);
    if (!expect(scene.a_click.count == 2 && scene.a_double.count == 1,
                "the second click in the window fires the double click")) {
        return false;
    }
    if (!expect(scene.root_double.count == 1 && scene.a_double.x == 22.0f,
                "it bubbles to the ancestor binding and carries the pointer position")) {
        return false;
    }
    click(router, scene.root, 22, 1.3);
    if (!expect(scene.a_double.count == 1, "a third click starts a new pair")) {
        return false;
    }
    click(router, scene.root, 22, 1.4);
    if (!expect(scene.a_double.count == 2, "the fourth click pairs with the third")) {
        return false;
    }
    // Too slow, too far, another node: each only re-arms.
    click(router, scene.root, 20, 5.0);
    click(router, scene.root, 20, 6.0);
    if (!expect(scene.a_double.count == 2, "outside the time window is not a double click")) {
        return false;
    }
    click(router, scene.root, 5, 10.0);
    click(router, scene.root, 40, 10.1);
    if (!expect(scene.a_double.count == 2, "outside the slop is not a double click")) {
        return false;
    }
    click(router, scene.root, 20, 20.0);
    click(router, scene.root, 160, 20.1);
    return expect(scene.a_double.count == 2 && scene.root_double.count == 2,
                  "a click on another node is not a double click");
}

} // namespace

int main() {
    if (!double_click_rules()) {
        return 1;
    }
    tessera::testing::out() << "double_click: ok\n";
    return 0;
}
