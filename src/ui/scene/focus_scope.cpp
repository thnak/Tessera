// SPDX-License-Identifier: MIT

// Focus scope (trap and restore) and roving focus, issue #236. Both are driven by flags on scene
// nodes (`Node::focus_trap`, `Node::focus_group`) that the JSX props `focusTrap` and `focusGroup`
// set, so a behavior primitive in TSX needs no handler code for them.

#include "focus_internal.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui {
namespace {

bool visible_chain(const Node& node) {
    for (const Node* current = &node; current != nullptr; current = current->parent()) {
        if (!current->rendered()) {
            return false;
        }
    }
    return true;
}

// The last visible `focus_trap` node in pre-order, so a nested scope wins over its ancestor.
Node* last_trap(Node& node) {
    if (!node.rendered()) {
        return nullptr;
    }
    Node* found = node.focus_trap() ? &node : nullptr;
    for (const auto& child : node.live_children()) {
        if (Node* inner = last_trap(*child)) {
            found = inner;
        }
    }
    return found;
}

void collect_items(Node& node, std::vector<Node*>& items) {
    if (!node.rendered()) {
        return;
    }
    if (node.focusable() && !aria_disabled(node)) {
        items.push_back(&node);
    }
    for (const auto& child : node.live_children()) {
        collect_items(*child, items);
    }
}

// In a right-to-left group the inline axis is mirrored, so Left and Right trade places, as for a
// browser's radio group and the WAI-ARIA menubar and toolbar patterns. The style sync keeps the
// computed `direction` in the scrollbar look.
KeyCode inline_key(const Node& group, KeyCode key) {
    if (!group.scrollbar_look().rtl) {
        return key;
    }
    return key == key::kArrowLeft    ? key::kArrowRight
           : key == key::kArrowRight ? key::kArrowLeft
                                     : key;
}

// Whether `key` moves along the axis of `group`; `forward` and `edge` describe the move.
bool group_key(Node::FocusGroup group, KeyCode key, bool& forward, bool& edge) {
    const bool horizontal = group != Node::FocusGroup::Vertical;
    const bool vertical = group != Node::FocusGroup::Horizontal;
    if (group == Node::FocusGroup::Grid && (key == key::kPageUp || key == key::kPageDown)) {
        forward = key == key::kPageDown;
        edge = false;
        return true;
    }
    edge = false;
    if (horizontal && key == key::kArrowRight) {
        forward = true;
    } else if (horizontal && key == key::kArrowLeft) {
        forward = false;
    } else if (vertical && key == key::kArrowDown) {
        forward = true;
    } else if (vertical && key == key::kArrowUp) {
        forward = false;
    } else if (key == key::kHome || key == key::kEnd) {
        forward = key == key::kHome; // Home is the first item, End the last
        edge = true;
    } else {
        return false;
    }
    return true;
}

char ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string_view label_of(const Node& node) {
    for (const Node::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == "aria-label") {
            return attribute.value;
        }
    }
    return {};
}

bool starts_with_ignoring_case(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (ascii_lower(text[i]) != ascii_lower(prefix[i])) {
            return false;
        }
    }
    return true;
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

constexpr double kTypeaheadResetSeconds = 1.0;

} // namespace

bool FocusManager::typeahead(Node& root, std::uint32_t codepoint, double time_s) {
    root_ = &root;
    refresh_state();
    if (focused_ == nullptr || codepoint <= 0x20 || codepoint == 0x7F) {
        return false; // control characters and Space are not typeahead
    }
    Node* group = nullptr;
    // Start at the focused node itself: a handler may focus the group container directly
    // (a `tabIndex={-1}` listbox descended into from an input), and the group is then the
    // focused node, not an ancestor. Rows carry no group of their own, so including self
    // changes nothing for them.
    for (Node* current = focused_; current != nullptr; current = current->parent()) {
        if (current->typeahead() && current->focus_group() != Node::FocusGroup::None) {
            group = current;
            break;
        }
    }
    if (group == nullptr || !visible_chain(*group)) {
        return false;
    }
    if (time_s - typeahead_time_s_ > kTypeaheadResetSeconds) {
        typeahead_prefix_.clear();
    }
    typeahead_time_s_ = time_s;
    const std::size_t before = typeahead_prefix_.size();
    append_utf8(typeahead_prefix_, codepoint);
    // The same character repeated cycles through the items starting with it.
    bool repeated = before > 0;
    for (std::size_t i = 1; i < typeahead_prefix_.size() && repeated; ++i) {
        repeated = ascii_lower(typeahead_prefix_[i]) == ascii_lower(typeahead_prefix_[0]);
    }
    const std::string_view prefix =
        repeated ? std::string_view(typeahead_prefix_).substr(0, 1) : typeahead_prefix_;

    std::vector<Node*> items;
    collect_items(*group, items);
    std::size_t at = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i] == focused_) {
            at = i;
        }
    }
    // A growing prefix may keep the current item; a repeated or first character moves past it.
    const std::size_t first = (before == 0 || repeated) ? 1 : 0;
    for (std::size_t step = first; step < first + items.size(); ++step) {
        Node* candidate = items[(at + step) % items.size()];
        if (starts_with_ignoring_case(label_of(*candidate), prefix)) {
            Node* const previous = focused_;
            return request_focus(candidate) && focused_ != previous;
        }
    }
    return false;
}

void FocusManager::sync_focus_trap(Node& root) {
    root_ = &root;
    const bool held_focus = focused_ != nullptr;
    refresh_state();
    // No node carries `focus_trap`: the walk below cannot find one, and on a large scene it is the
    // single most expensive thing this per-frame call does.
    Node* trap = scene_focus_trap_count() == 0 ? nullptr : last_trap(root);
    if (trap != nullptr) {
        if (modal_root_ != trap && set_modal_root(trap)) {
            trap_owned_ = true;
        }
        // Focus left on a node an update hid (a closed inner scope) or removed (the "Next" button
        // of a viewer's last page) goes back into the active scope, whose keys keep working.
        if (held_focus && (focused_ == nullptr || !visible_chain(*focused_))) {
            focus_first_in_modal();
        }
        return;
    }
    if (trap_owned_) {
        trap_owned_ = false;
        clear_modal_root();
    }
}

// The cell to move to inside a `Grid` group, or nullptr when the key does not move (an edge, as
// nothing wraps in the grid pattern). Rows are the runs of items sharing the nearest ancestor with
// role "row" (the item's parent when there is none); the column is the index inside the row.
static Node* grid_target(const std::vector<Node*>& items, const Node* focused, KeyCode key,
                         bool ctrl) {
    auto row_of = [](const Node* item) -> const Node* {
        for (const Node* up = item->parent(); up != nullptr; up = up->parent()) {
            if (up->role_kind() == AriaRole::Row) {
                return up;
            }
        }
        return item->parent();
    };
    std::vector<std::size_t> row_start; // index in `items` of each row's first cell
    const Node* previous = nullptr;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const Node* row = row_of(items[i]);
        if (i == 0 || row != previous) {
            row_start.push_back(i);
        }
        previous = row;
    }
    std::size_t at = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i] == focused) {
            at = i;
        }
    }
    std::size_t row = 0;
    while (row + 1 < row_start.size() && row_start[row + 1] <= at) {
        ++row;
    }
    const auto row_end = [&](std::size_t r) {
        return (r + 1 < row_start.size() ? row_start[r + 1] : items.size()) - 1;
    };
    const std::size_t column = at - row_start[row];
    constexpr std::size_t kPageRows = 10;
    std::size_t target_row = row;
    std::size_t target = at;
    if (key == key::kArrowRight) {
        target = at < row_end(row) ? at + 1 : at;
    } else if (key == key::kArrowLeft) {
        target = at > row_start[row] ? at - 1 : at;
    } else if (key == key::kHome) {
        target = ctrl ? 0 : row_start[row];
    } else if (key == key::kEnd) {
        target = ctrl ? items.size() - 1 : row_end(row);
    } else {
        if (key == key::kArrowDown) {
            target_row = std::min(row + 1, row_start.size() - 1);
        } else if (key == key::kArrowUp) {
            target_row = row == 0 ? 0 : row - 1;
        } else if (key == key::kPageDown) {
            target_row = std::min(row + kPageRows, row_start.size() - 1);
        } else if (key == key::kPageUp) {
            target_row = row < kPageRows ? 0 : row - kPageRows;
        }
        target = std::min(row_start[target_row] + column, row_end(target_row));
    }
    return target == at ? nullptr : items[target];
}

bool FocusManager::move_in_focus_group(Node& root, KeyCode key) {
    return move_in_focus_group(root, key, false);
}

bool FocusManager::move_in_focus_group(Node& root, KeyCode key, bool ctrl) {
    root_ = &root;
    refresh_state();
    if (focused_ == nullptr) {
        return false;
    }
    bool forward = true;
    bool edge = false;
    Node* group = nullptr;
    // Start at the focused node itself: a handler may focus the group container directly
    // (a `tabIndex={-1}` listbox descended into from an input), and the group is then the
    // focused node, not an ancestor. Rows carry no group of their own, so including self
    // changes nothing for them.
    for (Node* current = focused_; current != nullptr; current = current->parent()) {
        if (current->focus_group() != Node::FocusGroup::None &&
            group_key(current->focus_group(), inline_key(*current, key), forward, edge)) {
            group = current;
            break;
        }
    }
    if (group == nullptr || !visible_chain(*group)) {
        return false;
    }
    // The editor of an editable cell owns the arrows, Home and End while it has focus.
    if (group->focus_group() == Node::FocusGroup::Grid &&
        (focused_->role_kind() == AriaRole::TextField ||
         focused_->element_kind() == ElementKind::TextInput ||
         focused_->element_kind() == ElementKind::TextArea)) {
        return false;
    }
    std::vector<Node*> items;
    collect_items(*group, items);
    if (items.empty()) {
        return false;
    }
    if (group->focus_group() == Node::FocusGroup::Grid) {
        Node* const target = grid_target(items, focused_, inline_key(*group, key), ctrl);
        Node* const before_grid = focused_;
        return target != nullptr && request_focus(target) && focused_ != before_grid;
    }
    std::size_t index = 0;
    // `collect_items` includes a focusable group node itself (items[0] when the group is
    // focused at descent); Home/End and wrapping must never land on it, exactly as
    // `roving_stop` excludes it from the Tab order.
    const auto first_item = [&]() {
        return items.front() == group && items.size() > 1 ? std::size_t{1} : std::size_t{0};
    };
    const auto last_item = [&]() {
        return items.back() == group ? items.size() - 2 : items.size() - 1;
    };
    if (edge) {
        index = forward ? first_item() : last_item();
    } else {
        // `collect_items` includes the group node itself when it is focusable (a listbox with
        // `tabIndex={-1}` that a handler focused to descend from an input): from the group
        // node, forward lands on the first item and backward on the last, exactly as if the
        // group were just before/after the list. The group node is never a roving stop
        // itself (see `roving_stop`), so it must not be landed on by cycling either.
        std::size_t at = 0;
        bool found = false;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (items[i] == focused_) {
                at = i;
                found = true;
            }
        }
        if (!found) {
            index = forward ? first_item() : last_item();
        } else {
            index = forward ? (at + 1) % items.size() : (at + items.size() - 1) % items.size();
            if (items[index] == group) {
                index = forward ? (index + 1) % items.size()
                                : (index + items.size() - 1) % items.size();
            }
        }
    }
    Node* const before = focused_;
    return request_focus(items[index]) && focused_ != before;
}

} // namespace tessera::ui
