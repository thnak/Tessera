// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/stable_vector.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/restyle_log.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/slot_table.hpp"
#include "tessera/ui/style/stylesheet/style_memo.hpp"
#include "tessera/ui/style/text/counters.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tessera::ui::style {

// How an attached sheet is isolated (ADR-141 section 2-3): a scoped sheet applies only inside its
// attachment root; a boundary sheet also stops global rules from reaching in and adds `:host` /
// `::slotted()` matching against that root.
enum class AttachmentKind : std::uint8_t {
    Scoped,
    Boundary,
};

// The depth budget of the style-tree walks (build, append, reconcile, refresh), the same cap the
// snapshot/a11y/harness walks apply (`kMaxSnapshotDepth`). A scene deeper than this is refused
// rather than recursed into without bound (issue #1487): the walks hold one C++ frame per level, so
// a scene deeper than the stack allows would overflow it. 512 is far past any real UI tree and well
// inside an 8 MB stack.
inline constexpr std::size_t kMaxStyleTreeDepth = 512;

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

    using ContainerRef = style::ContainerRef;

    explicit SceneStyleTree(const Node& root);

    // The tree-level container size source (ADR-041 slice 8b). When set, `@container` rules resolve
    // against the nearest ancestor query container's size; null (the default) leaves every
    // `@container` rule unapplied, which is what a host without the settle loop wants. The memo
    // stays in force either way: each entry carries the container chain it was computed under.
    void set_container_source(ContainerSizeFn size, void* context);

    // The logical viewport `font-size` resolves viewport units against; without one those sizes
    // stay as written. Box lengths do not need it: layout resolves them. Changing it recomputes
    // nothing by itself (see `mark_viewport_dependents`).
    void set_viewport(float width, float height) noexcept {
        viewport_width_ = width;
        viewport_height_ = height;
        has_viewport_ = true;
    }
    // Marks `Dirty::Style` on the topmost nodes under `root` whose computed `font-size` was read
    // from the viewport, so a resize restyles those subtrees and no other. Costs one flag test when
    // no node was.
    void mark_viewport_dependents(Node& root) const;

    // Returns the selector view for `node`, refreshing its pseudo-state from the scene node.
    // Returns nullptr when `node` is not part of the captured tree.
    [[nodiscard]] const StyleNode* view(const Node& node);

    // Attaches `sheet` to the subtree rooted at `root` (ADR-141 section 2): its rules behave as if
    // wrapped in `@scope (<root>)` and sort after the global sheet's, with the nearer attachment
    // winning a tie. The root's view is flagged for `:scope`. Only that subtree restyles; every
    // other node keeps its memoised style. `root` must outlive the attachment: the host detaches
    // before it destroys the node. Ignored for a node outside the captured tree. `restyle = false`
    // only records the attachment: the caller marks `Dirty::Style` on the root and the frame's
    // restyle round does the work, so the layout-unchanged gate sees the change (a restyle done
    // here would run before that round starts its record).
    void attach_sheet(const Node& root, std::shared_ptr<const CompiledStyleSheet> sheet,
                      bool restyle = true);
    // Attaches `sheet` with an explicit isolation kind: a `Boundary` attachment is an isolation
    // boundary (ADR-141 section 3) - global rules do not match its root or descendants except
    // inherited/custom/theme values, `:host` / `::slotted()` match inside the sheet, and outer
    // `::part()` still styles the boundary's parts. Restyles the subtree unless `restyle` is false.
    void attach_sheet(const Node& root, std::shared_ptr<const CompiledStyleSheet> sheet,
                      AttachmentKind kind, bool restyle = true);
    // Marks `node` as app-provided content placed into its nearest boundary (ADR-141 section 3),
    // for `::slotted(<selector>)`. The mark drives matching only; the caller marks the node's
    // subtree dirty/restyles as needed. `node` must be unmarked (or removed) before it is
    // destroyed.
    void set_slotted(const Node& node, bool slotted = true, bool restyle = true);
    // Removes `sheet` from `root` (every sheet attached there when `sheet` is null) and restyles
    // that subtree.
    void detach_sheet(const Node& root, const CompiledStyleSheet* sheet = nullptr,
                      bool restyle = true);
    [[nodiscard]] std::size_t attached_sheet_count() const {
        return attachments_.size();
    }

    // Computes the style for `node` from `sheet`, cascading through its captured ancestors. Nodes
    // outside the captured tree resolve to the registry's initial style.
    [[nodiscard]] ComputedStyle compute(const CompiledStyleSheet& sheet, const Node& node,
                                        ContainerSizeFn container_size = nullptr,
                                        void* container_context = nullptr);
    // The element's starting style (CSS Transitions Level 2, issue #1313): the after-change style
    // computed with `@starting-style` rules applied in addition, inheriting from the parent's
    // after-change style. Inline declarations are included. Never memoised: only a node entering
    // the rendered tree asks for it.
    [[nodiscard]] ComputedStyle compute_starting(const CompiledStyleSheet& sheet, const Node& node,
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
    // `restyle_subtree` for the topmost of `marked`: the nodes a second round of the same frame
    // got `Dirty::Style` on (see style_mark_log.hpp), where the first round already restyled the
    // rest. A pointer the tree no longer holds is skipped without being read. Valid only while the
    // scene's shape is unchanged or reconciled.
    void restyle_marked(const std::vector<const Node*>& marked);
    // How many nodes had their style computed (not read from the memo) since the last call, for the
    // perf counters. Resets on read.
    [[nodiscard]] std::uint64_t take_resolved() noexcept {
        return std::exchange(resolved_, std::uint64_t{0});
    }

    // Forgets the restyled nodes recorded so far. Call it before a restyle round, so the answer
    // below describes that round only.
    void clear_restyled() {
        restyle_log_.clear();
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
        return restyle_log_.nodes();
    }
    [[nodiscard]] const std::vector<const Node*>& restyled_roots() const {
        return restyle_log_.roots();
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
        return slots_.dead_count() > 1024 && slots_.dead_count() > slots_.live_count();
    }

    // Resolves the `content` text of `node` (issue #1005): `content` is the value of the `::marker`
    // pseudo-element's `content` declaration, and every `counter()`/`counters()` function is
    // substituted from the scene's counters as resolved for this style generation. The counter
    // values are computed once per restyle (the tree walks its memoised styles in document order
    // and caches each node's in-scope snapshot), never per paint frame. Nullopt when `node` has no
    // snapshot (the sheet declares no counters) or the text is `normal`/unsupported.
    [[nodiscard]] std::optional<std::string> resolve_marker_content(const CompiledStyleSheet& sheet,
                                                                    const Node& node,
                                                                    std::string_view content);

private:
    struct Entry {
        // One selector view per slot. The scene node itself is not kept here: `SlotTable::node` has
        // it, so the entry is exactly the 64-byte view.
        StyleNode view;
    };

    void build(const Node& node, StyleNode* parent);
    void build_node(const Node& node, StyleNode* parent, std::size_t parent_slot,
                    std::size_t depth);
    // Appends one slot for `node` and fills its view; the caller links it to its parent's children.
    std::size_t add_slot(const Node& node, StyleNode* parent, std::size_t parent_slot);
    // Appends slots for `node` and everything under it, linked to `parent`.
    std::size_t append_subtree(const Node& node, StyleNode* parent, std::size_t parent_slot,
                               std::size_t depth);
    bool reconcile_below(const Node& node, std::size_t depth);
    bool reconcile_parent(const Node& node);
    // Retires `slot` and every slot under it. Reads only the slot tables, never the nodes: a
    // retired node may already be freed.
    void retire_subtree(std::size_t slot);
    void drop_style(std::size_t slot);
    void fill_view(Entry& entry, const Node& node, StyleNode* parent);
    void refresh(const Node& node, StyleNode* parent, std::size_t depth);
    // Re-reads one node's view and drops its memo; returns its entry (null when not captured).
    Entry* refresh_one(const Node& node, StyleNode* parent);
    [[nodiscard]] StyleNode* mutable_view(const Node& node);
    // Appends `node` to `chain` when its computed style makes it a query container.
    static void append_container(std::vector<ContainerRef>& chain, const Node& node,
                                 const ComputedStyle& computed);

    // Rebuilds the per-node counter snapshots after a style/structural change.
    void build_counter_cache(const CompiledStyleSheet& sheet);
    void build_counter_node(const CompiledStyleSheet& sheet, std::size_t slot, std::size_t depth,
                            CounterScope& scope);
    // Drops the cache when any input it was derived from may have changed.
    void invalidate_counters() {
        counters_valid_ = false;
        counter_snapshots_.clear();
    }

    struct Attachment {
        const Node* root = nullptr;
        std::shared_ptr<const CompiledStyleSheet> sheet;
        AttachmentKind kind = AttachmentKind::Scoped;
    };
    // The sheets attached to subtrees, in attach order. Empty for almost every tree, which keeps
    // the global path a single branch.
    std::vector<Attachment> attachments_;
    // Nodes marked as slotted into a boundary (see `set_slotted`). Pruned when a slot retires.
    std::unordered_set<const Node*> slotted_;
    [[nodiscard]] bool is_attachment_root(const Node& node) const;
    [[nodiscard]] bool is_boundary_root_node(const Node& node) const;
    // The attached sheets that apply to `node`, outermost root first; empty when none. Each entry
    // carries whether the sheet is outside the node's nearest boundary and the boundary host view
    // for `:host` / `::slotted()`.
    [[nodiscard]] std::vector<AttachedSheet> attached_for(const Node& node) const;

    bool memo_active_ = false;
    // Computed styles (inline declarations included) and container chains, one slot per `entries_`
    // element (issue #735, slice G).
    StyleMemo memo_;
    // What this restyle round touched (see `clear_restyled`).
    RestyleLog restyle_log_;
    // Chunks of 128 rather than a deque's 512 bytes: the captured entry is ~200 bytes, so a deque
    // allocated once per two nodes.
    StableVector<Entry, 128> entries_;
    // The structure of the captured subtree; every per-slot array above is indexed by its numbers.
    SlotTable slots_;
    static constexpr std::size_t kNoSlot = SlotTable::kNone;
    const ComputedStyle& resolve_slot(const CompiledStyleSheet& sheet, std::size_t slot);
    // Resolves what the cascade could not of `computed`'s `font-size` (viewport, container and math
    // units), against this tree's viewport and `containers`. True when the viewport was read.
    bool finish_font_size(ComputedStyle& computed, const ComputedStyle* parent,
                          const ContainerSizeSource* containers, const StyleNode& view) const;
    float viewport_width_ = 0.0f;
    float viewport_height_ = 0.0f;
    bool has_viewport_ = false;
    // Per slot: the memoised `font-size` came from the viewport. Empty until one does.
    std::vector<bool> viewport_font_;
    std::uint64_t structure_epoch_ = 0;
    std::uint64_t resolved_ = 0;
    // Scratch for `restyle_marked`; they keep their capacity between rounds.
    std::vector<const Node*> marked_scratch_;
    // Scratch of `reconcile_parent`: the parent's captured children before and after.
    std::vector<std::uint32_t> reconcile_before_;
    std::vector<std::uint32_t> reconcile_after_;
    std::vector<const Node*> marked_roots_;
    ContainerSizeFn container_size_ = nullptr;
    void* container_context_ = nullptr;
    // Counter snapshots (issue #1005): slot -> in-scope counter values at that node, computed once
    // per style generation from the memoised styles.
    bool counters_valid_ = false;
    std::unordered_map<std::size_t, std::vector<CounterInstance>> counter_snapshots_;
};

} // namespace tessera::ui::style
