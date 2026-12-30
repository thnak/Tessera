// SPDX-License-Identifier: MIT

// Alt and F10 activation of a menu bar (docs/specs/components/MenuBar.md), headless through the
// InputRouter.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <memory>

namespace {

using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Modifier;
using tessera::ui::Node;
namespace key = tessera::ui::key;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "menubar_activation: " << message << "\n";
        ++failures;
    }
}

Node& add(Node& parent, tessera::ui::NodeId id, bool focusable = true) {
    Node& node = parent.add_child(std::make_unique<Node>(id));
    node.set_focusable(focusable);
    node.set_tab_index(0);
    return node;
}

struct Window {
    Node root{1};
    Node& button = add(root, 2);
    Node& bar = add(root, 3, false);
    Node& file = add(bar, 4);
    Node& edit = add(bar, 5);
    InputRouter router;

    Window() {
        root.set_bounds({0, 0, 200, 200});
        bar.set_role("menubar");
        bar.set_focus_group(Node::FocusGroup::Horizontal);
        router.focus_manager().set_root(root);
        router.focus_manager().request_focus(&button);
    }
    void send(InputEventType type, tessera::ui::KeyCode code, Modifier modifiers = Modifier::None) {
        InputEvent event;
        event.type = type;
        event.key = code;
        event.modifiers = modifiers;
        router.dispatch(root, event);
    }
    void tap(tessera::ui::KeyCode code, Modifier modifiers = Modifier::None) {
        send(InputEventType::KeyDown, code, modifiers);
        send(InputEventType::KeyUp, code, modifiers);
    }
    [[nodiscard]] const Node* focused() {
        return router.focus_manager().focused();
    }
};

void test_f10_and_alt_move_to_the_bar_and_back() {
    for (const tessera::ui::KeyCode code : {key::kAlt, tessera::ui::KeyCode{key::kF1 + 9}}) {
        Window w;
        w.tap(code);
        check(w.focused() == &w.file, "the key focuses the first item of the bar");
        w.tap(key::kArrowRight);
        w.tap(code);
        check(w.focused() == &w.button, "the key again returns to where focus was");
        w.tap(code);
        w.tap(key::kEscape);
        check(w.focused() == &w.button, "Escape returns too");
    }
}

void test_only_a_lone_alt_activates() {
    Window w;
    w.send(InputEventType::KeyDown, key::kAlt, Modifier::Alt);
    w.send(InputEventType::KeyDown, key::kArrowLeft, Modifier::Alt);
    w.send(InputEventType::KeyUp, key::kArrowLeft, Modifier::Alt);
    w.send(InputEventType::KeyUp, key::kAlt);
    check(w.focused() == &w.button, "Alt with another key is a chord, not a tap");

    w.send(InputEventType::KeyDown, key::kAlt);
    InputEvent press;
    press.type = InputEventType::PointerDown;
    w.router.dispatch(w.root, press);
    w.router.focus_manager().request_focus(&w.button);
    w.send(InputEventType::KeyUp, key::kAlt);
    check(w.focused() == &w.button, "Alt held over a press is not a tap");

    w.send(InputEventType::KeyDown, key::kAlt);
    InputEvent blur;
    blur.type = InputEventType::Blur;
    w.router.dispatch(w.root, blur);
    w.send(InputEventType::KeyUp, key::kAlt);
    check(w.focused() != &w.file, "Alt+Tab away is not a tap");

    w.router.focus_manager().request_focus(&w.button);
    w.tap(key::kF1 + 9, Modifier::Shift);
    check(w.focused() == &w.button, "Shift+F10 is the context menu key, not the bar");
    w.send(InputEventType::KeyDown, key::kAlt, Modifier::Control | Modifier::Alt);
    w.send(InputEventType::KeyUp, key::kAlt);
    check(w.focused() == &w.button, "Ctrl+Alt is not a tap");
}

void test_no_bar_leaves_the_keys() {
    Window w;
    w.bar.set_visible(false);
    w.tap(key::kAlt);
    w.tap(key::kF1 + 9);
    check(w.focused() == &w.button, "a hidden bar is not activated");
}

} // namespace

int main() {
    test_f10_and_alt_move_to_the_bar_and_back();
    test_only_a_lone_alt_activates();
    test_no_bar_leaves_the_keys();
    return failures == 0 ? 0 : 1;
}
