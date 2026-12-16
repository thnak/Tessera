// SPDX-License-Identifier: MIT

#include "context/dispatcher.hpp"

namespace tessera::ui::layout::ctx {

namespace {

// A hidden node and everything below it is a zero box at the parent's origin. Descendants also
// lose their cached results (and are marked dirty), because their layout fields are overwritten:
// when the node is shown again they must be laid out, not answered from a cache that describes a
// layout they no longer hold.
void zero_subtree(LayoutNode& node, bool is_root) noexcept {
    node.layout.position = Point{};
    node.layout.size = Size{};
    node.layout.content_size = Size{};
    node.layout.first_baseline.reset();
    if (!is_root) {
        node.cache.clear();
        node.dirty = true;
        node.child_dirty = !node.children.empty();
    }
    for (LayoutNode* const child : node.children) {
        zero_subtree(*child, false);
    }
}

ContextOutput compute_hidden(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    ++tree.counters().cache_hit[kind_index(ContextKind::Hidden)];
    if (input.mode == RunMode::PerformLayout && !node.zeroed) {
        zero_subtree(node, true);
        node.zeroed = true;
    }
    return ContextOutput{};
}

} // namespace

ContextOutput compute_child_layout(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    ContextCounters& counters = tree.counters();
    ++counters.dispatched;
    if (node.kind == ContextKind::Hidden) {
        return compute_hidden(tree, node, input);
    }
    const std::size_t kind = kind_index(node.kind);
    const ContextKey key = make_key(input);
    if (!node.child_dirty) {
        if (const ContextOutput* const hit = node.cache.lookup(key, input.mode)) {
            ++counters.cache_hit[kind];
            return *hit;
        }
    }

    const ContextFn context = tree.context(node.kind);
    const ContextOutput output = context != nullptr ? context(tree, node, input) : ContextOutput{};

    if (input.mode == RunMode::PerformLayout) {
        ++counters.computed[kind];
        node.layout.size = output.size;
        node.layout.content_size = output.content_size;
        node.layout.first_baseline = output.first_baseline;
        if (node.abs_below > 0 && (node.is_positioned() || node.parent == nullptr)) {
            resolve_absolute_children(tree, node);
        }
        // Every descendant was laid out by this call, so what the cache held for this node while
        // it was child-dirty is stale; it starts over with this result.
        if (node.child_dirty) {
            node.cache.clear();
        }
        node.dirty = false;
        node.child_dirty = false;
        node.cache.store(key, input.mode, output);
    } else {
        ++counters.measured[kind];
        // A child-dirty node's measure results are not kept: the mark is only cleared by a full
        // layout, and an entry stored now could be read after a later descendant edit.
        if (!node.child_dirty) {
            node.cache.store(key, input.mode, output);
        }
    }
    return output;
}

} // namespace tessera::ui::layout::ctx
