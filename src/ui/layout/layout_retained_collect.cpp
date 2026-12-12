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
#include <memory>
#include <optional>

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
    if (retained.aux->lists.grid_input == nullptr) {
        return;
    }
    GridContentBox content;
    content.width = std::max(0.0f, YGNodeLayoutGetWidth(node) - left - inset(YGEdgeRight));
    content.height = std::max(0.0f, YGNodeLayoutGetHeight(node) - top - inset(YGEdgeBottom));
    content.width_definite = true;
    content.height_definite = true;
    content.containing_width =
        table_containing_block_width(*retained.aux->lists.grid_input, node, state.viewport);
    float out_width = 0.0f;
    float out_height = 0.0f;
    TableCaptions captions;
    run_grid(*retained.aux->lists.grid_input, state.viewport, content, *state.cache, x + left,
             y + top, &result.boxes, out_width, out_height, &captions);
    shrink_to_table_box(result.boxes[box_index], captions);
}

} // namespace

namespace {

// Reads the box Yoga computed for `retained` into the node's cached copy when Yoga says it may have
// changed, and clears the flag (the documented protocol).
void refresh_box(const RetainedNode& retained) {
    YGNodeRef node = retained.node;
    if (retained.aux->box.box_valid && !YGNodeGetHasNewLayout(node)) {
        return;
    }
    const auto inset = [node](YGEdge edge) {
        return YGNodeLayoutGetPadding(node, edge) + YGNodeLayoutGetBorder(node, edge);
    };
    // A node under a `display: none` ancestor that was created after that ancestor last laid out
    // has no layout yet, and Yoga reports it as NaN where a from-scratch tree zeroes it: read it as
    // zero, so both paths hand the scene the same box.
    const auto defined = [](float value) { return std::isnan(value) ? 0.0f : value; };
    retained.aux->box.box_left = defined(YGNodeLayoutGetLeft(node));
    retained.aux->box.box_top = defined(YGNodeLayoutGetTop(node));
    retained.aux->box.box_width = defined(YGNodeLayoutGetWidth(node));
    retained.aux->box.box_height = defined(YGNodeLayoutGetHeight(node));
    retained.aux->box.box_insets =
        LayoutInsets{defined(inset(YGEdgeLeft)), defined(inset(YGEdgeTop)),
                     defined(inset(YGEdgeRight)), defined(inset(YGEdgeBottom))};
    retained.aux->box.box_valid = true;
    YGNodeSetHasNewLayout(node, false);
}

// The box of `retained` at absolute (x, y), with its text-fit fact (memoised on the node).
LayoutBox make_box(const RetainedNode& retained, float x, float y, const RetainedTreeState& state) {
    LayoutBox box{retained.id,
                  rhi::Rect{x, y, retained.aux->box.box_width, retained.aux->box.box_height},
                  retained.aux->box.box_insets};
    const std::uint64_t generation = state.cache->generation();
    if (retained.aux->box.fit_valid && retained.aux->box.fit_generation == generation &&
        retained.aux->box.fit_width == box.bounds.width &&
        retained.aux->box.fit_height == box.bounds.height) {
        box.text_fit = retained.aux->box.fit_result;
        return box;
    }
    TextFitInputs inputs;
    inputs.text = retained.aux->text.text;
    inputs.style = &retained.aux->style.text_style;
    inputs.text_wrap = retained.aux->walk.text_wrap;
    inputs.display_none = retained.aux->walk.display_none;
    inputs.pad_left = retained.aux->text.pad_left;
    inputs.pad_top = retained.aux->text.pad_top;
    inputs.pad_right = retained.aux->text.pad_right;
    inputs.pad_bottom = retained.aux->text.pad_bottom;
    box.text_fit = measure_text_fit(inputs, box.bounds, *state.cache);
    retained.aux->box.fit_valid = true;
    retained.aux->box.fit_result = box.text_fit;
    retained.aux->box.fit_width = box.bounds.width;
    retained.aux->box.fit_height = box.bounds.height;
    retained.aux->box.fit_generation = generation;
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
    const float x = parent_x + retained.aux->box.box_left;
    const float y = parent_y + retained.aux->box.box_top;
    const LayoutBox box = make_box(retained, x, y, state);
    // Grid items are appended by the grid engine without a count of their own: one box each.
    result.subtree_boxes.resize(result.boxes.size(), 1);
    const std::size_t box_index = result.boxes.size();
    result.boxes.push_back(box);
    result.subtree_boxes.push_back(1);
    retained.first_box = static_cast<std::uint32_t>(box_index - parent_index);

    if (retained.aux->walk.grid) {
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
    retained.aux->walk.shape_changed = false;
    retained.aux->walk.shape_below = false;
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

// Rebuilds the boxes of `retained`'s subtree into `out` (ADR-087 slice 0 finding). A parent whose
// children were added or removed cannot patch its range in place without moving the whole tail of
// the result once per gap, and a list that drops a thousand rows would move it a thousand times,
// once per row that shrinks as well. So a subtree that holds a structural change (`shape_below`) is
// rebuilt here, appending to `out` while nothing in `result` moves: the old boxes stay where they
// were, each surviving child is read at its old position, and the caller splices `out` over the old
// range once.
//
// `index` is the node's old position in `result`; `final_base` is where `out[0]` will land, so the
// indices pushed to `result.changed` are final. A child with no structural change below it is
// updated in place (its box count cannot change) and copied. Returns false when the walk cannot
// vouch for the order of the old boxes, which makes the caller fall back to a full walk.
bool rebuild_into(const RetainedNode& retained, float parent_x, float parent_y,
                  const RetainedTreeState& state, LayoutResult& result, std::size_t index,
                  LayoutResult& out, std::size_t final_base) {
    YGNodeRef node = retained.node;
    const bool own = !retained.aux->box.box_valid || YGNodeGetHasNewLayout(node);
    const bool below = YGNodeGetDescendantTouched(node);
    refresh_box(retained);
    const float x = parent_x + retained.aux->box.box_left;
    const float y = parent_y + retained.aux->box.box_top;
    if (index >= result.boxes.size() || result.boxes[index].id != retained.id) {
        return false;
    }
    const bool moved = result.boxes[index].bounds.x != x || result.boxes[index].bounds.y != y;
    if (retained.aux->walk.grid) {
        // A grid's items come from the grid engine over its whole subtree: patching them means
        // re-running it, so only an untouched grid is kept, and only as it was.
        if (own || below || moved) {
            return false;
        }
        const auto first = static_cast<std::ptrdiff_t>(index);
        const auto last = first + static_cast<std::ptrdiff_t>(retained.box_count);
        out.boxes.insert(out.boxes.end(), result.boxes.begin() + first,
                         result.boxes.begin() + last);
        out.subtree_boxes.insert(out.subtree_boxes.end(), result.subtree_boxes.begin() + first,
                                 result.subtree_boxes.begin() + last);
        return true;
    }
    const std::size_t self_at = out.boxes.size();
    const LayoutBox fresh = make_box(retained, x, y, state);
    if (!same_box(result.boxes[index], fresh)) {
        result.changed.push_back(static_cast<std::uint32_t>(final_base + self_at));
    }
    out.boxes.push_back(fresh);
    out.subtree_boxes.push_back(1);

    std::size_t read = index + 1; // the first old box not yet accounted for
    for (const RetainedNode* child : retained.children) {
        const std::size_t at = out.boxes.size();
        if (child->first_box == RetainedNode::kNoBox) {
            LayoutResult& fragment = state.fragment;
            fragment.boxes.clear();
            fragment.subtree_boxes.clear();
            collect_retained_boxes(*child, x, y, state, fragment, 0);
            out.boxes.insert(out.boxes.end(), fragment.boxes.begin(), fragment.boxes.end());
            out.subtree_boxes.insert(out.subtree_boxes.end(), fragment.subtree_boxes.begin(),
                                     fragment.subtree_boxes.end());
            for (std::size_t k = 0; k < fragment.boxes.size(); ++k) {
                result.changed.push_back(static_cast<std::uint32_t>(final_base + at + k));
            }
            child->first_box = static_cast<std::uint32_t>(at - self_at);
            continue;
        }
        const std::size_t current = index + child->first_box;
        if (current < read || current >= result.boxes.size() ||
            result.boxes[current].id != child->id) {
            return false; // the order the boxes were built in is not this order
        }
        const std::size_t old_count = child->box_count;
        if (child->aux->walk.shape_below) {
            if (!rebuild_into(*child, x, y, state, result, current, out, final_base)) {
                return false;
            }
        } else {
            const std::size_t changed_mark = result.changed.size();
            if (!update_retained_boxes(*child, x, y, state, result, current)) {
                return false;
            }
            if (child->box_count != old_count) {
                return false; // a subtree with no structural change kept its count
            }
            for (std::size_t c = changed_mark; c < result.changed.size(); ++c) {
                result.changed[c] =
                    static_cast<std::uint32_t>(final_base + at + (result.changed[c] - current));
            }
            const auto first = static_cast<std::ptrdiff_t>(current);
            const auto last = first + static_cast<std::ptrdiff_t>(old_count);
            out.boxes.insert(out.boxes.end(), result.boxes.begin() + first,
                             result.boxes.begin() + last);
            out.subtree_boxes.insert(out.subtree_boxes.end(), result.subtree_boxes.begin() + first,
                                     result.subtree_boxes.begin() + last);
        }
        child->first_box = static_cast<std::uint32_t>(at - self_at);
        read = current + old_count;
    }
    retained.box_count = static_cast<std::uint32_t>(out.boxes.size() - self_at);
    out.subtree_boxes[self_at] = retained.box_count;
    retained.aux->walk.shape_changed = false;
    retained.aux->walk.shape_below = false;
    YGNodeClearDescendantTouched(node);
    return true;
}

// The children of `retained` when none was added or removed below it: each sits where it was.
bool update_children(const RetainedNode& retained, float x, float y, const RetainedTreeState& state,
                     LayoutResult& result, std::size_t index) {
    std::size_t pos = index + 1;
    for (const RetainedNode* child : retained.children) {
        if (child->first_box == RetainedNode::kNoBox || index + child->first_box != pos ||
            pos >= result.boxes.size() || result.boxes[pos].id != child->id) {
            return false;
        }
        const std::uint32_t before = child->box_count;
        if (!update_retained_boxes(*child, x, y, state, result, pos)) {
            return false;
        }
        if (child->box_count != before) {
            return false;
        }
        pos += child->box_count;
    }
    return pos == index + retained.box_count;
}

} // namespace

bool update_retained_boxes(const RetainedNode& retained, float parent_x, float parent_y,
                           const RetainedTreeState& state, LayoutResult& result,
                           std::size_t index) {
    if (retained.aux->walk.shape_below && !retained.aux->walk.grid) {
        // Something below gained or lost a child: rebuild this range on the side and splice once.
        const std::size_t old_count = retained.box_count;
        LayoutResult& out = state.fragment_range;
        out.boxes.clear();
        out.subtree_boxes.clear();
        if (!rebuild_into(retained, parent_x, parent_y, state, result, index, out, index)) {
            return false;
        }
        const std::size_t new_count = out.boxes.size();
        if (new_count > old_count) {
            const auto grow = new_count - old_count;
            result.boxes.insert(result.boxes.begin() +
                                    static_cast<std::ptrdiff_t>(index + old_count),
                                grow, LayoutBox{});
            result.subtree_boxes.insert(result.subtree_boxes.begin() +
                                            static_cast<std::ptrdiff_t>(index + old_count),
                                        grow, std::uint32_t{1});
        } else if (new_count < old_count) {
            erase_boxes(result, index + new_count, index + old_count);
        }
        std::copy(out.boxes.begin(), out.boxes.end(),
                  result.boxes.begin() + static_cast<std::ptrdiff_t>(index));
        std::copy(out.subtree_boxes.begin(), out.subtree_boxes.end(),
                  result.subtree_boxes.begin() + static_cast<std::ptrdiff_t>(index));
        return true;
    }
    YGNodeRef node = retained.node;
    const bool own = !retained.aux->box.box_valid || YGNodeGetHasNewLayout(node);
    const bool below = YGNodeGetDescendantTouched(node);
    refresh_box(retained);
    const float x = parent_x + retained.aux->box.box_left;
    const float y = parent_y + retained.aux->box.box_top;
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
    if (retained.aux->walk.grid) {
        // A grid container's items come from the grid engine over its whole subtree; patching them
        // in place would mean re-running it, so a grid that moved or was laid out again is a full
        // walk. One Yoga left alone has its items exactly as they were.
        return !own && !below && !moved;
    }
    if (!below && !moved && !retained.aux->walk.shape_below) {
        return true; // nothing below was laid out, moved or gained or lost a child
    }
    if (!update_children(retained, x, y, state, result, index)) {
        return false;
    }
    YGNodeClearDescendantTouched(node);
    retained.aux->walk.shape_changed = false;
    retained.aux->walk.shape_below = false;
    return true;
}

} // namespace tessera::ui::layout::detail
