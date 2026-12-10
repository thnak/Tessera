// SPDX-License-Identifier: MIT
//
// Keyboard scrolling (issue #1402, docs/specs/interaction-defaults-v1.md section 7.2): arrows move
// one wheel step, Page Up / Down 90% of the scrollport, Home / End jump to the edge; the container
// is the focused node's, else the hovered one; a consumed key, a modifier, a non-scrolling axis and
// a `contain` edge all leave the offset alone. Deterministic: scripted events, a fixed dt.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <cmath>
#include <memory>

namespace {

using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Modifier;
using tessera::ui::Node;
namespace key = tessera::ui::key;

constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "key_scroll: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) < 0.5f;
}

InputEvent key_down(tessera::ui::KeyCode code, Modifier modifiers = Modifier::None) {
    InputEvent event;
    event.type = InputEventType::KeyDown;
    event.key = code;
    event.modifiers = modifiers;
    return event;
}

// A key handler that consumes everything, like a text field.
struct KeyEater final : Node {
    using Node::Node;
    void on_event(tessera::ui::Event& event) override {
        if (event.type == tessera::ui::EventType::KeyDown) {
            event.handled = true;
        }
        Node::on_event(event);
    }
};

// root > scroller (100x200, 1000 px tall, 300 px wide content) > item (focusable).
struct Scene {
    Node root{1};
    Node* scroller = nullptr;
    Node* item = nullptr;
    Scene() {
        root.set_bounds({0, 0, 400, 400});
        auto s = std::make_unique<Node>(2);
        s->set_bounds({0, 0, 100, 200});
        s->set_scrollable_y(true);
        s->set_scrollable_x(true);
        s->set_content_size(300.0f, 1000.0f);
        auto i = std::make_unique<Node>(3);
        i->set_bounds({0, 0, 100, 50});
        i->set_focusable(true);
        item = &s->add_child(std::move(i));
        scroller = &root.add_child(std::move(s));
    }
};

bool keys_move_the_focused_container() {
    Scene scene;
    InputRouter router;
    router.focus_manager().set_root(scene.root);
    (void)router.focus_manager().request_focus(scene.item);

    (void)router.dispatch(scene.root, key_down(key::kArrowDown));
    if (!expect(near(scene.scroller->scroll_y(), 40.0f), "arrow down is one 40 px step")) {
        return false;
    }
    (void)router.dispatch(scene.root, key_down(key::kArrowUp));
    if (!expect(near(scene.scroller->scroll_y(), 0.0f), "arrow up goes back")) {
        return false;
    }
    (void)router.dispatch(scene.root, key_down(key::kArrowRight));
    if (!expect(near(scene.scroller->scroll_x(), 40.0f), "arrow right is one horizontal step")) {
        return false;
    }
    (void)router.dispatch(scene.root, key_down(key::kPageDown));
    if (!expect(near(scene.scroller->scroll_y(), 180.0f), "page down is 90% of the 200 px port")) {
        return false;
    }
    (void)router.dispatch(scene.root, key_down(key::kPageUp));
    if (!expect(near(scene.scroller->scroll_y(), 0.0f), "page up goes back a page")) {
        return false;
    }
    (void)router.dispatch(scene.root, key_down(key::kEnd));
    if (!expect(near(scene.scroller->scroll_y(), 800.0f), "end jumps to the bottom")) {
        return false;
    }
    (void)router.dispatch(scene.root, key_down(key::kArrowDown));
    if (!expect(near(scene.scroller->scroll_y(), 800.0f), "arrow down at the edge stays")) {
        return false;
    }
    (void)router.dispatch(scene.root, key_down(key::kHome));
    return expect(near(scene.scroller->scroll_y(), 0.0f), "home jumps to the top");
}

bool hovered_container_without_focus() {
    Scene scene;
    InputRouter router;
    InputEvent move;
    move.type = InputEventType::PointerMove;
    move.x = 10.0f;
    move.y = 10.0f;
    (void)router.dispatch(scene.root, move);
    (void)router.dispatch(scene.root, key_down(key::kArrowDown));
    return expect(near(scene.scroller->scroll_y(), 40.0f),
                  "with nothing focused the key scrolls the container under the pointer");
}

bool keys_that_stay_out() {
    Scene scene;
    InputRouter router;
    router.focus_manager().set_root(scene.root);
    (void)router.focus_manager().request_focus(scene.item);
    (void)router.dispatch(scene.root, key_down(key::kArrowDown, Modifier::Control));
    (void)router.dispatch(scene.root, key_down(key::kArrowDown, Modifier::Shift));
    if (!expect(near(scene.scroller->scroll_y(), 0.0f), "a modified key does not scroll")) {
        return false;
    }
    // A handler that consumes the key (a text field) keeps it.
    Node root(10);
    root.set_bounds({0, 0, 400, 400});
    auto s = std::make_unique<Node>(11);
    s->set_bounds({0, 0, 100, 200});
    s->set_scrollable_y(true);
    s->set_content_size(100.0f, 1000.0f);
    auto eater = std::make_unique<KeyEater>(12);
    eater->set_bounds({0, 0, 100, 50});
    eater->set_focusable(true);
    Node& field = s->add_child(std::move(eater));
    Node& scroller = root.add_child(std::move(s));
    InputRouter second;
    second.focus_manager().set_root(root);
    (void)second.focus_manager().request_focus(&field);
    (void)second.dispatch(root, key_down(key::kArrowDown));
    if (!expect(near(scroller.scroll_y(), 0.0f), "a field that consumes the key keeps it")) {
        return false;
    }
    // An axis the container does not scroll leaves it alone.
    Scene vertical_only;
    vertical_only.scroller->set_scrollable_x(false);
    InputRouter third;
    third.focus_manager().set_root(vertical_only.root);
    (void)third.focus_manager().request_focus(vertical_only.item);
    (void)third.dispatch(vertical_only.root, key_down(key::kArrowRight));
    return expect(near(vertical_only.scroller->scroll_x(), 0.0f),
                  "arrow right on a vertical-only container does nothing");
}

bool chaining_follows_overscroll_behavior() {
    // outer (scrolls) > inner (scrolls, at its bottom) > item
    const auto build = [](bool contain, Node& root, Node*& outer, Node*& inner, Node*& item) {
        root.set_bounds({0, 0, 400, 400});
        auto o = std::make_unique<Node>(2);
        o->set_bounds({0, 0, 200, 300});
        o->set_scrollable_y(true);
        o->set_content_size(200.0f, 900.0f);
        auto i = std::make_unique<Node>(3);
        i->set_bounds({0, 0, 100, 100});
        i->set_scrollable_y(true);
        i->set_content_size(100.0f, 300.0f);
        if (contain) {
            i->set_overscroll_behavior(tessera::ui::OverscrollBehavior::Contain);
        }
        auto it = std::make_unique<Node>(4);
        it->set_bounds({0, 0, 50, 20});
        it->set_focusable(true);
        item = &i->add_child(std::move(it));
        inner = &o->add_child(std::move(i));
        outer = &root.add_child(std::move(o));
    };
    for (const bool contain : {false, true}) {
        Node root(1);
        Node* outer = nullptr;
        Node* inner = nullptr;
        Node* item = nullptr;
        build(contain, root, outer, inner, item);
        InputRouter router;
        router.focus_manager().set_root(root);
        // Focusing scrolls the item into view, so move the inner container to its end afterwards.
        (void)router.focus_manager().request_focus(item);
        (void)tessera::ui::scroll_to(*inner, 0.0f, 200.0f); // its maximum
        (void)tessera::ui::scroll_to(*outer, 0.0f, 0.0f);
        (void)router.dispatch(root, key_down(key::kArrowDown));
        if (contain) {
            if (!expect(near(outer->scroll_y(), 0.0f), "contain keeps the key at the inner edge")) {
                return false;
            }
        } else if (!expect(near(outer->scroll_y(), 40.0f),
                           "an exhausted inner container hands the key to the outer one")) {
            return false;
        }
    }
    return true;
}

bool smooth_router_eases() {
    Scene scene;
    InputRouter router;
    router.set_wheel_smoothing(true);
    router.focus_manager().set_root(scene.root);
    (void)router.focus_manager().request_focus(scene.item);
    (void)router.dispatch(scene.root, key_down(key::kArrowDown));
    if (!expect(near(scene.scroller->scroll_y(), 0.0f) && scene.scroller->scroll_animation_active(),
                "with smoothing on, an arrow starts an eased move")) {
        return false;
    }
    for (int i = 0; i < 40 && scene.scroller->scroll_animation_active(); ++i) {
        (void)tessera::ui::advance_scroll_animation(*scene.scroller, kStep);
    }
    return expect(near(scene.scroller->scroll_y(), 40.0f), "and lands on the step");
}

} // namespace

int main() {
    int failures = 0;
    const auto check = [&failures](bool condition) {
        if (!condition) {
            ++failures;
        }
    };
    check(keys_move_the_focused_container());
    check(hovered_container_without_focus());
    check(keys_that_stay_out());
    check(chaining_follows_overscroll_behavior());
    check(smooth_router_eases());
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "key_scroll: ok\n";
    return 0;
}
