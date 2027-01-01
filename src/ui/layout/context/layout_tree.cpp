// SPDX-License-Identifier: MIT

#include "context/layout_tree.hpp"
#include "tessera/ui/perf_counters.hpp"

#include <algorithm>
#include <span>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tessera::ui::layout::ctx {

namespace {

// `items` and `line` are lists of borrowed child pointers that a container keeps after its pass,
// and `calculate_baseline` walks a laid-out child's list later. A container's list can also hold
// grandchildren (a `display: contents` child's children are flattened into it), so a structural
// edit under `parent` can leave a pointer to a freed node in any ancestor's list. Each such edit
// already marks every ancestor for layout, which rebuilds the lists, so emptying them is safe and
// keeps a later walk off freed memory.
void drop_item_lists(LayoutNode* parent) noexcept {
    for (LayoutNode* node = parent; node != nullptr; node = node->parent) {
        node->items.clear();
        node->line.clear();
    }
}

// Where compaction left `node`: its new address, or itself when it did not move. One lookup is
// enough because a node moves at most once per compaction: it goes to the lowest hole, so every
// chunk below its new one is full and that chunk can never be emptied in the same run.
LayoutNode* moved_to(const LayoutTree::Moves& moves, LayoutNode* node) noexcept {
    const auto it = moves.find(node);
    return it == moves.end() ? node : it->second;
}

} // namespace

LayoutNode* LayoutTree::create(std::uint64_t id) {
    if (nodes_.contains(id)) {
        return nullptr;
    }
    LayoutNode* const node = pool_.acquire();
    node->id = id;
    nodes_.emplace(id, node);
    return node;
}

LayoutNode* LayoutTree::find(std::uint64_t id) const noexcept {
    const auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : it->second;
}

std::uint32_t LayoutTree::contribution(const LayoutNode& node) noexcept {
    switch (node.style.position) {
    case Position::Absolute:
    case Position::Fixed:
        return 1;
    case Position::Relative:
        return 0;
    case Position::Static:
        return node.abs_below;
    }
    return 0;
}

// A node's contribution to its parent changed by `delta`: the parent's count moves, and so does
// every static ancestor's, up to the first positioned one (which absorbs it).
void LayoutTree::adjust_above(const LayoutNode& node, std::int64_t delta) noexcept {
    for (LayoutNode* parent = node.parent; parent != nullptr; parent = parent->parent) {
        parent->abs_below =
            static_cast<std::uint32_t>(static_cast<std::int64_t>(parent->abs_below) + delta);
        if (parent->style.position != Position::Static) {
            break;
        }
    }
}

void LayoutTree::invalidate_impl(LayoutNode& node, bool style_change) noexcept {
    if (!node.dirty) {
        // Perf counter (ADR-143 section 13): a node the sync turned from clean to dirty.
        perf::bump(perf::Counter::LayoutNodesDirtied);
    }
    node.cache.clear();
    node.dirty = true;
    node.zeroed = false;
    node.set_box_dirty(true);
    if (style_change) {
        node.style_changed = true;
        node.saw_inexact_call = false;
    }
    // Every ancestor is marked and loses its measurements: a measurement stored before this edit
    // can no longer be trusted, while the final layout slot stays for the size-stable keep to
    // compare against. The climb does not stop at an already-marked ancestor, because that
    // ancestor may hold measurements from after the edit that marked it first.
    for (LayoutNode* parent = node.parent; parent != nullptr; parent = parent->parent) {
        parent->cache.clear_measures();
        parent->child_dirty = true;
        parent->set_box_dirty(true);
    }
}

void LayoutTree::mark_box_dirty(LayoutNode& node) noexcept {
    for (LayoutNode* walk = &node; walk != nullptr && !walk->box_dirty(); walk = walk->parent) {
        walk->set_box_dirty(true);
    }
}

void LayoutTree::invalidate(LayoutNode& node) noexcept {
    invalidate_impl(node, true);
}

void LayoutTree::invalidate_all() noexcept {
    for (const auto& entry : nodes_) {
        LayoutNode& node = *entry.second;
        if (!node.dirty) {
            perf::bump(perf::Counter::LayoutNodesDirtied);
        }
        node.cache.clear();
        node.dirty = true;
        node.child_dirty = true;
        node.zeroed = false;
        node.set_box_dirty(true);
        node.style_changed = true;
        node.saw_inexact_call = false;
    }
}

void LayoutTree::set_viewport(Size viewport) {
    if (viewport == viewport_) {
        return;
    }
    viewport_ = viewport;
    invalidate_all();
}

// Point-only scratch edges for a style applied by hand (tests and the slice-2 fakes). The contexts
// overwrite them with owner-width-resolved values on every layout pass.
void seed_point_edges(LayoutNode& node) noexcept {
    const auto point = [](const Length& length) {
        return length.is_points() ? length.value : 0.0f;
    };
    const auto point_clamped = [&point](const Length& length) {
        return std::max(point(length), 0.0f);
    };
    const Length* border[4] = {&node.style.border.left, &node.style.border.top,
                               &node.style.border.right, &node.style.border.bottom};
    const Length* padding[4] = {&node.style.padding.left, &node.style.padding.top,
                                &node.style.padding.right, &node.style.padding.bottom};
    const Length* margin[4] = {&node.style.margin.left, &node.style.margin.top,
                               &node.style.margin.right, &node.style.margin.bottom};
    for (std::size_t i = 0; i < 4; ++i) {
        node.resolved_border[i] = point_clamped(*border[i]);
        node.resolved_padding[i] = point_clamped(*padding[i]);
        node.resolved_margin[i] = point(*margin[i]);
    }
}

void LayoutTree::assign_style(LayoutNode& node, ContextKind kind, const ResolvedStyle& style,
                              std::uint64_t digest) {
    const std::int64_t before = contribution(node);
    node.kind = kind;
    node.style = style;
    node.style_digest = digest;
    seed_point_edges(node);
    const std::int64_t after = contribution(node);
    if (before != after) {
        adjust_above(node, after - before);
    }
    invalidate_impl(node, true);
}

void LayoutTree::set_style(LayoutNode& node, ContextKind kind, const ResolvedStyle& style,
                           std::uint64_t digest) {
    if (digest == node.style_digest && !node.dirty) {
        return;
    }
    assign_style(node, kind, style, digest);
}

void LayoutTree::detach(LayoutNode& node) noexcept {
    LayoutNode* const parent = node.parent;
    if (parent == nullptr) {
        return;
    }
    const auto it = std::find(parent->children.begin(), parent->children.end(), &node);
    if (it != parent->children.end()) {
        parent->children.erase(it);
    }
    adjust_above(node, -static_cast<std::int64_t>(contribution(node)));
    node.parent = nullptr;
    drop_item_lists(parent);
    invalidate_impl(*parent, false);
}

void LayoutTree::destroy_recursive(LayoutNode& node) noexcept {
    for (LayoutNode* const child : node.children) {
        destroy_recursive(*child);
    }
    if (root_ == &node) {
        root_ = nullptr;
    }
    nodes_.erase(node.id);
    set_calc_hold(node, CalcHold{});
    pool_.release(&node);
}

void LayoutTree::destroy_subtree(LayoutNode& node) {
    if (LayoutNode* const parent = node.parent) {
        adjust_above(node, -static_cast<std::int64_t>(contribution(node)));
        const auto it = std::find(parent->children.begin(), parent->children.end(), &node);
        if (it != parent->children.end()) {
            parent->children.erase(it);
        }
        drop_item_lists(parent);
        invalidate_impl(*parent, false);
    }
    destroy_recursive(node);
}

bool LayoutTree::reconcile_children(LayoutNode& parent, std::span<LayoutNode* const> desired) {
    if (parent.children.size() == desired.size() &&
        std::equal(parent.children.begin(), parent.children.end(), desired.begin())) {
        return false;
    }
    drop_item_lists(&parent);
    // Existing children that leave: destroy their subtrees and take their absolute counts back.
    for (std::size_t i = parent.children.size(); i > 0; --i) {
        LayoutNode* const child = parent.children[i - 1];
        if (std::find(desired.begin(), desired.end(), child) == desired.end()) {
            adjust_above(*child, -static_cast<std::int64_t>(contribution(*child)));
            destroy_recursive(*child);
        }
    }
    parent.children.clear();
    parent.children.reserve(desired.size());
    for (LayoutNode* const child : desired) {
        if (child == nullptr) {
            continue;
        }
        if (child->parent == nullptr) {
            child->parent = &parent;
            adjust_above(*child, static_cast<std::int64_t>(contribution(*child)));
        }
        parent.children.push_back(child);
    }
    invalidate_impl(parent, false);
    return true;
}

void LayoutTree::splice_children(LayoutNode& parent, std::size_t at, std::size_t remove_count,
                                 std::span<LayoutNode* const> insert) {
    at = std::min(at, parent.children.size());
    remove_count = std::min(remove_count, parent.children.size() - at);
    drop_item_lists(&parent);
    const auto first = parent.children.begin() + static_cast<std::ptrdiff_t>(at);
    const auto last = first + static_cast<std::ptrdiff_t>(remove_count);
    for (auto it = first; it != last; ++it) {
        adjust_above(**it, -static_cast<std::int64_t>(contribution(**it)));
        destroy_recursive(**it);
    }
    const auto where = parent.children.erase(first, last);
    // Nodes that already have a parent stay where they are: a node never changes parent in place.
    std::vector<LayoutNode*>::difference_type offset = where - parent.children.begin();
    for (LayoutNode* const node : insert) {
        if (node == nullptr || node->parent != nullptr) {
            continue;
        }
        node->parent = &parent;
        parent.children.insert(parent.children.begin() + offset, node);
        ++offset;
        adjust_above(*node, static_cast<std::int64_t>(contribution(*node)));
    }
    invalidate_impl(parent, false);
}

void LayoutTree::relocate(LayoutNode* from, LayoutNode* to, Moves& moves) {
    moves.emplace(from, to);
    *to = std::move(*from);
    if (const auto found = calc_holds_.find(from); found != calc_holds_.end()) {
        CalcHold hold = std::move(found->second);
        calc_holds_.erase(found);
        set_calc_hold(*to, hold);
    }
    // The lists that name a moved node are repointed once at the end of the compaction, so a child
    // that moved earlier is still listed here under its old address.
    for (LayoutNode* const child : to->children) {
        moved_to(moves, child)->parent = to;
    }
    nodes_[to->id] = to;
    if (root_ == from) {
        root_ = to;
    }
}

// Compaction moves nodes without an edit, so the lists that name them (`children`, and the item
// lists of any ancestor) are repointed instead of dropped and a clean tree keeps its baselines.
// Each affected list is walked once for the whole run: a table lists every row and cell, and
// walking it per moved node made a large filter quadratic.
void LayoutTree::repoint_lists(const Moves& moves) {
    std::unordered_set<LayoutNode*> seen;
    const auto repoint = [&](std::vector<LayoutNode*>& list) {
        compact_links_visited_ += list.size();
        for (LayoutNode*& entry : list) {
            entry = moved_to(moves, entry);
        }
    };
    for (const auto& [from, to] : moves) {
        (void)from;
        for (LayoutNode* node = to->parent; node != nullptr && seen.insert(node).second;
             node = node->parent) {
            repoint(node->children);
            repoint(node->items);
            repoint(node->line);
        }
    }
}

std::size_t LayoutTree::compact() {
    compact_links_visited_ = 0;
    Moves moves;
    while (pool_.chunk_count() > 1) {
        const std::size_t last = pool_.chunk_count() - 1;
        const std::size_t live = pool_.live_in_chunk(last);
        if (live == 0) {
            pool_.drop_empty_tail();
            continue;
        }
        if (pool_.free_below(last) < live) {
            break;
        }
        std::size_t cursor = 0;
        while (LayoutNode* const from = pool_.next_live(last, cursor)) {
            LayoutNode* const to = pool_.acquire_below(last);
            relocate(from, to, moves);
            pool_.release(from);
        }
    }
    if (!moves.empty()) {
        repoint_lists(moves);
    }
    return moves.size();
}

} // namespace tessera::ui::layout::ctx
