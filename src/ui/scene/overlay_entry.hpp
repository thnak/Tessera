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

[[nodiscard]] inline Node* find_by_element_id(Node& node, std::string_view id) {
    if (!node.rendered()) {
        return nullptr; // a hidden subtree is not an anchor target
    }
    if (node.element_id() == id) {
        return &node;
    }
    for (const auto& child : node.live_children()) {
        if (Node* const found = find_by_element_id(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

// The first rendered node anywhere under `root` carrying element id `id`, skipping the host's own
// layer subtrees (issue #1616: a foreign component's node, resolved every frame).
[[nodiscard]] Node* find_anchor(Node& root, const std::array<Node*, kOverlayLayerCount>& layers,
                                std::string_view id);

// Builds the host-owned spotlight decoration nodes (issue #1616): a modal scrim (single node, or a
// pointer-blocking wrapper with four strips when `cutout` is set) and an anchor ring. Implemented
// in overlay_spotlight.cpp.
[[nodiscard]] std::unique_ptr<Node> make_scrim(const OverlaySpec& spec, NodeId scrim_id,
                                               const std::array<NodeId, 4>& strip_ids,
                                               std::array<Node*, 4>& strips_out);
[[nodiscard]] std::unique_ptr<Node> make_ring(const OverlaySpec& spec, NodeId ring_id);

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
    Node* wrapper = nullptr;       // owned by the layer node while Open
    Node* content = nullptr;       // owned by the wrapper
    Node* scrim = nullptr;         // modal wrapper: full-window hit target and backdrop
    std::array<Node*, 4> strips{}; // cutout strips (top, bottom, left, right) inside the scrim
    Node* ring = nullptr;          // anchor ring, when spotlight.ring is set
    bool ring_shown = false;       // the ring is display:block (an anchor is present)
    std::array<rendering::rhi::Rect, 4> strip_rects{};
    rendering::rhi::Rect ring_rect{};
    bool placed = false;        // the content has a computed position
    bool focus_pending = false; // OverlayFocus::Content waits for the first layout
    NodeId restore_id = 0;      // the focus target to return to on close, 0 when none
};

} // namespace tessera::ui
