// SPDX-License-Identifier: MIT

#pragma once

// The private state of one overlay entry, shared by the translation units that implement
// OverlayHost (lifecycle, dismissal, placement). Not installed.

#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::ui {

namespace overlay_detail {

[[nodiscard]] inline bool within(const Node* ancestor, const Node* node) noexcept {
    for (; node != nullptr && ancestor != nullptr; node = node->parent()) {
        if (node == ancestor) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline Node* find_node(Node& node, NodeId id) {
    if (node.id() == id) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = find_node(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

[[nodiscard]] inline Node* first_focusable(Node& node) {
    // The same walk the FocusManager's focusable collection makes: a subtree that is not
    // rendered (`display: none` filter rows, `visibility: hidden`) is skipped whole, so the
    // first node found is one `request_focus` will actually accept.
    if (!node.rendered()) {
        return nullptr;
    }
    for (const auto& child : node.children()) {
        if (child->focusable() && child->rendered()) {
            return child.get();
        }
        if (Node* found = first_focusable(*child)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace overlay_detail

struct OverlayHost::Entry {
    enum class State : std::uint8_t { Pending, Open };

    std::uint64_t sequence = 0;
    OverlaySpec spec;
    State state = State::Pending;
    bool closing = false;
    Node* wrapper = nullptr;    // owned by the layer node while Open
    Node* content = nullptr;    // owned by the wrapper
    bool placed = false;        // the content has a computed position
    bool focus_pending = false; // OverlayFocus::Content waits for the first layout
    NodeId restore_id = 0;      // the focus target to return to on close, 0 when none
};

} // namespace tessera::ui
