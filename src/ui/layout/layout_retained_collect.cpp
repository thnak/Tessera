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

// The scratch range of this nesting depth of the box walk (see `RetainedTreeState::range_scratch`).
class RangeScratch {
public:
    explicit RangeScratch(const RetainedTreeState& state) : state_(state) {
        if (state_.range_scratch.size() <= state_.range_depth) {
            state_.range_scratch.push_back(std::make_unique<LayoutResult>());
        }
        range_ = state_.range_scratch[state_.range_depth].get();
        ++state_.range_depth;
        range_->boxes.clear();
        range_->subtree_boxes.clear();
    }
    ~RangeScratch() {
        --state_.range_depth;
    }
    RangeScratch(const RangeScratch&) = delete;
    RangeScratch& operator=(const RangeScratch&) = delete;

    LayoutResult& get() const noexcept {
        return *range_;
    }

private:
    const RetainedTreeState& state_;
    LayoutResult* range_ = nullptr;
};

// The children of `retained`, whose box is at `index`, against the boxes the last walk left. The
// surviving children keep their order (a reorder bumps the structure epoch and never gets here), so
// one cursor walks both. While every child is where it was, boxes are patched in place. At the
// first child that was added, or the first gap left by a removed one, the rest of this node's range
// is rebuilt in a scratch range (each surviving child updated where it is, then copied; each new
// child collected and appended; removed children simply not copied) and spliced over the old range
// once. Erasing or inserting at every gap would move the whole tail of the result each time, and a
// filter that removes a thousand rows would move it a thousand times.
bool update_children(const RetainedNode& retained, float x, float y, const RetainedTreeState& state,
                     LayoutResult& result, std::size_t index) {
    const std::size_t range_begin = index + 1;
    std::ptrdiff_t shift = 0; // boxes a surviving child's own update added or removed so far
    std::size_t pos = range_begin; // the next old box not yet accounted for
    std::optional<RangeScratch> scratch;
    // Where the scratch range lands in the result: the first position that is not final yet.
    std::size_t splice_at = 0;
    const auto activate = [&] {
        if (!scratch.has_value()) {
            scratch.emplace(state);
            splice_at = pos;
        }
    };
    const auto final_index = [&](std::size_t out_offset) { return splice_at + out_offset; };

    for (const RetainedNode* child : retained.children) {
        if (child->first_box == RetainedNode::kNoBox) {
            activate();
            LayoutResult& out = scratch->get();
            LayoutResult& fragment = state.fragment;
            fragment.boxes.clear();
            fragment.subtree_boxes.clear();
            collect_retained_boxes(*child, x, y, state, fragment, 0);
            const std::size_t count = fragment.boxes.size();
            const std::size_t at = final_index(out.boxes.size());
            out.boxes.insert(out.boxes.end(), fragment.boxes.begin(), fragment.boxes.end());
            out.subtree_boxes.insert(out.subtree_boxes.end(), fragment.subtree_boxes.begin(),
                                     fragment.subtree_boxes.end());
            for (std::size_t k = 0; k < count; ++k) {
                result.changed.push_back(static_cast<std::uint32_t>(at + k));
            }
            child->first_box = static_cast<std::uint32_t>(at - index);
            continue;
        }
        const std::size_t current = static_cast<std::size_t>(
            static_cast<std::ptrdiff_t>(index + child->first_box) + shift);
        if (current < pos) {
            return false; // the order the boxes were built in is not this order
        }
        if (current > pos) {
            activate(); // boxes between `pos` and `current` belong to children that are gone
            pos = current;
        }
        if (pos >= result.boxes.size() || result.boxes[pos].id != child->id) {
            return false;
        }
        const std::uint32_t before = child->box_count;
        const std::size_t changed_mark = result.changed.size();
        if (!update_retained_boxes(*child, x, y, state, result, pos)) {
            return false;
        }
        if (scratch.has_value()) {
            LayoutResult& out = scratch->get();
            const std::size_t at = final_index(out.boxes.size());
            // The child updated its boxes where they were; they land at `at`.
            for (std::size_t c = changed_mark; c < result.changed.size(); ++c) {
                result.changed[c] = static_cast<std::uint32_t>(at + (result.changed[c] - pos));
            }
            const auto first = static_cast<std::ptrdiff_t>(pos);
            const auto last = first + static_cast<std::ptrdiff_t>(child->box_count);
            out.boxes.insert(out.boxes.end(), result.boxes.begin() + first,
                             result.boxes.begin() + last);
            out.subtree_boxes.insert(out.subtree_boxes.end(), result.subtree_boxes.begin() + first,
                                     result.subtree_boxes.begin() + last);
            child->first_box = static_cast<std::uint32_t>(at - index);
        } else {
            child->first_box = static_cast<std::uint32_t>(pos - index);
        }
        shift += static_cast<std::ptrdiff_t>(child->box_count) - static_cast<std::ptrdiff_t>(before);
        pos += child->box_count;
    }

    const std::size_t old_end = static_cast<std::size_t>(
        static_cast<std::ptrdiff_t>(index + retained.box_count) + shift);
    if (!scratch.has_value()) {
        // Every child sat where it was; boxes left after the last one belong to children that were
        // removed from the end.
        if (pos < old_end) {
            erase_boxes(result, pos, old_end);
        }
        retained.box_count = static_cast<std::uint32_t>(pos - index);
        result.subtree_boxes[index] = retained.box_count;
        return true;
    }

    // Splice: the scratch range replaces [splice_at, old_end) of the result.
    LayoutResult& out = scratch->get();
    const std::size_t old_count = old_end - splice_at;
    const std::size_t new_count = out.boxes.size();
    if (new_count > old_count) {
        const auto grow = static_cast<std::ptrdiff_t>(new_count - old_count);
        result.boxes.insert(result.boxes.begin() + static_cast<std::ptrdiff_t>(old_end),
                            static_cast<std::size_t>(grow), LayoutBox{});
        result.subtree_boxes.insert(
            result.subtree_boxes.begin() + static_cast<std::ptrdiff_t>(old_end),
            static_cast<std::size_t>(grow), std::uint32_t{1});
    } else if (new_count < old_count) {
        erase_boxes(result, splice_at + new_count, old_end);
    }
    std::copy(out.boxes.begin(), out.boxes.end(),
              result.boxes.begin() + static_cast<std::ptrdiff_t>(splice_at));
    std::copy(out.subtree_boxes.begin(), out.subtree_boxes.end(),
              result.subtree_boxes.begin() + static_cast<std::ptrdiff_t>(splice_at));
    retained.box_count = static_cast<std::uint32_t>(splice_at + new_count - index);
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
