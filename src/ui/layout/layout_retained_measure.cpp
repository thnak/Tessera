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
    if (retained == nullptr || retained->owner == nullptr || retained->owner->cache == nullptr) {
        return YGSize{0.0f, 0.0f};
    }
    return measure_text_box(retained->text, retained->text_style, *retained->owner->cache, width,
                            width_mode, height, height_mode);
}

YGSize retained_measure_grid(YGNodeConstRef node, float width, YGMeasureMode width_mode,
                             float height, YGMeasureMode height_mode) {
    auto* retained = static_cast<RetainedNode*>(YGNodeGetContext(node));
    if (retained == nullptr || retained->owner == nullptr || retained->grid_input == nullptr) {
        return YGSize{0.0f, 0.0f};
    }
    return measure_grid_box(*retained->grid_input, retained->owner->viewport,
                            *retained->owner->cache, width, width_mode, height, height_mode);
}

} // namespace tessera::ui::layout::detail
