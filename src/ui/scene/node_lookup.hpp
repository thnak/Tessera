// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node.hpp"

namespace tessera::ui {

// Pre-order lookup used to resolve captured/hovered/active targets by id, so a node removed from
// the scene can never be dereferenced through a stale raw pointer.
inline Node* find_node_in(Node& node, NodeId id) {
    if (node.id() == id) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = find_node_in(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace tessera::ui
