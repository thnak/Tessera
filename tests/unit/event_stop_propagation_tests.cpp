// SPDX-License-Identifier: MIT
//
// ADR-100: a generated binding receives a read-only event, and the one thing it may ask of it is to
// end the propagation (`e.stopPropagation()`). The request must survive the node-space copy a
// pointer event's binding gets, stop the bubble to ancestors' bindings, and leave a binding that
// does not ask untouched.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

#include <memory>

namespace {

using tessera::ui::Event;
using tessera::ui::EventType;
using tessera::ui::Node;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "event_stop_propagation: " << message << "\n";
        ++failures;
    }
}

struct Probe {
    int runs = 0;
    bool stop = false;
};

void on_event(void* context, const Event& event) {
    auto* probe = static_cast<Probe*>(context);
    ++probe->runs;
    if (probe->stop) {
        event.stop_propagation();
    }
}

struct Scene {
    Node root{1};
    Node* parent = nullptr;
    Node* child = nullptr;
    Probe root_probe;
    Probe parent_probe;
    Probe child_probe;

    Scene() {
        root.set_bounds({0, 0, 200, 200});
        auto parent_node = std::make_unique<Node>(2);
        parent_node->set_bounds({0, 0, 150, 150});
        parent = &root.add_child(std::move(parent_node));
        auto child_node = std::make_unique<Node>(3);
        child_node->set_bounds({10, 10, 50, 50});
        child = &parent->add_child(std::move(child_node));
        root.bind_event(EventType::Click, &on_event, &root_probe);
        parent->bind_event(EventType::Click, &on_event, &parent_probe);
        child->bind_event(EventType::Click, &on_event, &child_probe);
    }

    void click() {
        Event event;
        event.type = EventType::Click;
        event.x = 20.0f;
        event.y = 20.0f;
        (void)tessera::ui::dispatch_event_to(*child, event);
        last_stopped = event.stopped;
    }

    bool last_stopped = false;
};

void test_unstopped_click_bubbles() {
    Scene scene;
    scene.click();
    expect(scene.child_probe.runs == 1 && scene.parent_probe.runs == 1 &&
               scene.root_probe.runs == 1,
           "a binding that does not ask lets the click bubble to every ancestor");
    expect(!scene.last_stopped, "nothing stopped the event");
}

void test_binding_stops_the_bubble() {
    Scene scene;
    scene.parent_probe.stop = true;
    scene.click();
    expect(scene.child_probe.runs == 1 && scene.parent_probe.runs == 1,
           "the child and the stopping parent ran");
    expect(scene.root_probe.runs == 0, "the root's binding never ran past the stop");
    expect(scene.last_stopped, "the request reached the dispatched event");
}

void test_target_binding_stops_before_bubbling() {
    Scene scene;
    scene.child_probe.stop = true;
    scene.click();
    expect(scene.child_probe.runs == 1 && scene.parent_probe.runs == 0 &&
               scene.root_probe.runs == 0,
           "a stop on the target node's own binding keeps every ancestor out");
}

} // namespace

int main() {
    test_unstopped_click_bubbles();
    test_binding_stops_the_bubble();
    test_target_binding_stops_before_bubbling();
    return failures == 0 ? 0 : 1;
}
