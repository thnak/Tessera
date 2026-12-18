// SPDX-License-Identifier: MIT
//
// The Yoga measure callbacks of the retained tree. Split out of layout_retained.cpp, which is at
// its size limit.

#include "layout_measure.hpp"
#include "layout_retained.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <yoga/Yoga.h>

namespace tessera::ui::layout::detail {

// The measure callbacks. Their context is the `RetainedNode` itself, so what a callback reads lives
// exactly as long as the Yoga node that points at it: no per-frame context object, and nothing that
// can dangle when the `LayoutInput` tree dies with the call.
YGSize retained_measure_text(YGNodeConstRef node, float width, YGMeasureMode width_mode,
                             float height, YGMeasureMode height_mode) {
    auto* retained = static_cast<RetainedNode*>(YGNodeGetContext(node));
    if (retained == nullptr || retained->aux->walk.owner == nullptr ||
        retained->aux->walk.owner->cache == nullptr) {
        return YGSize{0.0f, 0.0f};
    }
    return measure_text_box(retained->aux->text.text, retained->aux->style.text_style,
                            *retained->aux->walk.owner->cache, width, width_mode, height,
                            height_mode);
}

YGSize retained_measure_grid(YGNodeConstRef node, float width, YGMeasureMode width_mode,
                             float height, YGMeasureMode height_mode) {
    auto* retained = static_cast<RetainedNode*>(YGNodeGetContext(node));
    if (retained == nullptr || retained->aux->walk.owner == nullptr ||
        retained->aux->lists.grid_input == nullptr) {
        return YGSize{0.0f, 0.0f};
    }
    RetainedTreeState& state = *retained->aux->walk.owner;
    const LayoutInput& input = *retained->aux->lists.grid_input;
    const bool percent_height =
        is_table_container(input.style) && YGNodeStyleGetHeight(node).unit == YGUnitPercent;
    bool resolved_percent = false;
    const YGSize measured =
        measure_grid_box(input, state.viewport, *state.cache, width, width_mode, height,
                         height_mode, table_containing_block_width(input, node, state.viewport),
                         percent_height, &resolved_percent);
    if (resolved_percent) {
        record_percent_height_table(state, *retained, measured.height);
    }
    return measured;
}

void record_percent_height_table(RetainedTreeState& state, RetainedNode& retained,
                                 float wrapper_height) {
    for (PercentHeightTable& entry : state.percent_tables) {
        if (entry.node == &retained) {
            entry.wrapper_height = wrapper_height;
            return;
        }
    }
    state.percent_tables.push_back(PercentHeightTable{&retained, wrapper_height});
}

void rerun_percent_height_tables(RetainedTreeState& state, YGNodeRef root, float available_width,
                                 float available_height, YGDirection direction) {
    if (state.percent_tables.empty()) {
        return;
    }
    for (const PercentHeightTable& entry : state.percent_tables) {
        set_table_wrapper_height(entry.node->node, entry.wrapper_height);
    }
    YGNodeCalculateLayout(root, available_width, available_height, direction);
    for (const PercentHeightTable& entry : state.percent_tables) {
        const LayoutInput* input = entry.node->aux->lists.grid_input.get();
        if (input != nullptr) {
            const float percent = table_percent_height(input->style, state.viewport);
            if (percent >= 0.0f) {
                YGNodeStyleSetHeightPercent(entry.node->node, percent);
            }
        }
    }
    state.percent_tables.clear();
}

} // namespace tessera::ui::layout::detail
