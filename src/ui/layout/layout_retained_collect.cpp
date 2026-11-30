// SPDX-License-Identifier: MIT
//
// The box walk over the retained tree. Mirrors `collect_boxes` in layout_cold.cpp box for box, but
// reads the facts the retained tree owns instead of a `LayoutInput`: the id, the text, its resolved
// `text::TextStyle`, the padding the text-fit fact uses, and a grid container's owned subtree
// input. The child order is already the layout order, so no `order` permutation runs here.

#include "layout_measure.hpp"
#include "layout_retained.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cstddef>

#include <yoga/Yoga.h>

namespace tessera::ui::layout::detail {
namespace {

void collect_grid_items(const RetainedNode& retained, float x, float y,
                        const RetainedTreeState& state, LayoutResult& result,
                        std::size_t box_index) {
    YGNodeRef node = retained.node;
    const auto inset = [node](YGEdge edge) {
        return YGNodeLayoutGetPadding(node, edge) + YGNodeLayoutGetBorder(node, edge);
    };
    const float left = inset(YGEdgeLeft);
    const float top = inset(YGEdgeTop);
    if (retained.grid_input == nullptr) {
        return;
    }
    GridContentBox content;
    content.width = std::max(0.0f, YGNodeLayoutGetWidth(node) - left - inset(YGEdgeRight));
    content.height = std::max(0.0f, YGNodeLayoutGetHeight(node) - top - inset(YGEdgeBottom));
    content.width_definite = true;
    content.height_definite = true;
    float out_width = 0.0f;
    float out_height = 0.0f;
    TableCaptions captions;
    run_grid(*retained.grid_input, state.viewport, content, *state.cache, x + left, y + top,
             &result.boxes, out_width, out_height, &captions);
    shrink_to_table_box(result.boxes[box_index], captions);
}

} // namespace

namespace {

// Reads the box Yoga computed for `retained` into the node's cached copy when Yoga says it may have
// changed, and clears the flag (the documented protocol).
void refresh_box(const RetainedNode& retained) {
    YGNodeRef node = retained.node;
    if (retained.box_valid && !YGNodeGetHasNewLayout(node)) {
        return;
    }
    const auto inset = [node](YGEdge edge) {
        return YGNodeLayoutGetPadding(node, edge) + YGNodeLayoutGetBorder(node, edge);
    };
    retained.box_left = YGNodeLayoutGetLeft(node);
    retained.box_top = YGNodeLayoutGetTop(node);
    retained.box_width = YGNodeLayoutGetWidth(node);
    retained.box_height = YGNodeLayoutGetHeight(node);
    retained.box_insets =
        LayoutInsets{inset(YGEdgeLeft), inset(YGEdgeTop), inset(YGEdgeRight), inset(YGEdgeBottom)};
    retained.box_valid = true;
    YGNodeSetHasNewLayout(node, false);
}

// The box of `retained` at absolute (x, y), with its text-fit fact (memoised on the node).
LayoutBox make_box(const RetainedNode& retained, float x, float y, const RetainedTreeState& state) {
    LayoutBox box{retained.id, rhi::Rect{x, y, retained.box_width, retained.box_height},
                  retained.box_insets};
    const std::uint64_t generation = state.cache->generation();
    if (retained.fit_valid && retained.fit_generation == generation &&
        retained.fit_width == box.bounds.width && retained.fit_height == box.bounds.height) {
        box.text_fit = retained.fit_result;
        return box;
    }
    TextFitInputs inputs;
    inputs.text = retained.text;
    inputs.style = &retained.text_style;
    inputs.text_wrap = retained.text_wrap;
    inputs.display_none = retained.display_none;
    inputs.pad_left = retained.pad_left;
    inputs.pad_top = retained.pad_top;
    inputs.pad_right = retained.pad_right;
    inputs.pad_bottom = retained.pad_bottom;
    box.text_fit = measure_text_fit(inputs, box.bounds, *state.cache);
    retained.fit_valid = true;
    retained.fit_result = box.text_fit;
    retained.fit_width = box.bounds.width;
    retained.fit_height = box.bounds.height;
    retained.fit_generation = generation;
    return box;
}

bool same_box(const LayoutBox& a, const LayoutBox& b) {
    return a.id == b.id && a.bounds.x == b.bounds.x && a.bounds.y == b.bounds.y &&
           a.bounds.width == b.bounds.width && a.bounds.height == b.bounds.height &&
           a.content_insets == b.content_insets && a.text_fit == b.text_fit;
}

} // namespace

void collect_retained_boxes(const RetainedNode& retained, float parent_x, float parent_y,
                            const RetainedTreeState& state, LayoutResult& result) {
    refresh_box(retained);
    const float x = parent_x + retained.box_left;
    const float y = parent_y + retained.box_top;
    const LayoutBox box = make_box(retained, x, y, state);
    // Grid items are appended by the grid engine without a count of their own: one box each.
    result.subtree_boxes.resize(result.boxes.size(), 1);
    const std::size_t box_index = result.boxes.size();
    result.boxes.push_back(box);
    result.subtree_boxes.push_back(1);
    retained.first_box = static_cast<std::uint32_t>(box_index);

    if (retained.grid) {
        collect_grid_items(retained, x, y, state, result, box_index);
    } else {
        // `children` is already in layout order, so the Yoga child index and the retained child
        // index agree without a permutation.
        for (const RetainedNode* child : retained.children) {
            collect_retained_boxes(*child, x, y, state, result);
        }
    }
    result.subtree_boxes.resize(result.boxes.size(), 1);
    retained.box_count = static_cast<std::uint32_t>(result.boxes.size() - box_index);
    result.subtree_boxes[box_index] = retained.box_count;
    YGNodeClearDescendantTouched(retained.node);
}

bool update_retained_boxes(const RetainedNode& retained, float parent_x, float parent_y,
                           const RetainedTreeState& state, LayoutResult& result) {
    YGNodeRef node = retained.node;
    const bool own = !retained.box_valid || YGNodeGetHasNewLayout(node);
    const bool below = YGNodeGetDescendantTouched(node);
    refresh_box(retained);
    const float x = parent_x + retained.box_left;
    const float y = parent_y + retained.box_top;
    const std::size_t index = retained.first_box;
    if (index >= result.boxes.size() || result.boxes[index].id != retained.id) {
        return false;
    }
    LayoutBox& slot = result.boxes[index];
    const bool moved = slot.bounds.x != x || slot.bounds.y != y;
    const LayoutBox fresh = make_box(retained, x, y, state);
    if (!same_box(slot, fresh)) {
        slot = fresh;
        result.changed.push_back(static_cast<std::uint32_t>(index));
    }
    if (retained.grid) {
        // A grid container's items come from the grid engine over its whole subtree; patching them
        // in place would mean re-running it, so a grid that moved or was laid out again is a full
        // walk. One Yoga left alone has its items exactly as they were.
        return !own && !below && !moved;
    }
    if (!below && !moved) {
        return true; // nothing below was laid out and nothing below moved
    }
    for (const RetainedNode* child : retained.children) {
        if (!update_retained_boxes(*child, x, y, state, result)) {
            return false;
        }
    }
    YGNodeClearDescendantTouched(node);
    return true;
}

} // namespace tessera::ui::layout::detail
