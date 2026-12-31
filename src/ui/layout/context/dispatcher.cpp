// SPDX-License-Identifier: MIT

#include "context/dispatcher.hpp"
#include "context/flex_internal.hpp"
#include "context/style_math.hpp"

#include <cstddef>
#include <vector>

namespace tessera::ui::layout::ctx {

namespace {

using style_math::is_defined;
using style_math::kUndefined;
using style_math::margin_for_axis;

// A hidden node and everything below it is a zero box at the parent's origin. Descendants also
// lose their cached results (and are marked dirty), because their layout fields are overwritten:
// when the node is shown again they must be laid out, not answered from a cache that describes a
// layout they no longer hold.
void zero_subtree(LayoutNode& node, bool is_root) noexcept {
    node.layout.position = Point{};
    node.layout.size = Size{};
    node.layout.content_size = Size{};
    node.layout.first_baseline.reset();
    node.layout.inset_left = 0.0f;
    node.layout.inset_top = 0.0f;
    node.layout.inset_right = 0.0f;
    node.layout.inset_bottom = 0.0f;
    node.set_text_fit(TextFit::Unknown);
    if (!is_root) {
        node.cache.clear();
        node.dirty = true;
        node.style_changed = true;
        node.saw_inexact_call = false;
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
        node.style_changed = false;
    }
    return ContextOutput{};
}

// A display:contents host has no box of its own; the full pass never calls a context on it, so its
// own dirty flags are cleared with the boxed parent's result (the old engine's
// `resetContentsNode(node, clean)`, patch 14).
void clean_contents_hosts(LayoutNode& node) noexcept {
    for (LayoutNode* const child : node.children) {
        if (!child->style.contents) {
            continue;
        }
        child->dirty = false;
        child->child_dirty = false;
        child->style_changed = false;
        child->saw_inexact_call = false;
        child->zeroed = false;
        child->layout = NodeLayout{};
        child->invalidate_text_fit();
        clean_contents_hosts(*child);
    }
}

bool subtree_has_absolute(const LayoutNode& node) {
    if (node.is_out_of_flow()) {
        return true;
    }
    for (const LayoutNode* const child : node.children) {
        if (subtree_has_absolute(*child)) {
            return true;
        }
    }
    return false;
}

bool is_row_direction(const LayoutNode& node) noexcept {
    return node.style.flex_direction == FlexDirection::Row ||
           node.style.flex_direction == FlexDirection::RowReverse;
}

// The baseline markers this model can carry: an aligned item or a baseline-aligned container (a
// reference baseline maps to `align-self: baseline`). Conservative: a dirty subtree with one may
// move a baseline without changing its own outer size.
bool subtree_has_baseline(const LayoutNode& node) {
    if (node.style.align_self == Align::Baseline ||
        (is_row_direction(node) && node.style.align_items == Align::Baseline)) {
        return true;
    }
    for (const LayoutNode* const child : node.children) {
        if (subtree_has_baseline(*child)) {
            return true;
        }
    }
    return false;
}

constexpr std::size_t kMaxDirtyChildren = 1024;

bool collect_dirty_children(LayoutNode& owner, LayoutNode& parent, std::vector<LayoutNode*>& dirty,
                            std::vector<LayoutNode*>& hosts) {
    for (LayoutNode* const child : owner.children) {
        if (!child->dirty && !child->child_dirty) {
            continue;
        }
        if (child->is_out_of_flow()) {
            return false;
        }
        if (child->style.contents) {
            if (child->dirty || child->style_changed ||
                dirty.size() + hosts.size() >= kMaxDirtyChildren) {
                return false;
            }
            hosts.push_back(child);
            if (!collect_dirty_children(*child, parent, dirty, hosts)) {
                return false;
            }
            continue;
        }
        if (dirty.size() + hosts.size() >= kMaxDirtyChildren || child->style_changed ||
            (child->kind != ContextKind::Flex && child->kind != ContextKind::Block &&
             child->kind != ContextKind::Grid) ||
            !child->has_last_layout || child->saw_inexact_call) {
            return false;
        }
        const ContextInput& last = child->last_layout_input;
        if (!last.known.width.has_value() || !last.known.height.has_value()) {
            return false; // the last layout call was not exact on both axes
        }
        const float owner_width = last.parent_size.width.value_or(style_math::kUndefined);
        const float available_width =
            *last.known.width +
            style_math::margin_for_axis(child->style, FlexDirection::Row, owner_width);
        const float available_height =
            *last.known.height +
            style_math::margin_for_axis(child->style, FlexDirection::Column, owner_width);
        if (!is_defined(available_width) || !is_defined(available_height) ||
            available_width < 0.0f || available_height < 0.0f) {
            return false;
        }
        if (subtree_has_absolute(*child)) {
            return false;
        }
        if (is_row_direction(parent) && subtree_has_baseline(*child)) {
            return false;
        }
        dirty.push_back(child);
    }
    return true;
}

// The size-stable keep (ADR-143 sections 3.4 and 6.1): a child-dirty node called with the
// arguments of its last pass whose dirty children are all size-stable keeps its cached result and
// only lays out those children in place. Clean siblings are not visited. Null: fall back to a full
// pass (the dirty descendants laid out so far are cache hits then).
const ContextOutput* try_keep_clean_children(LayoutTree& tree, LayoutNode& node,
                                             const ContextInput& input, const ContextKey& key) {
    if (input.mode != RunMode::PerformLayout || !node.child_dirty || node.dirty ||
        node.style_changed) {
        return nullptr;
    }
    const KeepFn keep_fn = tree.keep_fn(node.kind);
    if (keep_fn == nullptr || !keep_fn(node)) {
        return nullptr;
    }
    if (!node.has_last_layout || !(node.last_layout_input == input)) {
        return nullptr;
    }
    const ContextKey* const final_key = node.cache.final_key();
    if (final_key == nullptr || !(*final_key == key)) {
        return nullptr;
    }
    // The per-container scratch lists are free while the context is not running.
    std::vector<LayoutNode*>& dirty = node.items;
    std::vector<LayoutNode*>& hosts = node.line;
    dirty.clear();
    hosts.clear();
    if (!collect_dirty_children(node, node, dirty, hosts)) {
        dirty.clear();
        hosts.clear();
        return nullptr;
    }
    bool stable = true;
    for (LayoutNode* const child : dirty) {
        const Size before = child->layout.size;
        const ContextOutput out = compute_child_layout(tree, *child, child->last_layout_input);
        if (out.size != before ||
            (node.kind == ContextKind::Flex && is_row_direction(node) &&
             !flex_detail::row_minimum_still_met(
                 tree, *child,
                 child->last_layout_input.parent_size.width.value_or(style_math::kUndefined)))) {
            stable = false;
            break;
        }
    }
    if (!stable) {
        dirty.clear();
        hosts.clear();
        return nullptr;
    }
    for (LayoutNode* const host : hosts) {
        host->dirty = false;
        host->child_dirty = false;
        host->style_changed = false;
    }
    dirty.clear();
    hosts.clear();
    node.child_dirty = false;
    const ContextOutput* const kept = node.cache.lookup(key, RunMode::PerformLayout);
    if (kept == nullptr) {
        // Cannot happen: the final key matched above. Fall back rather than return a dangling view.
        node.child_dirty = true;
        return nullptr;
    }
    return kept;
}

} // namespace

ContextOutput compute_child_layout(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    ContextCounters& counters = tree.counters();
    ++counters.dispatched;
    if (node.kind == ContextKind::Hidden) {
        return compute_hidden(tree, node, input);
    }
    // Any call that does not pin both axes lets the result depend on content; the size-stable keep
    // refuses such a node until its style changes (the old engine's `sawInexactCall`, patches 14
    // and 17).
    if (!(input.known.width.has_value() && input.known.height.has_value())) {
        node.saw_inexact_call = true;
    }
    const std::size_t kind = kind_index(node.kind);
    const ContextKey key = make_key(input);
    if (!node.child_dirty) {
        if (const ContextOutput* const hit = node.cache.lookup(key, input.mode)) {
            ++counters.cache_hit[kind];
            return *hit;
        }
        // The old engine counts a compatible measure-cache hit as a cached visit, not a measured
        // one: `compute_leaf` would answer this call from a looser stored measurement (the rule is
        // in docs/design/layout-contexts.md section 12). Apply it here so the counters and the work
        // agree, and a leaf needs no second lookup.
        if (input.mode == RunMode::ComputeSize && node.kind == ContextKind::Leaf) {
            const float owner_width = input.parent_size.width.value_or(kUndefined);
            const float margin_row = margin_for_axis(node.style, FlexDirection::Row, owner_width);
            const float margin_column =
                margin_for_axis(node.style, FlexDirection::Column, owner_width);
            if (const ContextOutput* const hit =
                    node.cache.lookup_compatible_measure(input, margin_row, margin_column)) {
                ++counters.cache_hit[kind];
                return *hit;
            }
        }
    } else {
        if (const ContextOutput* const kept = try_keep_clean_children(tree, node, input, key)) {
            return *kept;
        }
        // A child-dirty node is not answered from its final layout slot (a descendant edit may
        // have moved it), but its measure slots are exact: the invalidate that marked it cleared
        // every ancestor's measurements, so any entry stored since describes the current tree.
        // This keeps a parent that measures a dirty child under several constraints at one miss
        // each, as the old engine's in-pass measurement cache did.
        if (input.mode == RunMode::ComputeSize) {
            if (const ContextOutput* const hit = node.cache.lookup_measure_only(key)) {
                ++counters.cache_hit[kind];
                return *hit;
            }
        }
    }

    const ContextFn context = tree.context(node.kind);
    const ContextOutput output = context != nullptr ? context(tree, node, input) : ContextOutput{};

    if (input.mode == RunMode::PerformLayout) {
        ++counters.computed[kind];
        // The incremental box walk must see every node this pass laid out, including one reached
        // through a cache miss (never invalidated): mark it and its ancestors (ADR-143 section 13).
        tree.mark_box_dirty(node);
        node.layout.size = output.size;
        node.layout.content_size = output.content_size;
        node.layout.first_baseline = output.first_baseline;
        // The box (and so its text-fit fact) is new: the next walk recomputes it.
        node.invalidate_text_fit();
        if (node.abs_below > 0 && (node.is_positioned() || node.parent == nullptr)) {
            resolve_absolute_children(tree, node);
        }
        clean_contents_hosts(node);
        // Every descendant was laid out by this call, so what the cache held for this node while
        // it was child-dirty is stale; it starts over with this result.
        if (node.child_dirty) {
            node.cache.clear();
        }
        node.dirty = false;
        node.child_dirty = false;
        node.style_changed = false;
        node.last_layout_input = input;
        node.has_last_layout = true;
        node.cache.store(key, input.mode, output);
    } else {
        ++counters.measured[kind];
        // A child-dirty node's measure result is kept too: the next descendant edit clears it
        // (`LayoutTree::invalidate_impl`), so it cannot outlive the tree state it measured.
        node.cache.store(key, input.mode, output);
    }
    return output;
}

} // namespace tessera::ui::layout::ctx
