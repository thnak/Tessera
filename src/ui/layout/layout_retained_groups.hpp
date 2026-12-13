// SPDX-License-Identifier: MIT
//
// The five cache-line groups of a retained layout node (docs/design/node-cache-line-groups.md).
// Each group is one named type of at most 64 bytes, aligned to a line, so a pass that reads one
// concern (the per-pass bookkeeping, the box, the text, the text style, the reconcile scratch)
// touches exactly that line and nothing the others own. `RetainedAux` is the five of them in a
// fixed order and nothing else; it sits right behind the 64-byte `RetainedNode` core in one pool
// slot (`RetainedNodePool`), so the core's line and a group's line are neighbours and no pointer
// or handle between them is needed: `RetainedNode::aux` is the only link, and it is the address of
// the slot's tail.

#pragma once

#include "layout_style.hpp"
#include "tessera/detail/cache_line.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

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
    // The flex factors a contents ancestor declared for this node (ParentFlex), filled in by
    // `apply_parent_flex_style`; compared on the next sync so an ancestor's change re-applies it.
    ParentFlex parent_flex;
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
    // CSS `order` and the position in the parent's `desired` list (written by
    // `reconcile_children`): a child is in `desired` exactly when
    // `desired[desired_slot] == child`, an integer test that replaces a scan of the whole list
    // (a stale value is harmless: the pointer compare decides). They live here, with the text the
    // measure callbacks read, because the walk group is full.
    std::uint32_t desired_slot = UINT32_MAX;
    int order = 0;
    std::string text;
    float pad_left = 0.0f;
    float pad_top = 0.0f;
    float pad_right = 0.0f;
    float pad_bottom = 0.0f;
    // The digest of the margins a contents ancestor declared for this node (ParentMargins),
    // compared on the next sync so an ancestor's margin change re-applies this node's style -
    // and so a skipped subtree is not reused under changed forwarded margins. A digest rather
    // than the six edges because this group had exactly these eight bytes left (the walk
    // group is full), at the same collision odds the style digest accepts. Zero: never applied.
    std::uint64_t parent_margins_digest = 0;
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

// The gate (include/tessera/detail/cache_line.hpp): every group is one line, aligned to it, so the
// auxiliary block is exactly five lines and a group never straddles a boundary.
TESSERA_CACHE_LINE_SLAB_GROUP(RetainedWalk);
TESSERA_CACHE_LINE_SLAB_GROUP(RetainedBox);
TESSERA_CACHE_LINE_SLAB_GROUP(RetainedText);
TESSERA_CACHE_LINE_SLAB_GROUP(RetainedStyle);
TESSERA_CACHE_LINE_SLAB_GROUP(RetainedLists);
static_assert(sizeof(RetainedAux) == 5 * ::tessera::detail::kCacheLine,
              "the auxiliary block is the five groups and nothing else");
// No `offsetof` pin: the block is not standard-layout (a group holds vectors and a unique_ptr), so
// clang rejects it (-Winvalid-offsetof) and the warning stays on. The size pin above is the same
// fact: members are laid out in declaration order, each is aligned to and exactly one line, and the
// total is five lines, so the offsets can only be 0, 1, 2, 3 and 4 lines.

} // namespace tessera::ui::layout::detail
