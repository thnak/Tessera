// SPDX-License-Identifier: MIT

// Tree structure and dirty-domain bookkeeping of `ui::Node`, plus the empty `on_event` default
// (docs/architecture/god-type-audit-v1.md section 3.1, slice 1).
//
// The header stayed unchanged in this slice: geometry moved to node_geometry.cpp, the scroll
// runtime to node_scroll.cpp, and the interaction policy to node_interaction.cpp, so a change to
// one of those features no longer edits the TU every other feature includes.

#include "detached_table.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll_registry.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"
#include "tessera/ui/scene/structure_journal.hpp"
#include "tessera/ui/scene/style_mark_log.hpp"
#include "wide_table.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <utility>

namespace tessera::ui {

namespace {

// Moves on everything the structure epoch does, and also when a node's id changes or a subtree is
// destroyed without a `remove_child`. Kept apart because the structure epoch gates layout and style
// tree reuse, which a throwaway node being destroyed must not disturb.
std::atomic<std::uint64_t> g_identity_epoch{0};

thread_local std::vector<const Node*>* g_style_mark_log = nullptr;

// Children detached from a parent since the last style pass, and the parent they left (see
// style_mark_log.hpp). A keyed list reorder detaches every row and inserts each one back, and a
// row that comes back under the same parent has the same ancestors and the same selector view, so
// it owes no restyle; one that comes back later, or elsewhere, may have lost an ancestor's change
// while it was away. The bound keeps an app that never runs a style pass from growing it.
thread_local DetachedTable g_detached;

// The journal's head is the structure epoch, so recording the change is what bumps it.
void note_structure_change(const Node& parent, const Node& child, std::size_t index,
                           StructureOp op) noexcept {
    record_structure_change(
        StructureChange{parent.id(), child.id(), static_cast<std::uint32_t>(index), op});
    g_identity_epoch.fetch_add(1, std::memory_order_relaxed);
}

} // namespace

std::uint64_t scene_identity_epoch() noexcept {
    return g_identity_epoch.load(std::memory_order_relaxed);
}

namespace {
std::atomic<std::uint64_t> g_visibility_epoch{0};
} // namespace

std::uint64_t scene_visibility_epoch() noexcept {
    return g_visibility_epoch.load(std::memory_order_relaxed);
}

void note_scene_visibility_change() noexcept {
    g_visibility_epoch.fetch_add(1, std::memory_order_relaxed);
}

namespace {
std::atomic<std::uint32_t> g_focus_trap_count{0};
} // namespace

std::uint32_t scene_focus_trap_count() noexcept {
    return g_focus_trap_count.load(std::memory_order_relaxed);
}

namespace {
std::atomic<std::uint32_t> g_aria_modal_count{0};
} // namespace

std::uint32_t scene_aria_modal_count() noexcept {
    return g_aria_modal_count.load(std::memory_order_relaxed);
}

void note_aria_modal_change(bool added) noexcept {
    if (added) {
        g_aria_modal_count.fetch_add(1, std::memory_order_relaxed);
    } else {
        g_aria_modal_count.fetch_sub(1, std::memory_order_relaxed);
    }
}

void note_focus_trap_change(bool added) noexcept {
    if (added) {
        g_focus_trap_count.fetch_add(1, std::memory_order_relaxed);
    } else {
        g_focus_trap_count.fetch_sub(1, std::memory_order_relaxed);
    }
}

// The first-line layout of `Node` (see the member block in node.hpp) as compile-time facts: every
// field the whole-scene passes read at each node ends inside the first 64 bytes, and the first
// on-demand field starts exactly at the second line. A new member placed on line 0 by mistake, or
// a reorder that pushes a hot field across the boundary, fails here instead of silently costing a
// cache miss per visited node. 64-bit only: the offsets are a layout fact of 8-byte pointers and a
// 16-byte child list, and the size assert in node.hpp already pins the same lanes.
#if INTPTR_MAX == INT64_MAX
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
struct NodeLayoutCheck {
    // The node is one cache line: every member ends inside the first 64 bytes, and the pointer to
    // the parts block is the last one. The child list is 16 bytes in every configuration, so the
    // offsets hold in MSVC Debug as well.
#define TESSERA_NODE_ON_FIRST_LINE(member)                                                         \
    static_assert(offsetof(Node, member) + sizeof(Node::member) <= detail::kCacheLine,             \
                  #member " must stay on Node's first cache line")
    TESSERA_NODE_ON_FIRST_LINE(parent_);
    TESSERA_NODE_ON_FIRST_LINE(children_);
    TESSERA_NODE_ON_FIRST_LINE(bounds_);
    TESSERA_NODE_ON_FIRST_LINE(hints_);
    TESSERA_NODE_ON_FIRST_LINE(dirty_);
    TESSERA_NODE_ON_FIRST_LINE(subtree_dirty_);
    TESSERA_NODE_ON_FIRST_LINE(input_);
    TESSERA_NODE_ON_FIRST_LINE(scroll_style_);
    TESSERA_NODE_ON_FIRST_LINE(parts_);
#undef TESSERA_NODE_ON_FIRST_LINE
    static_assert(offsetof(Node, parts_) + sizeof(Node::parts_) == detail::kCacheLine,
                  "the block pointer ends the line, with no padding after it");
    static_assert(offsetof(Node, parent_) == sizeof(void*),
                  "`parent_` starts right after the vptr, with no padding before it");
    static_assert(offsetof(Node, children_) == offsetof(Node, parent_) + sizeof(void*),
                  "`children_` follows `parent_` with no padding between them");
    static_assert(offsetof(Node, bounds_) == offsetof(Node, children_) + sizeof(ChildList),
                  "`bounds_` follows the child list with no padding between them");
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#endif

namespace {
std::atomic<std::uint32_t> g_next_serial{1};

std::uint32_t take_serial() noexcept {
    std::uint32_t serial = g_next_serial.fetch_add(1, std::memory_order_relaxed);
    while (serial == 0) { // wrapped: 0 means "no node"
        serial = g_next_serial.fetch_add(1, std::memory_order_relaxed);
    }
    return serial;
}
} // namespace

Node::Node(NodeId id)
    : parts_(NodeParts::create(id, take_serial())) {}

Node::~Node() {
    if (input_.focus_trap()) {
        note_focus_trap_change(false);
    }
    // A parentless node or one that owns children is the root of a subtree about to disappear
    // without a `remove_child` (a whole scene torn down); a retained id lookup must not outlive it.
    if (parent_ == nullptr || !children_.empty()) {
        g_identity_epoch.fetch_add(1, std::memory_order_relaxed);
    }
    g_detached.erase(this); // an address a new node may reuse must not read as a moved row
    scroll_registry::forget(this);
    if (children_.size() >= kWideChildren) {
        wide::wide_erase(this);
    }
    NodeParts::destroy(parts_);
    parts_ = nullptr;
}

void* Node::operator new(std::size_t size) {
    return ::operator new(size, std::align_val_t{detail::kCacheLine});
}

void Node::operator delete(void* pointer, std::size_t size) noexcept {
    ::operator delete(pointer, size, std::align_val_t{detail::kCacheLine});
}

void Node::set_id(NodeId id) {
    // Id lookups are cached against the identity epoch, and this changes what an id names.
    g_identity_epoch.fetch_add(1, std::memory_order_relaxed);
    ident().id = id;
}

Dirty Node::dirt_on_insert(const Node& child) const {
    constexpr Dirty kAll = Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render;
    if (g_detached.empty()) {
        return kAll;
    }
    if (g_detached.take(&child) != this) {
        return kAll;
    }
    // An ancestor (or this node) with Style dirt of its own is about to restyle its subtree, which
    // the child will be part of; one that already restyled is what the row left behind.
    for (const Node* up = this; up != nullptr; up = up->parent_) {
        if (has_flag(up->dirty_, Dirty::Style)) {
            return kAll;
        }
    }
    return Dirty::Layout | Dirty::Paint | Dirty::Render;
}

Node& Node::add_child(std::unique_ptr<Node> child) {
    check_insert_depth(*child); // before any mutation: a refusal leaves the tree untouched
    note_structure_change(*this, *child, children_.size(), StructureOp::Insert);
    child->mark_dirty(dirt_on_insert(*child));
    child->parent_ = this;
    children_.push_back(std::move(child));
    wide_after_insert(children_.size() - 1);
    mark_dirty(Dirty::Layout | Dirty::Paint | Dirty::Render | Dirty::Children);
    absorb_child_dirty(children_.back()->subtree_dirty_);
    raise_subtree_height(1U + children_.back()->subtree_height());
    return *children_.back();
}

Node& Node::insert_child(std::size_t index, std::unique_ptr<Node> child) {
    check_insert_depth(*child); // before any mutation: a refusal leaves the tree untouched
    const std::size_t at = std::min(index, children_.size());
    note_structure_change(*this, *child, at, StructureOp::Insert);
    child->mark_dirty(dirt_on_insert(*child));
    child->parent_ = this;
    const auto inserted =
        children_.insert(children_.begin() + static_cast<std::ptrdiff_t>(at), std::move(child));
    wide_after_insert(at);
    mark_dirty(Dirty::Layout | Dirty::Paint | Dirty::Render | Dirty::Children);
    absorb_child_dirty((*inserted)->subtree_dirty_);
    raise_subtree_height(1U + (*inserted)->subtree_height());
    return **inserted;
}

std::unique_ptr<Node> Node::remove_child(const Node& child) {
    // From the back: a list detaches its items last to first, and a front-to-back search made that
    // quadratic in the list length.
    for (auto it = children_.end(); it != children_.begin();) {
        --it;
        if (it->get() != &child) {
            continue;
        }
        const std::size_t position = static_cast<std::size_t>(it - children_.begin());
        note_structure_change(*this, child, position, StructureOp::Remove);
        const std::size_t before = children_.size();
        std::unique_ptr<Node> removed = children_.take_at(position);
        if (before == kWideChildren) {
            wide::wide_erase(this);
        } else if (before > kWideChildren) {
            if (wide::WideEntry* entry = wide::wide_find(this)) {
                wide::wide_shift_remove(*entry, static_cast<std::uint32_t>(position));
            }
        }
        removed->parent_ = nullptr;
        g_detached.note(removed.get(), this);
        refresh_subtree_height(removed->subtree_height());
        mark_dirty(Dirty::Layout | Dirty::Paint | Dirty::Render | Dirty::Children);
        // The summary only shrinks when the child carried bits this node does not hold itself.
        if (has_any(removed->subtree_dirty_, ~dirty_)) {
            refresh_subtree_dirty();
        }
        return removed;
    }
    return nullptr;
}

const ChildList& Node::no_children() noexcept {
    static const ChildList none;
    return none;
}

void Node::park() {
    if (hints_.parked() || children_.empty()) {
        return;
    }
    for (std::size_t index = 0; index < children_.size(); ++index) {
        note_structure_change(*this, *children_[index], index, StructureOp::Remove);
    }
    hints_.set_parked(true);
    mark_dirty(Dirty::Layout | Dirty::Paint | Dirty::Render | Dirty::Children);
    refresh_subtree_dirty();
}

void Node::unpark() {
    if (!hints_.parked()) {
        return;
    }
    hints_.set_parked(false);
    for (std::size_t index = 0; index < children_.size(); ++index) {
        note_structure_change(*this, *children_[index], index, StructureOp::Insert);
    }
    for (const auto& child : children_) {
        child->mark_subtree_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render);
    }
    mark_dirty(Dirty::Layout | Dirty::Paint | Dirty::Render | Dirty::Children);
    // A parked node's list was not kept (its children were not visited), so rebuild it from the
    // children now that they are all marked.
    if (children_.size() >= kWideChildren) {
        wide::wide_erase(this);
        (void)wide_entry();
    }
}

void forget_detached_children() noexcept {
    g_detached.clear();
}

std::vector<const Node*>* set_style_mark_log(std::vector<const Node*>* log) noexcept {
    return std::exchange(g_style_mark_log, log);
}

void Node::mark_dirty(Dirty flags) {
    if (flags == Dirty::Clean) {
        return;
    }
    if (g_style_mark_log != nullptr && (flags & Dirty::Style) != Dirty::Clean) {
        g_style_mark_log->push_back(this);
    }

    const Dirty summary_before = subtree_dirty_;
    dirty_ |= flags;
    subtree_dirty_ |= flags;
    // The cached subtree paint box (issue #735, slice C) is invalidated here, in the one walk every
    // paint-visible mutation already takes, rather than at each call site: a mutation that can move
    // a painted pixel marks Paint, and this reaches the node and every ancestor. That is what makes
    // the invalidation complete - see subtree_paint_bounds() for the argument. The walk runs to the
    // root even when the dirty propagation below can stop early, because a node whose
    // `subtree_dirty_` already carries Paint may have got it from `refresh_subtree_dirty` (a
    // child's clear), which does not invalidate anything.
    if ((flags & Dirty::Paint) != Dirty::Clean) {
        for (Node* node = this; node != nullptr; node = node->parent_) {
            node->ident().box.invalidate_cache();
        }
    }
    const Node* child = this;
    Dirty child_before = summary_before;
    for (Node* ancestor = parent_; ancestor != nullptr; ancestor = ancestor->parent_) {
        // A child whose summary was Clean is not in a wide parent's list yet; one that already
        // carried bits is (the list invariant, wide_children.hpp), so only the transition pays.
        if (child_before == Dirty::Clean) {
            ancestor->track_dirty_child(*child);
        }
        // A parked node hides everything below it from the passes (ADR-087): a write inside it
        // marks nothing from here up, and the whole subtree is marked when it is unparked.
        if (ancestor->hints_.parked() || (ancestor->subtree_dirty_ & flags) == flags) {
            break;
        }
        child = ancestor;
        child_before = ancestor->subtree_dirty_;
        ancestor->subtree_dirty_ |= flags;
    }
}

void Node::mark_subtree_dirty(Dirty flags) {
    if (flags == Dirty::Clean) {
        return;
    }
    mark_dirty(flags);
    for (const auto& child : live_children()) {
        child->mark_subtree_dirty(flags);
    }
}

void Node::clear_dirty(Dirty flags) {
    const Dirty remaining = dirty_ & ~flags;
    if (remaining == dirty_) {
        return;
    }
    dirty_ = remaining;
    refresh_subtree_dirty();
}

void Node::clear_subtree_dirty(Dirty flags) {
    if (flags == Dirty::Clean || !has_any(subtree_dirty_, flags)) {
        return;
    }
    clear_subtree_dirty_below(flags);
    // Only the ancestors of the cleared root can still be stale; they re-derive from their
    // children.
    if (parent_ != nullptr) {
        parent_->refresh_subtree_dirty();
    }
}

void Node::clear_subtree_dirty_below(Dirty flags) {
    // Post-order: each node recomputes its summary exactly once, from children that are already
    // final. Clearing node by node with `clear_dirty` made every child's change re-scan the whole
    // child list of its parent, which is quadratic in the width of a wide container.
    Dirty next = dirty_ & ~flags;
    if (wide::WideEntry* entry = wide_entry()) {
        // Only the listed children can carry bits; the list keeps the ones that still do.
        std::size_t kept = 0;
        for (const std::uint32_t position : entry->dirty) {
            if (position >= children_.size()) {
                continue;
            }
            Node& child = *children_[position];
            if (has_any(child.subtree_dirty_, flags)) {
                child.clear_subtree_dirty_below(flags);
            }
            next |= child.subtree_dirty_;
            if (child.subtree_dirty_ != Dirty::Clean) {
                entry->dirty[kept++] = position;
            }
        }
        entry->dirty.resize(kept);
    } else {
        for (const auto& child : live_children()) {
            if (has_any(child->subtree_dirty_, flags)) {
                child->clear_subtree_dirty_below(flags);
            }
            next |= child->subtree_dirty_;
        }
    }
    dirty_ = dirty_ & ~flags;
    subtree_dirty_ = next;
}

void Node::absorb_child_dirty(Dirty bits) {
    for (Node* node = this; node != nullptr && (node->subtree_dirty_ & bits) != bits;
         node = node->parent_) {
        const Dirty before = node->subtree_dirty_;
        node->subtree_dirty_ |= bits;
        if (before == Dirty::Clean && node->parent_ != nullptr) {
            node->parent_->track_dirty_child(*node);
        }
    }
}

void Node::refresh_subtree_dirty() {
    Dirty next = dirty_;
    if (wide::WideEntry* entry = wide_entry()) {
        // Every child outside the list is Clean, so only the listed ones can add bits. The list
        // drops the children that turned out Clean.
        std::size_t kept = 0;
        for (const std::uint32_t position : entry->dirty) {
            if (position >= children_.size()) {
                continue;
            }
            const Dirty child = children_[position]->subtree_dirty_;
            next |= child;
            if (child != Dirty::Clean) {
                entry->dirty[kept++] = position;
            }
        }
        entry->dirty.resize(kept);
    } else {
        for (const auto& child : live_children()) {
            next |= child->subtree_dirty();
        }
    }
    if (next == subtree_dirty_) {
        return;
    }
    subtree_dirty_ = next;
    if (parent_ != nullptr) {
        parent_->refresh_subtree_dirty();
    }
}

void Node::on_event(Event&) {}

} // namespace tessera::ui
