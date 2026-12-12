// SPDX-License-Identifier: MIT

// The scene-depth insertion invariant (`kMaxSceneDepth`, docs/design/scene-graph.md section 5):
// the cached subtree height, its raise-on-insert and recompute-on-remove walks, and the guard
// `add_child`/`insert_child` consult before mutating. Split out of node.cpp (structure and dirty
// bookkeeping) so that file stays under the size gate; the height itself lives in the identity
// slot (node_identity.hpp).

#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <stdexcept>

namespace tessera::ui {

void Node::check_insert_depth(const Node& child) const {
    // `kMaxSceneDepth` counts nodes on a root-to-leaf path. This node's parent-chain length plus
    // the child plus the child's height (its deepest descendant's distance below it) is exactly
    // that path's length through the insertion. The walk stops as soon as the sum crosses the
    // cap, so a pathological chain is refused at the cap rather than measured to its full length.
    std::uint32_t depth = 0;
    for (const Node* up = this; up != nullptr; up = up->parent_) {
        ++depth;
        if (depth + 1U + child.subtree_height() > kMaxSceneDepth) {
            throw std::invalid_argument(
                "scene insertion would exceed the maximum scene depth (kMaxSceneDepth)");
        }
    }
}

// Heights saturate at the cap: a subtree taller than any legal one reads as exactly the cap,
// which the insertion check refuses under any parent (chain length >= 1, plus the child, plus
// height cap, exceeds cap). The saturation also keeps the stored value inside its two bytes.
std::uint16_t capped_height(std::uint32_t height) noexcept {
    return height > kMaxSceneDepth ? static_cast<std::uint16_t>(kMaxSceneDepth)
                                   : static_cast<std::uint16_t>(height);
}

void Node::raise_subtree_height(std::uint32_t height) {
    // `height` is the new height of this node (one plus the inserted child's); each ancestor's
    // is one more again. Insertion only ever raises the height, so the walk stops at the first
    // ancestor already at least as tall - reattaching a row under its old parent is O(1) here.
    for (Node* node = this; node != nullptr && node->ident().subtree_height < height;
         node = node->parent_) {
        node->ident().subtree_height = capped_height(height);
        ++height;
    }
}

void Node::refresh_subtree_height() {
    for (Node* node = this; node != nullptr;) {
        std::uint32_t tallest = 0;
        for (const auto& child : node->children_) {
            const std::uint32_t candidate = 1U + child->subtree_height();
            if (candidate > tallest) {
                tallest = candidate;
            }
        }
        const std::uint16_t next = capped_height(tallest);
        if (next == node->ident().subtree_height) {
            return; // unchanged here, so every ancestor's answer is unchanged too
        }
        node->ident().subtree_height = next;
        node = node->parent_;
    }
}

} // namespace tessera::ui
