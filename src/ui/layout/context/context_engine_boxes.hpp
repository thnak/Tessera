// SPDX-License-Identifier: MIT
//
// Box emission for `ContextEngine` (ADR-143 slice 7): the pre-order walk from the retained
// `LayoutTree` to the caller's `LayoutResult`, the incremental patch that rewrites only the boxes
// a pass touched (section 13.1), plus the incremental diff that lists the boxes a consumer must
// rewrite. Internal to `src/ui/layout/context`.

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::ui::text {
class TextMeasureCache;
}

namespace tessera::ui::layout::ctx {

struct LayoutNode;

// The text-fit fact of `node`'s box (issue #490): measured through `cache` at the box's inner
// size. The box walk caches it on the node until the node is laid out again.
[[nodiscard]] TextFit measure_text_fit(const LayoutNode& node, const LayoutInput& input,
                                       const rhi::Rect& bounds, text::TextMeasureCache& cache);

// Patches a previous result's boxes (ADR-143 section 13): every node the pass laid out (the
// `box_dirty` bit) has its box rewritten in place, a clean subtree whose absolute bounds did not
// move is left exactly as the previous pass emitted it. `boxes` is a copy of that previous result
// and `subtree` its box-count list; `changed` receives the ascending indexes that changed. Returns
// false when the previous result cannot be patched (an index no longer names this node, a laid-out
// table whose emission order and caption-shrunk box the full walk owns, or a box count that no
// longer adds up): the caller then rebuilds.
[[nodiscard]] bool patch_boxes(LayoutNode& root, const LayoutInput& input, float parent_x,
                               float parent_y, text::TextMeasureCache& cache,
                               std::vector<LayoutBox>& boxes,
                               const std::vector<std::uint32_t>& subtree,
                               std::vector<std::uint32_t>& changed);

// Emits `node`'s box and its descendants' in the order a consumer applies them (CSS `order` within
// each parent, ties keeping source order), recording each box's subtree box count (`subtree[i]`,
// box `i` included) parallel to `out`. The caller pre-clears both lists, so a steady frame reuses
// their storage. A table follows `table-layout.md` section 5: its captions, groups, rows, cells and
// structural columns in the old engine's order, and the table node's box shrunk by its captions.
void collect_boxes(LayoutNode& node, const LayoutInput& input, float parent_x, float parent_y,
                   text::TextMeasureCache& cache, bool recompute_fits, std::vector<LayoutBox>& out,
                   std::vector<std::uint32_t>& subtree);

// Fills `changed` with the ascending indexes of `fresh` that differ from `old_boxes`: by position
// when the list kept its order, by id across a structural change (a node inserted, removed or
// reordered), so a surviving box whose values did not move is not listed. `order` is scratch.
void diff_boxes(const std::vector<LayoutBox>& old_boxes, const std::vector<LayoutBox>& fresh,
                std::vector<std::uint32_t>& changed,
                std::vector<std::pair<std::uint64_t, std::uint32_t>>& order);

} // namespace tessera::ui::layout::ctx
