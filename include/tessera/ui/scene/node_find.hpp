// SPDX-License-Identifier: MIT
//
// Tree lookups for hosts that keep a borrowed node pointer across frames (chart and map surface
// hosts). A node pointer may dangle once its subtree is destroyed, so a host re-finds it from a
// root that outlives it, by the node's process-unique serial or its element id, and never reads the
// stored pointer. Call only when scene_identity_epoch() moved: each lookup walks the tree.

#pragma once

#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <string_view>

namespace tessera::ui {

// The node with serial `serial` in the tree under `root` (inclusive), or null.
[[nodiscard]] inline Node* find_node_by_serial(Node& root, std::uint32_t serial) noexcept {
    if (root.serial() == serial) {
        return &root;
    }
    for (const auto& child : root.children()) {
        if (Node* found = find_node_by_serial(*child, serial)) {
            return found;
        }
    }
    return nullptr;
}

// The first node in document order whose element id (TSX `id`) is `id`; null for an empty id.
[[nodiscard]] inline Node* find_node_by_element_id(Node& root, std::string_view id) noexcept {
    if (id.empty()) {
        return nullptr;
    }
    if (root.element_id() == id) {
        return &root;
    }
    for (const auto& child : root.children()) {
        if (Node* found = find_node_by_element_id(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace tessera::ui
