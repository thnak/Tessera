// SPDX-License-Identifier: MIT

// Alt and F10 activation of a menu bar (docs/specs/components/MenuBar.md), a default action of the
// router like Tab. F10, or Alt pressed and released with nothing in between, moves focus to the
// first item of the first `menubar` and remembers where it was; either key again, or Escape, takes
// it back. Inside an open menu the keys are the menu's (MenuBarMenu closes on them).

#include "focus_internal.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

namespace tessera::ui {
namespace {

Node* first_item(Node& node, bool inside_bar) {
    if (!node.rendered()) {
        return nullptr;
    }
    if (inside_bar && node.focusable() && !aria_disabled(node)) {
        return &node;
    }
    const bool bar = inside_bar || node.role_kind() == AriaRole::MenuBar;
    for (const auto& child : node.live_children()) {
        if (Node* found = first_item(*child, bar)) {
            return found;
        }
    }
    return nullptr;
}

Node* find_by_id(Node& node, NodeId id) {
    if (node.id() == id) {
        return &node;
    }
    for (const auto& child : node.live_children()) {
        if (Node* found = find_by_id(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

// Whether `focused` sits in a menu bar, or else in an open menu (a popup is mounted in the overlay
// layer, outside the bar, and keeps these keys: MenuBarMenu closes on them).
struct BarPosition {
    bool in_bar = false;
    bool in_menu = false;
};

BarPosition bar_position(const Node* focused) {
    BarPosition at;
    for (const Node* node = focused; node != nullptr; node = node->parent()) {
        at.in_bar = at.in_bar || node->role_kind() == AriaRole::MenuBar;
        at.in_menu = at.in_menu || node->role_kind() == AriaRole::Menu;
    }
    return at;
}

} // namespace

void InputRouter::leave_menubar(Node& root) {
    Node* const back = menubar_.saved != 0 ? find_by_id(root, menubar_.saved) : nullptr;
    if (back == nullptr || !focus_manager_.request_focus(back)) {
        focus_manager_.clear_focus();
    } else {
        focus_manager_.set_focus_visible(true);
    }
    menubar_.active = false;
}

bool InputRouter::toggle_menubar(Node& root) {
    Node* const focused = focus_manager_.focused();
    const BarPosition at = bar_position(focused);
    if (at.in_menu && !at.in_bar) {
        return false;
    }
    if (at.in_bar) {
        if (!menubar_.active) {
            return false;
        }
        leave_menubar(root);
        return true;
    }
    Node* const item = first_item(root, false);
    const NodeId saved = focused != nullptr ? focused->id() : 0;
    if (item == nullptr || !focus_manager_.request_focus(item)) {
        return false;
    }
    focus_manager_.set_focus_visible(true);
    menubar_.saved = saved;
    menubar_.active = true;
    return true;
}

bool InputRouter::menubar_key(Node& root, const InputEvent& input, bool consumed,
                              InputDispatchResult& result) {
    const Node* const before = focus_manager_.focused();
    const bool taken = take_menubar_key(root, input, consumed);
    result.focus_moved = result.focus_moved || focus_manager_.focused() != before;
    return taken;
}

bool InputRouter::take_menubar_key(Node& root, const InputEvent& input, bool consumed) {
    const bool down = input.type == InputEventType::KeyDown;
    const bool chord = has_modifier(input.modifiers, Modifier::Shift) ||
                       has_modifier(input.modifiers, Modifier::Control) ||
                       has_modifier(input.modifiers, Modifier::Meta);
    if (input.key == key::kAlt) {
        if (down) {
            menubar_.alt_armed = !chord && !consumed;
        } else if (menubar_.alt_armed) {
            menubar_.alt_armed = false;
            (void)toggle_menubar(root);
        }
        return consumed;
    }
    if (!down) {
        return consumed;
    }
    menubar_.alt_armed = false;
    if (consumed) {
        return true;
    }
    if (input.key == key::kF1 + 9 && !chord && !has_modifier(input.modifiers, Modifier::Alt)) {
        return toggle_menubar(root);
    }
    if (input.key == key::kEscape && menubar_.active &&
        bar_position(focus_manager_.focused()).in_bar) {
        leave_menubar(root);
        return true;
    }
    return false;
}

} // namespace tessera::ui
