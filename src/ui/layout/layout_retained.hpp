// SPDX-License-Identifier: MIT
//
// The retained Yoga tree (issue #735, slice D). `LayoutEngine::layout` used to build a `YGNode` per
// `LayoutInput`, apply ~40 computed-style lookups per node, lay out, and free the whole tree - 66%
// of a size-change frame. This keeps the tree across frames instead: one `YGNode` per node id, and
// only a node whose layout digest changed has its style rebuilt.
//
// Why a changed node's style is rebuilt from a pristine style rather than patched in place:
// `apply_style` writes only the longhands the computed style *has*, so a style edit that removes
// `width` would leave the old Yoga width behind. A pristine `Style` plus one `apply_style` is
// exactly what the from-scratch path produces, so the retained tree cannot drift from it. Only
// changed nodes pay that cost.
//
// The whole tree is rebuilt when the viewport changes, because `apply_style` bakes `vw`/`vh`/`rem`
// into points and the page adjustments depend on the viewport height.

#pragma once

#include "layout_style.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include <yoga/Yoga.h>

namespace tessera::ui::text {
class TextMeasureCache;
}

namespace tessera::ui::layout::detail {

struct RetainedTreeState;

// What a node's Yoga style implies about how it is measured. A change here, in the style digest or
// in the parent's `display: block` is the complete set of reasons to rebuild a node's style.
enum class RetainedMeasure : std::uint8_t {
    None,
    Text,
    Grid,
};

// One retained node: the Yoga node plus everything its callbacks and the box walk read. The
// `LayoutInput` a callback used to point at is per-frame and dies with the call, so the tree owns
// its own copies of exactly the fields a callback reads. That ownership - not a lifetime
// assumption - is what makes the retained tree safe: the Yoga node's context is the `RetainedNode`
// itself, which lives exactly as long as the Yoga node does.
// One retained node is a 64-byte core plus one auxiliary block of cache-line groups. The core is
// what the tree walks touch to move between nodes (the Yoga node, the id, the links and the box
// range); everything else is grouped by who reads it, one group per 64-byte line, in `RetainedAux`:
//   walk    the per-pass bookkeeping and the style-derived facts the frame path reads
//   box     the box the last walk read off Yoga and the text-fit fact measured against it
//   text    the text a measure callback reads and the padding the text-fit fact reads
//   style   the resolved text style
//   lists   the reconcile scratch and the grid subtree's retained input
// Splitting them is what keeps a steady frame's walk from dragging the text style and the reconcile
// scratch through the cache; the cost is one allocation per node for the block.

// The per-pass bookkeeping and the facts read off a node's style.
struct alignas(64) RetainedWalk {
    RetainedTreeState* owner = nullptr;
    // The layout digest of the style this node's Yoga style was built from. `style::layout_digest`
    // covers exactly the longhands `apply_style`, the `order` permutation and `text_style_from`
    // read, so an equal digest means a rebuild would write the same Yoga style *and* the same
    // derived facts. Zero means "never built" (the digest maps zero to one).
    std::uint64_t style_digest = 0;
    // The bulk reconcile that last saw this node among its parent's current children.
    std::uint64_t bulk_mark = 0;
    // The layout pass that last reached this node; anything older has left the input tree.
    std::uint64_t visited = 0;
    // `LayoutInput::subtree_signature` of the input this node's subtree was last synced from (zero:
    // unsigned or never synced). An input that arrives with the same signature, the same
    // `parent_fill` and an unchanged viewport is the subtree already in the tree, so the pass does
    // not walk it.
    std::uint64_t subtree_signature = 0;
    // Position in the parent's `desired` list, written by `reconcile_children`. A child is in
    // `desired` exactly when `desired[desired_slot] == child`, an integer test that replaces a
    // scan of the whole list (a stale value is harmless: the pointer compare decides).
    std::uint32_t desired_slot = UINT32_MAX;
    // CSS `order`, read once per style application instead of once per child per frame.
    int order = 0;
    // The applied Yoga style read the viewport size (a `vw`/`vh`/`vmin`/`vmax` length), so a
    // viewport resize must apply it again.
    bool viewport_dependent = false;
    // How the parent sizes this node's inline axis, which decides `apply_parent_fill_style`.
    ParentFill parent_fill = ParentFill::None;
    // How this node is measured. A change is the only reason to touch the measure function, which
    // Yoga forbids on a node with children.
    RetainedMeasure measure = RetainedMeasure::None;
    bool grid = false;
    bool display_none = false;
    // How this node sizes its own children (the next level's `parent_fill`).
    ParentFill child_fill = ParentFill::None;
    bool rtl = false;
    bool sizes_to_content = false;
    bool text_wrap = false;
    // This node's child list gained or lost a child since the last box walk, and the same for this
    // node or anything below it. Set by `reconcile_children` on the node and every ancestor, so the
    // box walk reaches each parent whose box range has to be spliced; cleared by the walk.
    mutable bool shape_changed = false;
    mutable bool shape_below = false;
};

// The box the last walk read off Yoga, relative to the parent: position, size and the padding +
// border insets. Yoga raises `hasNewLayout` on a node at the end of every layout visit - cached or
// not - and a node it did not visit keeps its layout, so a cleared flag means these values are
// still exactly what the getters would return. The text-fit fact of the last walk and what it was
// measured against sit beside it: the fact is a function of this node's text, text style, padding
// and box size plus the cache's contents, so it stays valid until one of those moves
// (`fit_generation` is the cache's `generation()`). Mutable because the box walk reads the tree as
// const.
struct alignas(64) RetainedBox {
    mutable bool box_valid = false;
    mutable float box_left = 0.0f;
    mutable float box_top = 0.0f;
    mutable float box_width = 0.0f;
    mutable float box_height = 0.0f;
    mutable LayoutInsets box_insets;
    mutable bool fit_valid = false;
    mutable TextFit fit_result = TextFit::Unknown;
    mutable float fit_width = 0.0f;
    mutable float fit_height = 0.0f;
    mutable std::uint64_t fit_generation = 0;
};

// Owned callback storage: the text and the padding the text-fit fact reads.
struct alignas(64) RetainedText {
    std::string text;
    float pad_left = 0.0f;
    float pad_top = 0.0f;
    float pad_right = 0.0f;
    float pad_bottom = 0.0f;
};

// The resolved text style, a value, so no style entry has to outlive the frame.
struct alignas(64) RetainedStyle {
    text::TextStyle text_style;
};

struct RetainedNode;

// Reconcile scratch and the grid subtree's input. `desired` is this pass's target list, kept per
// node so a nested container cannot clobber its parent's and a steady frame allocates nothing.
// `source` is the node each input child synced to last pass, in input order, so the i-th input
// child is checked against `source[i]` by id before the id-keyed map is asked. A grid container is
// a Yoga leaf whose measure callback runs `GridEngine` over the whole subtree, so the tree owns
// that subtree's input and refreshes it only when its signature changes.
struct alignas(64) RetainedLists {
    std::vector<RetainedNode*> desired;
    std::vector<RetainedNode*> source;
    std::unique_ptr<LayoutInput> grid_input;
    std::uint64_t grid_signature = 0;
};

struct RetainedAux {
    RetainedWalk walk;
    RetainedBox box;
    RetainedText text;
    RetainedStyle style;
    RetainedLists lists;
};

// One retained node: the Yoga node plus everything its callbacks and the box walk read. The
// `LayoutInput` a callback used to point at is per-frame and dies with the call, so the tree owns
// its own copies of exactly the fields a callback reads. That ownership - not a lifetime
// assumption - is what makes the retained tree safe: the Yoga node's context is the
// `RetainedNode` itself, which lives exactly as long as the Yoga node does.
struct RetainedNode {
    YGNodeRef node = nullptr;
    std::uint64_t id = 0;
    // Children in layout (CSS `order`) order, mirroring the Yoga child order exactly.
    std::vector<RetainedNode*> children;
    // The retained parent (null for the root), kept by `reconcile_children`: a node never changes
    // parent in place (that restarts the pass), so it is stable for the node's life.
    RetainedNode* parent = nullptr;
    // Where this node's box sits in the result, as an offset from its parent's box (from zero for
    // the root), and how many boxes its subtree owns (a grid container owns its items'). Relative,
    // so splicing boxes in or out before a subtree moves that subtree's root only. `kNoBox` marks a
    // node no box walk has reached yet (a node created since).
    static constexpr std::uint32_t kNoBox = UINT32_MAX;
    mutable std::uint32_t first_box = kNoBox;
    mutable std::uint32_t box_count = 0;
    // Lives in the same pool slot as the node (`RetainedNodePool`), so a node costs no allocation
    // of its own: the pool hands out slots from chunks and a dropped node's slot is reused with its
    // vectors' capacity, which a filter that hides and shows rows every frame depends on.
    RetainedAux* aux = nullptr;
};

// Pointer-stable storage for retained nodes and their aux blocks (the Yoga node context is the
// `RetainedNode` address, so a node must never move). A node and its aux block are one allocation
// (before, two), and a dropped node's slot goes on a free list with the capacity of its vectors, so
// a filter that hides and shows rows every frame builds its nodes without touching the allocator.
// The free list is bounded - a floor, or a quarter of the live count when that is more - and
// `trim` gives the surplus back, so a scene that shrank (rows parked or filtered out) does not keep
// its peak node count resident.
class RetainedNodePool {
public:
    RetainedNodePool();
    ~RetainedNodePool();
    RetainedNodePool(const RetainedNodePool&) = delete;
    RetainedNodePool& operator=(const RetainedNodePool&) = delete;

    // A default node whose `aux` is set.
    [[nodiscard]] RetainedNode* acquire();
    // Resets `node` and keeps its slot for the next `acquire`, or frees it when enough are kept.
    void release(RetainedNode* node);
    // Frees free slots beyond what the live nodes justify. Called once per layout pass.
    void trim();

private:
    struct Slot;
    // Free slots kept without question (a filter that hides and shows rows each frame reuses
    // them); above that, a quarter of the live count.
    static constexpr std::size_t kRetainFreeSlots = 2048;
    [[nodiscard]] std::size_t keep() const {
        return live_ / 4 > kRetainFreeSlots ? live_ / 4 : kRetainFreeSlots;
    }
    std::vector<RetainedNode*> free_;
    std::size_t live_ = 0;
};

static_assert(sizeof(RetainedNode) <= 64, "the retained node core fits one cache line");

// What `apply_node_style` derived for one style within one pass: the Yoga style it built (held by a
// node that is never laid out) and the facts read off the computed style. Both are a function of
// the style's content and the parent fill alone, so a sibling that shares the style's storage
// copies them instead of parsing the same ~40 longhands again - the cold frame of a 12 000-node
// scene, and every frame of a live resize, applied one style per node before.
struct YogaNodeFree {
    void operator()(YGNodeRef node) const {
        YGNodeFree(node);
    }
};

struct AppliedStyle {
    std::unique_ptr<std::remove_pointer_t<YGNodeRef>, YogaNodeFree> style_node;
    std::uint64_t digest = 0;
    bool viewport_dependent = false;
    bool grid = false;
    bool display_none = false;
    detail::ParentFill child_fill = detail::ParentFill::None;
    bool rtl = false;
    bool sizes_to_content = false;
    int order = 0;
    text::TextStyle text_style;
    float pad_left = 0.0f;
    float pad_top = 0.0f;
    float pad_right = 0.0f;
    float pad_bottom = 0.0f;
};

struct AppliedStyleKey {
    const void* storage = nullptr;
    ParentFill parent_fill = ParentFill::None;
    [[nodiscard]] bool operator==(const AppliedStyleKey& other) const noexcept = default;
};

struct AppliedStyleKeyHash {
    [[nodiscard]] std::size_t operator()(const AppliedStyleKey& key) const noexcept {
        const std::uint64_t mixed =
            (reinterpret_cast<std::uintptr_t>(key.storage) >> 4) * 0x9E3779B97F4A7C15ULL;
        return static_cast<std::size_t>(mixed ^
                                        (static_cast<std::uint64_t>(key.parent_fill) << 61));
    }
};

struct RetainedTreeState {
    RetainedNodePool pool;
    std::unordered_map<std::uint64_t, RetainedNode*> nodes;
    // Styles applied in the current pass, by the identity of the computed style's shared storage:
    // valid for one pass (the input tree, and so every storage, is alive and unchanged for it) and
    // bounded so a scene of all-distinct styles does not keep a Yoga node per node.
    static constexpr std::size_t kMaxAppliedStyles = 512;
    std::unordered_map<AppliedStyleKey, AppliedStyle, AppliedStyleKeyHash> applied;
    std::size_t style_template_hits = 0;
    // A node with the default style, used to reset a rebuilt node's Yoga style. Never inserted.
    YGNodeRef pristine = nullptr;
    RetainedNode* root = nullptr;
    LayoutViewport viewport;
    text::TextMeasureCache* cache = nullptr;
    // Scratch reused across the pass so a steady frame allocates nothing.
    std::uint64_t pass = 0;
    // Reused by `reconcile_children`: the children that leave, the nodes that join, and the Yoga
    // child list handed over in one step when a container changed in many places.
    std::vector<RetainedNode*> dropped_scratch;
    std::vector<YGNodeRef> yoga_dropped;
    std::vector<YGNodeRef> yoga_added;
    std::vector<YGNodeRef> yoga_children;
    std::uint64_t bulk_epoch = 0;
    bool primed = false;
    // The pass cannot be completed incrementally: two input nodes shared an id, or a node moved to
    // a different parent. The caller discards the tree and runs one from-scratch pass rather than
    // producing boxes for the wrong node.
    bool restart = false;
    std::size_t style_applications = 0;
    std::size_t rebuilds = 0;
    // Subtrees a pass skipped because their signature matched the retained one.
    std::size_t skipped_subtrees = 0;
    // Containers whose child list was replaced in one step (`reconcile_in_bulk`).
    std::size_t bulk_reconciles = 0;
    // False on a pass whose viewport changed: every style is re-applied then, so nothing is
    // skipped.
    bool may_skip = false;
    // Bumped when the box list cannot be patched in place: the tree was discarded, the order of
    // surviving children changed, or a node's measuring changed. Inserting or removing nodes does
    // not bump it: the box walk splices those ranges (`update_retained_boxes`).
    std::uint64_t structure_epoch = 1;
    // Boxes of a subtree the box walk collected on the side before splicing them into the result.
    mutable LayoutResult fragment;
    // The range a parent holding a structural change rebuilds before splicing it over the result.
    mutable LayoutResult fragment_range;
    // What the last walk built its result from, and the token it stamped on that result.
    std::uint64_t collected_epoch = 0;
    std::uint64_t collected_generation = 0;
    std::uint64_t collected_token = 0;
    std::uint64_t next_token = 1;
    // The first pass at which a compaction of the Yoga nodes may run again, and how many nodes the
    // compactions moved (see `compact_yoga_nodes`).
    std::uint64_t next_compaction = 0;
    std::size_t compacted_nodes = 0;
};

class RetainedTree {
public:
    RetainedTree();
    ~RetainedTree();

    RetainedTree(RetainedTree&&) noexcept;
    RetainedTree& operator=(RetainedTree&&) noexcept;
    RetainedTree(const RetainedTree&) = delete;
    RetainedTree& operator=(const RetainedTree&) = delete;

    [[nodiscard]] LayoutResult layout(const LayoutInput& root, const LayoutViewport& viewport,
                                      text::TextMeasureCache& cache);
    // The same, into `result` (see LayoutEngine::layout_update): in place when `result` is the one
    // the previous call wrote and nothing it was built from has moved.
    void layout_into(LayoutResult& result, const LayoutInput& root, const LayoutViewport& viewport,
                     text::TextMeasureCache& cache);

    // Diagnostics for the differential test, not a frame-path cost.
    [[nodiscard]] std::size_t node_count() const;
    [[nodiscard]] std::size_t style_applications() const;
    // Style applications that copied a sibling's result instead of parsing the style again.
    [[nodiscard]] std::size_t style_template_hits() const;
    [[nodiscard]] std::size_t rebuilds() const;
    [[nodiscard]] std::size_t skipped_subtrees() const;
    // How many container child lists were replaced in one step rather than child by child.
    [[nodiscard]] std::size_t bulk_reconciles() const;
    // Yoga nodes re-created in a lower arena chunk by the compaction after a pass.
    [[nodiscard]] std::size_t compacted_nodes() const;

private:
    std::unique_ptr<RetainedTreeState> state_;
};

// Re-applies the style of a node whose layout digest changed and refreshes every fact the frame
// path reads off it (layout_retained_style.cpp).
void apply_node_style(RetainedTreeState& state, RetainedNode& retained, const LayoutInput& input,
                      ParentFill parent_fill);

// The text-fit fact of `retained` is stale. Its box may still be what Yoga computes, so the box
// walk is told to look again: raising hasNewLayout marks the node, and its owners, as touched.
void invalidate_fit(RetainedNode& retained);

// Appends the boxes of `retained` and its subtree, in the same order the from-scratch walk emits
// them (layout_retained_collect.cpp), and records where each node's boxes sit.
// `parent_index` is the index of the parent's box in `result` (zero for the root).
void collect_retained_boxes(const RetainedNode& retained, float parent_x, float parent_y,
                            const RetainedTreeState& state, LayoutResult& result,
                            std::size_t parent_index);

// Rewrites in `result` the boxes of the nodes Yoga touched since the last walk, appending their
// indexes to `result.changed`, and splices the boxes of inserted and removed nodes in and out of
// the list (inserted boxes are listed in `changed`; `subtree_boxes` is kept consistent). `index` is
// `retained`'s box in `result`. Returns false when the walk met something it cannot patch in place
// (a grid container that moved or was re-laid out, or children whose order changed); the caller
// then collects from scratch.
[[nodiscard]] bool update_retained_boxes(const RetainedNode& retained, float parent_x,
                                         float parent_y, const RetainedTreeState& state,
                                         LayoutResult& result, std::size_t index);

// The measure callbacks of a text node and of a grid container. Their context is the `RetainedNode`
// itself, so what a callback reads lives exactly as long as the Yoga node that points at it.
YGSize retained_measure_text(YGNodeConstRef node, float width, YGMeasureMode width_mode,
                             float height, YGMeasureMode height_mode);
YGSize retained_measure_grid(YGNodeConstRef node, float width, YGMeasureMode width_mode,
                             float height, YGMeasureMode height_mode);

// layout_retained_compact.cpp: when the Yoga node arena is mostly holes (a first layout built every
// row, then the rows were parked and their nodes freed), re-creates the nodes that sit above a
// lower chunk with room, so the higher chunks empty out and go back to the system. Cheap when it
// does not apply (one arena sample per pass).
void compact_yoga_nodes(RetainedTreeState& state, RetainedNode& root);

// layout_retained_reconcile.cpp: frees a subtree's Yoga nodes and retained nodes, and makes one
// container's Yoga child list match this pass's `desired` list.
void destroy_subtree(RetainedTreeState& state, RetainedNode* retained);
void reconcile_children(RetainedTreeState& state, RetainedNode& retained);

} // namespace tessera::ui::layout::detail
