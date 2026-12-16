// SPDX-License-Identifier: MIT

#include "context/layout_tree.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::layout::ctx {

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

void LayoutTree::invalidate(LayoutNode& node) noexcept {
    node.cache.clear();
    node.dirty = true;
    node.zeroed = false;
    for (LayoutNode* parent = node.parent; parent != nullptr && !parent->child_dirty;
         parent = parent->parent) {
        parent->child_dirty = true;
    }
}

void LayoutTree::invalidate_all() noexcept {
    for (const auto& entry : nodes_) {
        LayoutNode& node = *entry.second;
        node.cache.clear();
        node.dirty = true;
        node.child_dirty = true;
        node.zeroed = false;
    }
}

void LayoutTree::set_viewport(Size viewport) {
    if (viewport == viewport_) {
        return;
    }
    viewport_ = viewport;
    invalidate_all();
}

void LayoutTree::set_style(LayoutNode& node, ContextKind kind, const ResolvedStyle& style,
                           std::uint64_t digest) {
    if (digest == node.style_digest && !node.dirty) {
        return;
    }
    const std::int64_t before = contribution(node);
    node.kind = kind;
    node.style = style;
    node.style_digest = digest;
    const std::int64_t after = contribution(node);
    if (before != after) {
        adjust_above(node, after - before);
    }
    invalidate(node);
}

void LayoutTree::destroy_recursive(LayoutNode& node) noexcept {
    for (LayoutNode* const child : node.children) {
        destroy_recursive(*child);
    }
    if (root_ == &node) {
        root_ = nullptr;
    }
    nodes_.erase(node.id);
    pool_.release(&node);
}

void LayoutTree::destroy_subtree(LayoutNode& node) {
    if (LayoutNode* const parent = node.parent) {
        adjust_above(node, -static_cast<std::int64_t>(contribution(node)));
        const auto it = std::find(parent->children.begin(), parent->children.end(), &node);
        if (it != parent->children.end()) {
            parent->children.erase(it);
        }
        invalidate(*parent);
    }
    destroy_recursive(node);
}

void LayoutTree::splice_children(LayoutNode& parent, std::size_t at, std::size_t remove_count,
                                 std::span<LayoutNode* const> insert) {
    at = std::min(at, parent.children.size());
    remove_count = std::min(remove_count, parent.children.size() - at);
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
    invalidate(parent);
}

void LayoutTree::relocate(LayoutNode* from, LayoutNode* to) {
    *to = std::move(*from);
    if (LayoutNode* const parent = to->parent) {
        const auto it = std::find(parent->children.begin(), parent->children.end(), from);
        if (it != parent->children.end()) {
            *it = to;
        }
    }
    for (LayoutNode* const child : to->children) {
        child->parent = to;
    }
    nodes_[to->id] = to;
    if (root_ == from) {
        root_ = to;
    }
}

std::size_t LayoutTree::compact() {
    std::size_t moved = 0;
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
            relocate(from, to);
            pool_.release(from);
            ++moved;
        }
    }
    return moved;
}

} // namespace tessera::ui::layout::ctx
