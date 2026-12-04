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
#include <cmath>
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
    // A node under a `display: none` ancestor that was created after that ancestor last laid out
    // has no layout yet, and Yoga reports it as NaN where a from-scratch tree zeroes it: read it as
    // zero, so both paths hand the scene the same box.
    const auto defined = [](float value) { return std::isnan(value) ? 0.0f : value; };
    retained.box_left = defined(YGNodeLayoutGetLeft(node));
    retained.box_top = defined(YGNodeLayoutGetTop(node));
    retained.box_width = defined(YGNodeLayoutGetWidth(node));
    retained.box_height = defined(YGNodeLayoutGetHeight(node));
    retained.box_insets = LayoutInsets{defined(inset(YGEdgeLeft)), defined(inset(YGEdgeTop)),
                                       defined(inset(YGEdgeRight)), defined(inset(YGEdgeBottom))};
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
                            const RetainedTreeState& state, LayoutResult& result,
                            std::size_t parent_index) {
    refresh_box(retained);
    const float x = parent_x + retained.box_left;
    const float y = parent_y + retained.box_top;
    const LayoutBox box = make_box(retained, x, y, state);
    // Grid items are appended by the grid engine without a count of their own: one box each.
    result.subtree_boxes.resize(result.boxes.size(), 1);
    const std::size_t box_index = result.boxes.size();
    result.boxes.push_back(box);
    result.subtree_boxes.push_back(1);
    retained.first_box = static_cast<std::uint32_t>(box_index - parent_index);

    if (retained.grid) {
        collect_grid_items(retained, x, y, state, result, box_index);
    } else {
        // `children` is already in layout order, so the Yoga child index and the retained child
        // index agree without a permutation.
        for (const RetainedNode* child : retained.children) {
            collect_retained_boxes(*child, x, y, state, result, box_index);
        }
    }
    result.subtree_boxes.resize(result.boxes.size(), 1);
    retained.box_count = static_cast<std::uint32_t>(result.boxes.size() - box_index);
    result.subtree_boxes[box_index] = retained.box_count;
    retained.shape_changed = false;
    retained.shape_below = false;
    YGNodeClearDescendantTouched(retained.node);
}

namespace {

// Removes boxes [from, to) from `result`, keeping `subtree_boxes` parallel.
void erase_boxes(LayoutResult& result, std::size_t from, std::size_t to) {
    result.boxes.erase(result.boxes.begin() + static_cast<std::ptrdiff_t>(from),
                       result.boxes.begin() + static_cast<std::ptrdiff_t>(to));
    result.subtree_boxes.erase(result.subtree_boxes.begin() + static_cast<std::ptrdiff_t>(from),
                               result.subtree_boxes.begin() + static_cast<std::ptrdiff_t>(to));
}

// Collects `child`'s subtree on the side and inserts its boxes at `at`, listing each in
// `result.changed` (the consumer has never seen them). Offsets inside the subtree are relative, so
// they are valid wherever the fragment lands; only its root's offset to the parent is set here.
// Returns how many boxes were inserted.
std::size_t insert_new_subtree(const RetainedNode& child, float x, float y,
                               std::size_t parent_index, std::size_t at,
                               const RetainedTreeState& state, LayoutResult& result) {
    LayoutResult& fragment = state.fragment;
    fragment.boxes.clear();
    fragment.subtree_boxes.clear();
    collect_retained_boxes(child, x, y, state, fragment, 0);
    const std::size_t count = fragment.boxes.size();
    result.boxes.insert(result.boxes.begin() + static_cast<std::ptrdiff_t>(at),
                        fragment.boxes.begin(), fragment.boxes.end());
    result.subtree_boxes.insert(result.subtree_boxes.begin() + static_cast<std::ptrdiff_t>(at),
                                fragment.subtree_boxes.begin(), fragment.subtree_boxes.end());
    for (std::size_t k = 0; k < count; ++k) {
        result.changed.push_back(static_cast<std::uint32_t>(at + k));
    }
    child.first_box = static_cast<std::uint32_t>(at - parent_index);
    return count;
}

// The children of `retained`, whose box is at `index`, against the boxes the last walk left. The
// surviving children keep their order (a reorder bumps the structure epoch and never gets here), so
// one cursor walks both: a child the walk has not seen is inserted at the cursor, and boxes sitting
// before the next surviving child belong to children that are gone and are erased.
bool update_children(const RetainedNode& retained, float x, float y, const RetainedTreeState& state,
                     LayoutResult& result, std::size_t index) {
    std::size_t pos = index + 1;
    std::ptrdiff_t shift = 0; // boxes inserted minus erased inside this node's range so far
    for (const RetainedNode* child : retained.children) {
        if (child->first_box == RetainedNode::kNoBox) {
            pos += insert_new_subtree(*child, x, y, index, pos, state, result);
            shift += static_cast<std::ptrdiff_t>(child->box_count);
            continue;
        }
        const std::ptrdiff_t current = static_cast<std::ptrdiff_t>(index) +
                                       static_cast<std::ptrdiff_t>(child->first_box) + shift;
        if (current < static_cast<std::ptrdiff_t>(pos)) {
            return false; // the order the boxes were built in is not this order
        }
        if (static_cast<std::size_t>(current) > pos) {
            erase_boxes(result, pos, static_cast<std::size_t>(current));
            shift -= current - static_cast<std::ptrdiff_t>(pos);
        }
        if (pos >= result.boxes.size() || result.boxes[pos].id != child->id) {
            return false;
        }
        const std::uint32_t before = child->box_count;
        child->first_box = static_cast<std::uint32_t>(pos - index);
        if (!update_retained_boxes(*child, x, y, state, result, pos)) {
            return false;
        }
        shift +=
            static_cast<std::ptrdiff_t>(child->box_count) - static_cast<std::ptrdiff_t>(before);
        pos += child->box_count;
    }
    // Boxes left after the last child belong to children that were removed from the end.
    const std::size_t old_end =
        static_cast<std::size_t>(static_cast<std::ptrdiff_t>(index + retained.box_count) + shift);
    if (pos < old_end) {
        erase_boxes(result, pos, old_end);
    }
    retained.box_count = static_cast<std::uint32_t>(pos - index);
    result.subtree_boxes[index] = retained.box_count;
    return true;
}

} // namespace

bool update_retained_boxes(const RetainedNode& retained, float parent_x, float parent_y,
                           const RetainedTreeState& state, LayoutResult& result,
                           std::size_t index) {
    YGNodeRef node = retained.node;
    const bool own = !retained.box_valid || YGNodeGetHasNewLayout(node);
    const bool below = YGNodeGetDescendantTouched(node);
    refresh_box(retained);
    const float x = parent_x + retained.box_left;
    const float y = parent_y + retained.box_top;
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
    if (!below && !moved && !retained.shape_below) {
        return true; // nothing below was laid out, moved or gained or lost a child
    }
    if (!update_children(retained, x, y, state, result, index)) {
        return false;
    }
    YGNodeClearDescendantTouched(node);
    retained.shape_changed = false;
    retained.shape_below = false;
    return true;
}

} // namespace tessera::ui::layout::detail
