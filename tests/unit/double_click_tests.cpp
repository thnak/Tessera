// SPDX-License-Identifier: MIT
//
// DoubleClick synthesis (issue #1328): the second pointer click on one node within the time and
// slop window dispatches EventType::DoubleClick right after that click, bubbling through bindings.
// The click streak continues past the pair (issue #1326) but the event still fires only there.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/click_synthesis.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <memory>

namespace {

using tessera::ui::ClickSynthesizer;
using tessera::ui::Event;
using tessera::ui::EventType;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Node;
using tessera::ui::NodeId;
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
    if (!expect(
            scene.a_double.count == 1,
            "a third click in the window continues the streak but does not re-fire the event")) {
        return false;
    }
    click(router, scene.root, 22, 1.4);
    if (!expect(scene.a_click.count == 4 && scene.a_double.count == 1,
                "nor does a fourth: the event is exactly the streak-2 click")) {
        return false;
    }
    // Too slow, too far, another node: each only restarts the streak, so the count stays at the
    // one event the streak-2 click fired.
    click(router, scene.root, 20, 5.0);
    click(router, scene.root, 20, 6.0);
    if (!expect(scene.a_double.count == 1, "outside the time window is not a double click")) {
        return false;
    }
    click(router, scene.root, 5, 10.0);
    click(router, scene.root, 40, 10.1);
    if (!expect(scene.a_double.count == 1, "outside the slop is not a double click")) {
        return false;
    }
    click(router, scene.root, 20, 20.0);
    click(router, scene.root, 160, 20.1);
    return expect(scene.a_double.count == 1 && scene.root_double.count == 1,
                  "a click on another node is not a double click");
}

// Issue #1326: the streak count and its press-time peek, against literal timestamps (no wall
// clock). `register_click` is the authority; `streak_at_press` must predict it without consuming.
bool click_streak_rules() {
    ClickSynthesizer synth;
    auto click = [&synth](NodeId node, float x, float y, double t) {
        return synth.register_click(node, x, y, t);
    };
    auto peek = [&synth](NodeId node, float x, float y, double t) {
        return synth.streak_at_press(node, x, y, t);
    };

    // A fresh synthesizer peeks 1 anywhere, and peeking consumes nothing.
    if (!expect(peek(2, 20.0f, 20.0f, 1.0) == 1U, "a press with no prior click peeks streak 1") ||
        !expect(click(2, 20.0f, 20.0f, 1.0) == 1U, "the first click is streak 1")) {
        return false;
    }
    // Peek twice, then register: the peek predicted the same streak and did not consume it.
    if (!expect(peek(2, 22.0f, 20.0f, 1.2) == 2U && peek(2, 22.0f, 20.0f, 1.2) == 2U,
                "an in-window press peeks streak 2, repeatably") ||
        !expect(click(2, 22.0f, 20.0f, 1.2) == 2U, "the second click is streak 2") ||
        !expect(peek(2, 22.0f, 20.0f, 1.3) == 3U && peek(2, 22.0f, 20.0f, 1.3) == 3U,
                "a third press peeks streak 3 without consuming it") ||
        !expect(click(2, 22.0f, 20.0f, 1.3) == 3U, "the third click continues the streak") ||
        !expect(click(2, 22.0f, 20.0f, 1.4) == 4U, "and a fourth is streak 4")) {
        return false;
    }
    // Each leg of the window resets: timeout, slop break, different node.
    if (!expect(peek(2, 22.0f, 20.0f, 2.5) == 1U, "a press after the window peeks streak 1") ||
        !expect(click(2, 22.0f, 20.0f, 2.5) == 1U, "a click after the window restarts at 1") ||
        !expect(peek(2, 60.0f, 20.0f, 2.6) == 1U, "a press outside the slop peeks streak 1") ||
        !expect(click(2, 60.0f, 20.0f, 2.6) == 1U, "a click outside the slop restarts at 1") ||
        !expect(click(3, 60.0f, 20.0f, 2.7) == 1U, "a click on another node restarts at 1")) {
        return false;
    }
    // The window edges are inclusive, exactly as the pair rule's were.
    synth.clear();
    if (!expect(synth.register_click(2, 20.0f, 20.0f, 1.0) == 1U &&
                    synth.register_click(2, 28.0f, 20.0f, 1.5) == 2U,
                "a click exactly at the window edge (0.5 s, 8 px) continues the streak")) {
        return false;
    }
    // A backwards timestamp never continues a streak.
    ClickSynthesizer backwards;
    (void)backwards.register_click(2, 20.0f, 20.0f, 2.0);
    return expect(backwards.register_click(2, 20.0f, 20.0f, 1.0) == 1U,
                  "an earlier timestamp restarts the streak");
}

} // namespace

int main() {
    if (!click_streak_rules() || !double_click_rules()) {
        return 1;
    }
    tessera::testing::out() << "double_click: ok\n";
    return 0;
}
