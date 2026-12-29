// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/child_list.hpp"
#include "tessera/ui/scene/event_type.hpp"
#include "tessera/ui/scene/node_geometry_api.hpp"
#include "tessera/ui/scene/node_hints.hpp"
#include "tessera/ui/scene/node_identity.hpp"
#include "tessera/ui/scene/node_input_policy.hpp"
#include "tessera/ui/scene/node_interaction_api.hpp"
#include "tessera/ui/scene/node_metadata.hpp"
#include "tessera/ui/scene/node_metadata_api.hpp"
#include "tessera/ui/scene/node_paint_extent.hpp"
#include "tessera/ui/scene/node_parts.hpp"
#include "tessera/ui/scene/node_placement.hpp"
#include "tessera/ui/scene/node_scroll.hpp"
#include "tessera/ui/scene/node_scroll_api.hpp"
#include "tessera/ui/scene/node_scroll_style.hpp"
#include "tessera/ui/scene/node_types.hpp"
#include "tessera/ui/scene/wide_children.hpp"
#include "tessera/ui/style/computed/cursor_value.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// One node of the retained scene graph: identity and tree structure, dirty-domain bookkeeping and
// hit testing, plus the storage of every role.
//
// The public surface is composed from four role bases (docs/architecture/god-type-audit-v1.md
// section 3.1), each in its own header so a change to one role's API starts there and not in the
// tree's most-included header:
//   `NodeGeometryApi`    box, transform, z-index, paint outsets, glass inputs, `world_*`;
//   `NodeInteractionApi` visibility, hit eligibility, focus policy, cursor, pseudo state;
//   `NodeScrollApi`      scrollable axes, offset, scrollport insets, scroll style inputs;
//   `NodeMetadataApi`    kind/id/class/part/role, aria, inline style, event bindings, paint
//   payload.
// The bases carry no data and no virtual member. The storage is the node's first cache line
// (the tree links, the box, the one-byte hot half of each role) plus `parts_`, a block of 64-byte
// slots for everything else (`node_parts.hpp`; `kNodeSizeBudget` and the allocation-count test
// encode the measured decision, docs/design/performance.md, memory budgets); the bases reach it
// through `node()` and are befriended below. `NodeScroll` and `NodeMetadata` own the two
// state-heavy halves. The setters stay on the node's own spelling because those calls carry frame
// policy (which dirty domain a change raises) that belongs to the tree and not to a value type.
namespace tessera::ui {

// `Event` is only ever named through a reference here (`on_event`, `run_event_bindings`,
// `dispatch_event`), so the payload header is not needed. `event_type.hpp` above supplies
// `EventType`, which the binding table stores by value. This is what keeps `node.hpp` - included by
// 80 translation units - from pulling the 41k-line `event.hpp`.
struct Event;

// MSVC applies the empty-base optimization to only the first of several empty bases unless the
// class opts in. The role bases are empty, so without this `sizeof(Node)` would grow by one padded
// word per extra base on the Windows lane.
#if defined(_MSC_VER) && !defined(__clang__)
#define TESSERA_EMPTY_BASES __declspec(empty_bases)
#else
#define TESSERA_EMPTY_BASES
#endif

class TESSERA_EMPTY_BASES Node : public NodeGeometryApi,
                                 public NodeInteractionApi,
                                 public NodeScrollApi,
                                 public NodeMetadataApi {
public:
    explicit Node(NodeId id = 0);
    // Out of line for the same reason `NodeMetadata`'s is: the implicit destructor instantiates
    // `unique_ptr<optional<PaintData>>::~unique_ptr`, which needs the complete `PaintData`.
    virtual ~Node();

    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;

    // Heap nodes start on a cache-line boundary. `sizeof(Node)` is five lines exactly, so an
    // aligned node occupies five lines and an unaligned one (16-byte malloc) straddles six, and
    // which fields share a line is only meaningful once the object's start is fixed. A class-level
    // allocator instead of `alignas(64)` on the type: an over-aligned `Node` would pad every
    // derived class (tests, generated components) and trip MSVC's C4324 on each. Stack and by-value
    // nodes are not aligned; that costs speed, never correctness.
    [[nodiscard]] static void* operator new(std::size_t size);
    static void operator delete(void* pointer, std::size_t size) noexcept;

    // The nested spellings generated code, tests and the bridges use; the types live in
    // `node_types.hpp` and `node_metadata.hpp`.
    using PaintOutsets = tessera::ui::PaintOutsets;
    using FocusGroup = tessera::ui::FocusGroup;
    using AriaAttribute = tessera::ui::AriaAttribute;
    using AriaKey = tessera::ui::AriaKey;
    using AriaLive = tessera::ui::AriaLive;
    using AriaRole = tessera::ui::AriaRole;
    using InlineStyleDeclaration = tessera::ui::InlineStyleDeclaration;
    using EventBinding = tessera::ui::EventBinding;
    using BoundEventHandler = tessera::ui::BoundEventHandler;

    static constexpr std::size_t kMaxMetadataBytes = tessera::ui::kMaxMetadataBytes;
    static constexpr std::size_t kMaxClassListBytes = tessera::ui::kMaxClassListBytes;
    static constexpr std::size_t kMaxAriaPairs = tessera::ui::kMaxAriaPairs;
    static constexpr std::size_t kMaxAriaNameBytes = tessera::ui::kMaxAriaNameBytes;
    static constexpr std::size_t kMaxAriaValueBytes = tessera::ui::kMaxAriaValueBytes;
    static constexpr std::size_t kMaxInlineStyleDeclarations =
        tessera::ui::kMaxInlineStyleDeclarations;
    static constexpr std::size_t kMaxInlineStyleNameBytes = tessera::ui::kMaxInlineStyleNameBytes;
    static constexpr std::size_t kMaxInlineStyleValueBytes = tessera::ui::kMaxInlineStyleValueBytes;
    static constexpr std::size_t kMaxEventBindings = tessera::ui::kMaxEventBindings;
    static constexpr std::uint32_t kMaxDepth = tessera::ui::kMaxSceneDepth;

    [[nodiscard]] NodeId id() const {
        return parts_->identity().id;
    }
    // Assigns the runtime id of a node that was not built with one (a pooled virtual item node,
    // which `NodeRecycler` constructs with id 0). The id participates in scene lookups (layout
    // boxes, keyed focus, input capture), so callers must assign a unique id before attaching the
    // node and must never change it afterwards.
    void set_id(NodeId id);
    // A number no other node of this process has had, assigned at construction and never changed.
    // `id()` is chosen by the caller and may repeat (a pooled node, two generated components);
    // the serial is what a cache keys a slot on when it must tell "this node" from "a node that
    // took its address" or "its id". Wraps after 2^32 constructions, which skips 0.
    [[nodiscard]] std::uint32_t serial() const {
        return parts_->identity().serial;
    }
    [[nodiscard]] Node* parent() const {
        return parent_;
    }

    // The owned children, parked ones included: what a mutation or a lookup by identity needs.
    [[nodiscard]] const ChildList& children() const {
        return children_;
    }
    // The children a pass visits: none while this node is parked. Every whole-scene walk (style,
    // layout, paint, hit test, accessibility, focus, animation) iterates this, so a parked subtree
    // costs those passes nothing.
    [[nodiscard]] const ChildList& live_children() const {
        return hints_.parked() ? no_children() : children_;
    }
    [[nodiscard]] bool parked() const {
        return hints_.parked();
    }
    // Levels below this node to its deepest descendant (0 for a leaf), exact at all times - see
    // `kMaxSceneDepth` in node_types.hpp for why the tree is bounded at all. The value lives in
    // the identity slot's slack, in the padding before `box`, so `sizeof(Node)` never grew for it.
    [[nodiscard]] std::uint32_t subtree_height() const {
        return ident().subtree_height;
    }
    // Parks the children (ADR-087, dormant subtrees): the journal sees each child leave, so every
    // cache drops its records, and the passes skip the subtree until `unpark`. A write to a parked
    // descendant marks nothing above this node. A node with no children stays unparked.
    void park();
    // Brings the children back: each is journalled as inserted and the whole subtree is marked
    // dirty, since the caches forgot it.
    void unpark();
    // Appends an owned child and returns it. Throws `std::invalid_argument` when the insertion
    // would make any root-to-leaf path deeper than `kMaxDepth` (`kMaxSceneDepth`): the refusal
    // happens before any tree state changes, so the child stays unmodified in the caller's hands
    // only in the sense that it is destroyed with the exception - the parent and the rest of the
    // tree are exactly as they were. The check is O(depth) at mutation time (a parent walk plus
    // the child's cached height), never per frame; see node_types.hpp.
    Node& add_child(std::unique_ptr<Node> child);
    // Inserts an owned child at `index` (clamped to the current child count, so a value at or above
    // size() appends). The dirty marks are the same as add_child. Generated code uses this to put a
    // conditional branch or a keyed-list item at its source position without rebuilding siblings.
    // The depth refusal is the same as add_child's.
    Node& insert_child(std::size_t index, std::unique_ptr<Node> child);
    // Detaches and returns the owned child so callers can destroy or reattach a subtree. Returns
    // nullptr when `child` is not a direct child of this node.
    [[nodiscard]] std::unique_ptr<Node> remove_child(const Node& child);

    void mark_dirty(Dirty flags);
    // What `add_child`/`insert_child` mark on `child`: everything, except Style for a child that
    // was detached from this same parent since the last style pass (a reorder).
    [[nodiscard]] Dirty dirt_on_insert(const Node& child) const;
    // The insertion guard behind `add_child`/`insert_child`: the depth of this node (parent-chain
    // length) plus the child's subtree height must stay within `kMaxSceneDepth`. Walking the
    // parents is O(depth) at mutation time - the same walk `mark_dirty` already takes - and the
    // child's height is its cached exact value, so attaching a built subtree under a deep node is
    // refused without ever walking that subtree (a virtual list reattaches subtrees constantly).
    // Throws `std::invalid_argument` before anything is mutated; see `kMaxSceneDepth`.
    void check_insert_depth(const Node& child) const;
    // Raises this node's `subtree_height` to at least `height` and carries the raise up the
    // ancestor chain while each ancestor is shorter than the level below it plus one - the same
    // early stop `absorb_child_dirty` takes, so reattaching a row under its old parent touches a
    // handful of nodes. Insertion only ever raises the height, so no child scan is needed here.
    void raise_subtree_height(std::uint32_t height);
    // Recomputes this node's `subtree_height` from its remaining children (one level plus the
    // tallest child) after a child of height `lost` left, and repeats up the chain while a node's
    // height actually shrinks. The child scan is paid only by removals, never by frames, and ends
    // at the first child as tall as the one that left.
    void refresh_subtree_height(std::uint32_t lost);
    void clear_dirty(Dirty flags);
    // Marks `flags` on this node and every descendant (pre-order, allocation-free). Needed when an
    // ancestor's own state composites the whole subtree: a changed `opacity` fades every child, so
    // repainting only the ancestor's box would leave the children stale (paint-pass.md section
    // 14.1). The dirty pass then reports each node, which is what makes damage cover the subtree.
    void mark_subtree_dirty(Dirty flags);
    // Clears `flags` on this node and every descendant, and re-derives the summaries of the
    // ancestors once. The result is the same as calling `clear_dirty` on each dirty node, at one
    // pass over the dirty part of the subtree instead of a re-scan of every parent per cleared
    // child.
    void clear_subtree_dirty(Dirty flags);
    [[nodiscard]] Dirty dirty() const {
        return dirty_;
    }
    [[nodiscard]] Dirty subtree_dirty() const {
        return subtree_dirty_;
    }
    // The side-table view of a parent with at least `kWideChildren` live children: the children
    // that may carry a dirty subtree and, once `subtree_paint_bounds()` has run, their vertical
    // extents. False for a narrow or parked node, where every child is visited. See
    // wide_children.hpp.
    [[nodiscard]] bool wide_children(WideChildren& out) const;

    [[nodiscard]] bool hit_test(float x, float y) const;
    // Deepest hit target under the point, in paint order. A `pointer-events: none` node is not a
    // target but its children are still searched (stylesheet-v1 section 11). It stays a member of
    // `Node`: it is the mouse-move hot path and reads geometry, scroll and interaction state at
    // once.
    [[nodiscard]] Node* hit_test_deep(float x, float y);

    virtual void on_event(Event& event);

private:
    friend class NodeGeometryApi;
    friend class NodeInteractionApi;
    friend class NodeScrollApi;
    friend class NodeMetadataApi;
    friend struct NodeLayoutCheck; // pins the first-line layout in node.cpp

    [[nodiscard]] static const ChildList& no_children() noexcept;
    void refresh_subtree_dirty();
    // The side-table entry of a wide, unparked parent; rebuilt from the children when missing. Null
    // for any other node.
    [[nodiscard]] wide::WideEntry* wide_entry() const;
    // Records that `child` (one of this node's children) has just gone from a Clean to a dirty
    // subtree summary, so the entry lists it. A no-op for a narrow parent.
    void track_dirty_child(const Node& child);
    // Keeps the entry in step with a child inserted at `at` (already in `children_`).
    void wide_after_insert(std::size_t at);
    // Adds a new child's summary bits to this node and the ancestors that lack them. Adding a child
    // can only raise the summary, so this replaces the re-derive-from-every-child scan, which made
    // building a wide container one pass over its children per child (quadratic in the width).
    void absorb_child_dirty(Dirty bits);
    void clear_subtree_dirty_below(Dirty flags);

    // The two halves of `hit_test_deep` once the point has been mapped into a node's space, so the
    // descent maps it one level at a time instead of inverting the whole parent chain per node.
    // `hit_test_local` takes a point in this node's box space; `hit_test_in_parent_space` takes one
    // in the parent's content space, maps it into this node's space and prunes by the cached
    // subtree paint box before descending.
    [[nodiscard]] Node* hit_test_local(float local_x, float local_y);
    [[nodiscard]] Node* hit_test_in_parent_space(float parent_x, float parent_y);
    // `hit_test_local`'s search of the children for a wide parent, by its vertical index; false
    // when the index does not apply and every child must be asked.
    [[nodiscard]] bool hit_test_indexed(float x, float y, Node*& hit);

    // --- Members: the hot line and one pointer (docs/design/cache-lines.md section 10) -----------
    //
    // `sizeof(Node)` is 64: exactly one cache line, and heap nodes start on one (`operator new`).
    // Everything the whole-scene passes read at every node - the dirty pass, the hit-test descent,
    // the paint cull walk - is here, and everything else is behind `parts_`: one block of 64-byte
    // slots (`node_parts.hpp`), the identity slot always, the decor, placement, scroll and
    // attachment slots only after a first write. `NodeLayoutCheck` in node.cpp pins the offsets.
    //
    // vptr 8, then the tree links, the box, the one-byte hot half of each role, and the block.
    Node* parent_ = nullptr;
    ChildList children_;
    // `mutable` because `set_span_bounds` writes it through a const scene (issue #733 item 4).
    // Every other write goes through `set_bounds`, which is non-const, so the mutability is
    // confined to the one paint-derived path.
    mutable rhi::Rect bounds_;
    NodeHints hints_; // presence/derived bits about the on-demand slots
    Dirty dirty_ = Dirty::Clean;
    Dirty subtree_dirty_ = Dirty::Clean;
    NodeInputPolicy input_;        // visibility, hit eligibility, focus bits, user-select, cursor
    NodeScrollStyle scroll_style_; // scrollable axes and the scroll style enums
    NodeParts* parts_ = nullptr;   // owned; never null between the constructor and the destructor

    // The identity slot: always stored, so these never allocate. The cached subtree box is
    // `mutable` inside `NodeSubtreeBox`, which is why this is const.
    [[nodiscard]] NodeIdentity& ident() const noexcept {
        return parts_->identity();
    }
    // The scroll offset of this node's content. A non-scrollable axis is pinned at 0 by the setter,
    // so the offset slot is read only for a scroll container: a walk over plain nodes never leaves
    // the first line for it.
    [[nodiscard]] float scroll_x_offset() const noexcept {
        return scroll_style_.scrollable_x() ? peek<NodeScroll>().scroll_x() : 0.0f;
    }
    [[nodiscard]] float scroll_y_offset() const noexcept {
        return scroll_style_.scrollable_y() ? peek<NodeScroll>().scroll_y() : 0.0f;
    }
    // The built-in pinch-zoom scale. Only a scrollable node can be zoomable (`set_zoomable`
    // enables both axes), so a non-scrollable node never leaves the first line for the slot and
    // answers the neutral scale.
    [[nodiscard]] float scroll_zoom_factor() const noexcept {
        return scroll_style_.scrollable() ? peek<NodeZoom>().zoom() : 1.0f;
    }
    // The slot's value, or a shared default when the node never stored one: a read never allocates.
    template<class T> [[nodiscard]] const T& peek() const noexcept {
        return parts_->peek<T>();
    }
    // The slot, stored on demand. Moves the block: no reference into it survives this call.
    template<class T> [[nodiscard]] T& slot() {
        return NodeParts::ensure<T>(parts_);
    }
    // Applies `fn(T&) -> bool` (true: a value changed) to the slot. A write that would leave the
    // default value on a node without the slot is answered from a scratch copy and stores nothing,
    // so setting a default (an empty outset, an identity transform) costs no cache line.
    template<class T, class Fn> bool write_slot(Fn&& fn) {
        if (T* stored = parts_->find<T>()) {
            return fn(*stored);
        }
        T probe{};
        if (!fn(probe)) {
            return false;
        }
        return fn(slot<T>());
    }
};

// Memory budget of one scene node (docs/design/performance.md); raise it only with a recorded
// decision. History: 336 -> 320 (#285 flags word), 320 -> 312 (C4 member reorder), 312 -> 328
// (#735 slice C: the cached subtree paint box), 328 -> 320 (the `NodeScroll`/`NodeMetadata` split),
// 320 -> 312 (the element kind is a 2-byte id), 312 -> 304 (the 16-byte `ChildList`), 304 -> 64:
// everything that is not read at every node moved behind `parts_`, the block of 64-byte slots in
// `node_parts.hpp`. The node is one cache line; a plain node also owns one identity slot (one more
// line), so 128 bytes in two allocations instead of 304 in one.
inline constexpr std::size_t kNodeSizeBudget = 64;
inline constexpr std::size_t kNodeSizeExpected = 64;

#if INTPTR_MAX == INT64_MAX
static_assert(sizeof(Node) == kNodeSizeExpected,
              "a padded Node is a regression even inside the budget; if this fires, a member grew "
              "or picked up padding - compare kNodeSizeExpected against the member list");
#endif

bool dispatch_event(Node& root, Event& event);
bool dispatch_event_to(Node& target, Event& event);

TESSERA_CACHE_LINE_GROUP(Node);

} // namespace tessera::ui

// The inline halves of the role bases need the complete `Node`, so they follow it.
#include "tessera/ui/scene/node_geometry_api_inl.hpp"
#include "tessera/ui/scene/node_interaction_api_inl.hpp"
#include "tessera/ui/scene/node_metadata_api_inl.hpp"
#include "tessera/ui/scene/node_scroll_api_inl.hpp"
