// SPDX-License-Identifier: MIT
//
// Test doubles for the ADR-143 layout layer (slice 2): a leaf whose size is known, specified or
// 10 by 10, and a block that stacks its in-flow children, both counting their calls. The real
// contexts arrive in slices 3 to 6; these exist so the dispatcher, the cache and the store are
// exercised without any of them. Header-only so each test executable includes it and nothing is
// compiled twice.

#pragma once

#include "context/dispatcher.hpp"
#include "context/layout_tree.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cstdint>
#include <span>
#include <utility>

namespace tessera::ui::layout::ctx::fakes {

inline int& failures() {
    static int count = 0;
    return count;
}

inline bool check(bool condition, const char* message) {
    if (!condition) {
        ++failures();
        tessera::testing::err() << "layout_context: FAILED: " << message << "\n";
    }
    return condition;
}

struct CallCounts {
    int leaf = 0;
    int stack = 0;
};

inline CallCounts& calls() {
    static CallCounts counts;
    return counts;
}

inline ContextOutput leaf_context(LayoutTree&, LayoutNode& node, const ContextInput& input) {
    ++calls().leaf;
    const auto extent = [](const Length& length, float fallback) {
        return length.is_points() ? length.value : fallback;
    };
    ContextOutput out;
    out.size.width = input.known.width.value_or(extent(node.style.width, 10.0f));
    out.size.height = input.known.height.value_or(extent(node.style.height, 10.0f));
    out.content_size = out.size;
    return out;
}

// Stacks the in-flow children vertically; the border box is the known size, else the stack.
inline ContextOutput stack_context(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    ++calls().stack;
    float y = 0.0f;
    float width = 0.0f;
    for (LayoutNode& child : LayoutTree::in_flow_children(node)) {
        ContextInput child_input;
        child_input.avail = input.avail;
        child_input.mode = input.mode;
        const ContextOutput out = compute_child_layout(tree, child, child_input);
        if (input.mode == RunMode::PerformLayout && child.kind != ContextKind::Hidden) {
            child.layout.position = Point{0.0f, y};
        }
        y += out.size.height;
        width = std::max(width, out.size.width);
    }
    ContextOutput out;
    out.size.width = input.known.width.value_or(width);
    out.size.height = input.known.height.value_or(y);
    out.content_size = Size{width, y};
    return out;
}

inline void install(LayoutTree& tree) {
    tree.set_context(ContextKind::Block, &stack_context);
    tree.set_context(ContextKind::Leaf, &leaf_context);
}

// A node with a style; the digest is the id so every node is distinct.
inline LayoutNode* make(LayoutTree& tree, std::uint64_t id, ContextKind kind,
                        const ResolvedStyle& style = {}) {
    LayoutNode* const node = tree.create(id);
    tree.set_style(*node, kind, style, id + 1000);
    return node;
}

inline void attach(LayoutTree& tree, LayoutNode& parent, LayoutNode& child) {
    LayoutNode* const one[] = {&child};
    tree.splice_children(parent, parent.children.size(), 0, std::span<LayoutNode* const>(one));
}

inline ContextInput perform(float width, float height) {
    ContextInput input;
    input.known.width = width;
    input.known.height = height;
    input.avail.width = AvailableSpace::definite(width);
    input.avail.height = AvailableSpace::definite(height);
    input.mode = RunMode::PerformLayout;
    return input;
}

inline ContextInput perform_fit() {
    ContextInput input;
    input.avail.width = AvailableSpace::definite(500.0f);
    input.avail.height = AvailableSpace::definite(500.0f);
    input.mode = RunMode::PerformLayout;
    return input;
}

} // namespace tessera::ui::layout::ctx::fakes
