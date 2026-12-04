// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/stable_vector.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui::style {

// Node address to slot, open addressing with linear probing and backward-shift deletion (no
// tombstones). The style tree asks it for a slot every time a walk skips or jumps, which paint's
// culled walk does for every node it visits; a node-based `std::unordered_map` there cost a cache
// miss per lookup and an allocation per insert. Slots are never `kNone`.
class SlotIndex {
public:
    static constexpr std::size_t kNone = static_cast<std::size_t>(-1);

    void reserve(std::size_t entries) {
        std::size_t capacity = 16;
        while (capacity < entries * 2) {
            capacity *= 2;
        }
        if (capacity > cells_.size()) {
            rehash(capacity);
        }
    }
    // Inserts, or overwrites the slot of a key that is already present.
    void set(const Node* key, std::size_t slot) {
        if ((count_ + 1) * 2 > cells_.size()) {
            rehash(cells_.empty() ? 16 : cells_.size() * 2);
        }
        const std::size_t mask = cells_.size() - 1;
        std::size_t at = home(key);
        while (cells_[at].key != nullptr && cells_[at].key != key) {
            at = (at + 1) & mask;
        }
        count_ += cells_[at].key == nullptr ? 1 : 0;
        cells_[at] = Cell{key, slot};
    }
    [[nodiscard]] std::size_t get(const Node* key) const {
        if (cells_.empty()) {
            return kNone;
        }
        const std::size_t mask = cells_.size() - 1;
        for (std::size_t at = home(key); cells_[at].key != nullptr; at = (at + 1) & mask) {
            if (cells_[at].key == key) {
                return cells_[at].value;
            }
        }
        return kNone;
    }
    // Removes `key` only while it still maps to `slot`: an address can have been reused.
    void erase_if(const Node* key, std::size_t slot) {
        if (cells_.empty()) {
            return;
        }
        const std::size_t mask = cells_.size() - 1;
        std::size_t hole = home(key);
        while (cells_[hole].key != nullptr && cells_[hole].key != key) {
            hole = (hole + 1) & mask;
        }
        if (cells_[hole].key == nullptr || cells_[hole].value != slot) {
            return;
        }
        // Shift later members of the probe run back over the hole so lookups never need a marker.
        for (std::size_t next = (hole + 1) & mask; cells_[next].key != nullptr;
             next = (next + 1) & mask) {
            const std::size_t ideal = home(cells_[next].key);
            const bool movable =
                hole <= next ? (ideal <= hole || ideal > next) : (ideal <= hole && ideal > next);
            if (movable) {
                cells_[hole] = cells_[next];
                hole = next;
            }
        }
        cells_[hole] = Cell{};
        --count_;
    }

private:
    struct Cell {
        const Node* key = nullptr;
        std::size_t value = 0;
    };
    [[nodiscard]] std::size_t home(const Node* key) const {
        const std::uint64_t mixed =
            (static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(key)) >> 4) *
            0x9E3779B97F4A7C15ull;
        return static_cast<std::size_t>(mixed >> 32) & (cells_.size() - 1);
    }
    void rehash(std::size_t capacity) {
        std::vector<Cell> old = std::move(cells_);
        cells_.assign(capacity, Cell{});
        count_ = 0;
        for (const Cell& cell : old) {
            if (cell.key != nullptr) {
                set(cell.key, cell.value);
            }
        }
    }
    std::vector<Cell> cells_;
    std::size_t count_ = 0;
};

// Materializes selector-matching views for a scene subtree so the stylesheet engine can evaluate
// scene nodes without owning them. The view exposes tree structure, pseudo-state, and the element
// metadata the scene already stores (docs/design/scene-graph.md section 5): `tag` from
// `Node::element_kind()`, `id` from `Node::element_id()`, `classes` from the whitespace-separated
// `Node::class_name()`, and `has_text` from a `PaintKind::Text` payload. Attribute selectors see
// no attributes yet: `aria-*` metadata is owned by the accessibility lane and is not a selector
// input. Reconstruct the tree when children are added or removed.
//
// The scene stays the source of truth for interaction state: `view`/`compute` refresh the cached
// view from `Node::pseudo_state()`, so a tree captured before a focus change still resolves
// `:focus`/`:not(:focus)` against the new state. Reconstruct the tree when children are added or
// removed.
//
// `@container` rules resolve against ancestors whose computed `container-type` is `size` or
// `inline-size`. The host supplies each container's content-box size (typically from the layout
// read model) through `ContainerSizeFn`; a container with no size yet (before the first layout)
// leaves its rules unapplied, and the settle round re-resolves once it has one.
class SceneStyleTree {
public:
    // Writes the content-box width and height of `container`; returns false when it has none.
    using ContainerSizeFn = bool (*)(void* context, const Node& container, ContainerSize& out);

    // One query container in an ancestor chain, nearest last. The memo keeps the chain per slot so
    // a `@container` rule resolves without walking the ancestors again (issue #693).
    struct ContainerRef {
        const Node* node = nullptr;
        bool block_axis = false;
        std::string names; // whitespace-separated `container-name` list
    };

    explicit SceneStyleTree(const Node& root);

    // The tree-level container size source (ADR-041 slice 8b). When set, `@container` rules resolve
    // against the nearest ancestor query container's size; null (the default) leaves every
    // `@container` rule unapplied, which is what a host without the settle loop wants. The memo
    // stays in force either way: each entry carries the container chain it was computed under.
    void set_container_source(ContainerSizeFn size, void* context);

    // Returns the selector view for `node`, refreshing its pseudo-state from the scene node.
    // Returns nullptr when `node` is not part of the captured tree.
    [[nodiscard]] const StyleNode* view(const Node& node);

    // Computes the style for `node` from `sheet`, cascading through its captured ancestors. Nodes
    // outside the captured tree resolve to the registry's initial style.
    [[nodiscard]] ComputedStyle compute(const CompiledStyleSheet& sheet, const Node& node,
                                        ContainerSizeFn container_size = nullptr,
                                        void* container_context = nullptr);

    // A per-generation memo (issue #711). Each node's computed style is computed once from its
    // parent's memoised style (instead of recomputing the whole ancestor chain per node, which made
    // a node's cost proportional to its depth), and `resolve` hands out references into it.
    // `begin_memo` starts a generation; the entries stay valid after `end_memo` so the paint pass
    // reads them instead of re-cascading every culled node. A generation is one selector tree:
    // every style input (class, id, attribute, pseudo-state, inline style, theme, media) marks
    // `Dirty::Style`, which makes the host rebuild the tree and restyle, so a stale entry never
    // outlives the edit that changed it.
    //
    // `@container` rules are memoised too, since issue #693: an entry records the query-container
    // chain it was computed under, so a child resolves its nearest container without walking the
    // ancestors. A container whose size crossed a condition marks its descendants `Dirty::Style`
    // (`ContainerQueryTracker`), which erases exactly those entries.
    // `keep_entries` continues the previous generation: only the subtrees `restyle_subtree` erased
    // are recomputed.
    void begin_memo(bool keep_entries = false);
    void end_memo();
    [[nodiscard]] bool memo_active() const {
        return memo_active_;
    }
    // Same value as `compute(sheet, node)`, without a copy; the reference lives until the next
    // `begin_memo` or the tree's destruction. Requires an active memo.
    [[nodiscard]] const ComputedStyle& resolve(const CompiledStyleSheet& sheet, const Node& node);

    // Re-reads the selector views of `node` and its descendants from the scene and drops their
    // memoised styles, so the next `resolve` recomputes exactly that subtree (a node's computed
    // style depends only on itself and its ancestors; see `CompiledStyleSheet::subtree_local`).
    // Valid only while the scene's shape is unchanged (`built_for_structure_epoch`).
    //
    // Each dropped entry's layout digest is remembered first (see `restyled_layout_changed`), so a
    // caller can ask whether the restyle moved any box without rebuilding the layout input.
    void restyle_subtree(const Node& node);
    // Like `restyle_subtree`, but only `node` itself: its descendants keep their memoised styles.
    // Sound only when the change cannot reach a descendant (a non-inherited property written in
    // place, such as the root's width and height on a window resize). Recorded in `restyled_nodes`,
    // not `restyled_roots`, so a caller never treats the descendants as restyled.
    void restyle_node(const Node& node);
    // How many nodes had their style computed (not read from the memo) since the last call, for the
    // perf counters. Resets on read.
    [[nodiscard]] std::uint64_t take_resolved() noexcept {
        return std::exchange(resolved_, std::uint64_t{0});
    }

    // Forgets the restyled nodes recorded so far. Call it before a restyle round, so the answer
    // below describes that round only.
    void clear_restyled() {
        restyled_.clear();
        restyled_roots_.clear();
        restyled_nodes_.clear();
    }

    // True when the restyle since `clear_restyled` changed a layout-affecting property on any node
    // it touched, or when that cannot be proven (a node with no digest yet, or no memoised style).
    //
    // This is the layout-unchanged gate (issue #735, slice A). `ComputedStyle::cached_digest` is a
    // digest of exactly the layout longhands `layout_signature` folds in, cached with the shared
    // entries, so after the first layout pass every unchanged node answers from one load. Comparing
    // it before and after a restyle therefore costs one resolve per *restyled* node instead of a
    // `build_layout_input` walk plus a signature hash over the whole tree.
    //
    // Requires an active memo (the restyled nodes are recomputed here). A `false` answer is only
    // sound together with the caller's own checks that the tree shape, the viewport and the
    // safe-area insets did not move: those are layout inputs that no computed style carries.
    [[nodiscard]] bool restyled_layout_changed(const CompiledStyleSheet& sheet);

    // The topmost nodes whose subtree this round restyled, in the order `restyle_subtree` was
    // called. A node's computed style depends only on itself and its ancestors, so a node outside
    // every one of these subtrees kept its style - which is what lets the scene sync visit only
    // these subtrees and their ancestors (issue #735, slice B).
    //
    // Empty when the tree was rebuilt rather than patched: a rebuild recomputes every node, so
    // there is no "unchanged" set to skip.
    [[nodiscard]] const std::vector<const Node*>& restyled_nodes() const {
        return restyled_nodes_;
    }
    [[nodiscard]] const std::vector<const Node*>& restyled_roots() const {
        return restyled_roots_;
    }
    [[nodiscard]] std::uint64_t built_for_structure_epoch() const {
        return structure_epoch_;
    }

    // Brings the tree up to date with child-list changes without capturing the scene again: every
    // node under `root` marked `Dirty::Children` has its captured children matched against the
    // scene's, by node and serial. A child already captured under that parent keeps its slot and
    // its memoised style; a child that is new, or whose address a different node took, gets a fresh
    // subtree of slots (style computed on first `resolve`); a captured child that is gone has its
    // subtree retired. A node that moved here from another parent re-reads its views, as a restyle
    // does. Slots are appended, never renumbered, so every reference `resolve` handed out stays
    // valid.
    //
    // Returns false, leaving the tree to be rebuilt, when it cannot vouch for the result: a parent
    // that was never captured, or too many retired slots (see `needs_rebuild`). The caller must
    // not use this with a sheet whose styles depend on siblings or descendants
    // (`CompiledStyleSheet::subtree_local`), because a new child can then change the style of
    // nodes this does not restyle.
    [[nodiscard]] bool reconcile(const Node& root);
    // True when retired slots outnumber live ones enough that a rebuild is cheaper than carrying
    // them.
    [[nodiscard]] bool needs_rebuild() const noexcept {
        return dead_slots_ > 1024 && dead_slots_ > live_slots();
    }

private:
    struct Entry {
        const Node* node = nullptr;
        StyleNode view;
        // Backing storage of the class names `view.classes` points at: a copy of the node's class
        // string, which the views slice.
        std::string class_storage;
    };

    void build(const Node& node, StyleNode* parent);
    void build_node(const Node& node, StyleNode* parent, std::size_t parent_slot);
    // Appends one slot for `node` and fills its view; the caller links it to its parent's children.
    std::size_t add_slot(const Node& node, StyleNode* parent, std::size_t parent_slot);
    // Appends slots for `node` and everything under it, linked to `parent`.
    std::size_t append_subtree(const Node& node, StyleNode* parent, std::size_t parent_slot);
    bool reconcile_below(const Node& node);
    bool reconcile_parent(const Node& node);
    // Retires `slot` and every slot under it. Reads only the slot tables, never the nodes: a
    // retired node may already be freed.
    void retire_subtree(std::size_t slot);
    void drop_style(std::size_t slot);
    [[nodiscard]] std::size_t live_slots() const noexcept {
        return slot_nodes_.size() - dead_slots_;
    }
    void fill_view(Entry& entry, const Node& node, StyleNode* parent);
    void refresh(const Node& node, StyleNode* parent);
    // Re-reads one node's view and drops its memo; returns its entry (null when not captured).
    Entry* refresh_one(const Node& node, StyleNode* parent);
    [[nodiscard]] StyleNode* mutable_view(const Node& node);
    // Appends `node` to `chain` when its computed style makes it a query container.
    static void append_container(std::vector<ContainerRef>& chain, const Node& node,
                                 const ComputedStyle& computed);

    bool memo_active_ = false;
    // Computed styles (inline declarations included), one slot per `entries_` element: a dense
    // array in traversal order instead of a node-keyed hash map (issue #735, slice G). `resolve`
    // hands out references into it, so it never moves an element: it only appends (`reconcile`).
    StableVector<ComputedStyle, 256> memo_;
    // Whether `memo_[i]` holds a style for `entries_[i]`. A separate byte array, so the hit path
    // reads one byte per node instead of the entry's view.
    std::vector<std::uint8_t> memoised_;
    // The query-container chain of each slot, nearest last, so a `@container` rule resolves without
    // walking the ancestors again (issue #693). Sized lazily, on the first `resolve` of a sheet
    // that actually has container queries: a sheet without them pays nothing, which is the common
    // case.
    std::vector<std::vector<ContainerRef>> containers_;
    // The registry's initial style for a node outside the captured tree. Every such node resolves
    // to the same value, so one slot serves them all; `begin_memo(false)` drops it with the rest.
    std::optional<ComputedStyle> outside_style_;
    // Nodes whose memoised style `restyle_subtree` dropped in this round, with the layout digest
    // their style had before the drop. `restyled_layout_changed` compares each against the style
    // the restyle produced.
    struct RestyledEntry {
        const Node* node = nullptr;
        std::uint64_t digest = 0;
    };
    std::vector<RestyledEntry> restyled_;
    // The topmost nodes `restyle_subtree` was called on this round (see `restyled_roots`).
    std::vector<const Node*> restyled_roots_;
    // The nodes `restyle_node` was called on this round: restyled alone, descendants untouched.
    std::vector<const Node*> restyled_nodes_;
    // Chunks of 128 rather than a deque's 512 bytes: the captured entry is ~200 bytes, so a deque
    // allocated once per two nodes.
    StableVector<Entry, 128> entries_;
    // Node to slot, for callers that are not a pre-order walk (restyle, view lookups). Built on
    // first use from `slot_nodes_`: a whole-scene resolve never needs it (the cursor answers the
    // walk and `parent_slot_` answers the parent), and inserting every node into a hash map at
    // build time was a quarter of the style stage's samples on the cold frame.
    mutable SlotIndex index_;
    mutable bool index_built_ = false;
    // The slot of each slot's parent, or kNoSlot for the root of the captured tree.
    std::vector<std::size_t> parent_slot_;
    // Per slot: the serial of the node it was captured for (an address can be reused, a serial
    // cannot), whether it is live, the slots of its captured children in order, and a scratch mark
    // for reconcile.
    std::vector<std::uint32_t> slot_serial_;
    std::vector<std::uint8_t> live_;
    std::vector<std::vector<std::uint32_t>> child_slots_;
    std::vector<std::uint32_t> mark_;
    std::uint32_t mark_generation_ = 0;
    std::size_t dead_slots_ = 0;
    // The node of each slot, in the same traversal order, and the slot a pre-order walk is expected
    // to ask for next. `resolve` is called for every node of a whole-scene walk in tree order, so
    // checking `slot_nodes_[cursor_]` first answers it with one comparison against a contiguous
    // array, and the node-keyed hash lookup is only paid when the walk skips or jumps.
    std::vector<const Node*> slot_nodes_;
    std::size_t cursor_ = 0;
    static constexpr std::size_t kNoSlot = static_cast<std::size_t>(-1);
    [[nodiscard]] std::size_t slot_of(const Node& node) const;
    [[nodiscard]] std::size_t find_slot(const Node* node) const;
    const ComputedStyle& resolve_slot(const CompiledStyleSheet& sheet, std::size_t slot);
    std::uint64_t structure_epoch_ = 0;
    std::uint64_t resolved_ = 0;
    ContainerSizeFn container_size_ = nullptr;
    void* container_context_ = nullptr;
};

} // namespace tessera::ui::style
