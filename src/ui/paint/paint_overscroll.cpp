// SPDX-License-Identifier: MIT

#include "paint_overscroll.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <cmath>

namespace tessera::ui::paint::detail {
namespace {

// Scales one axis about `pivot` (in the container's box space); the other axis is untouched.
rhi::Mat3 scale_about(bool vertical, float pivot, float factor) {
    return vertical ? rhi::Mat3::translation(0.0f, pivot) * rhi::Mat3::scale(1.0f, factor) *
                          rhi::Mat3::translation(0.0f, -pivot)
                    : rhi::Mat3::translation(pivot, 0.0f) * rhi::Mat3::scale(factor, 1.0f) *
                          rhi::Mat3::translation(-pivot, 0.0f);
}

} // namespace

bool overscrolled(const Node& node) {
    if (!node.scrollable_x() && !node.scrollable_y()) {
        return false;
    }
    const ScrollMotion motion = node.scroll_motion();
    return motion.stretch[0] != 0.0f || motion.stretch[1] != 0.0f;
}

rhi::Mat3 scroll_content_matrix(const Node& node) {
    const rhi::Mat3 offset = rhi::Mat3::translation(-node.scroll_x(), -node.scroll_y());
    if (!node.scrollable_x() && !node.scrollable_y()) {
        return offset; // a plain node: one load, no motion slot read
    }
    const ScrollMotion motion = node.scroll_motion();
    if (motion.stretch[0] == 0.0f && motion.stretch[1] == 0.0f) {
        return offset;
    }
    const bool bounce = node.overscroll_effect() == OverscrollEffect::Bounce;
    rhi::Mat3 overscroll = rhi::Mat3::identity();
    for (int axis = 0; axis < 2; ++axis) {
        const bool vertical = axis == 1;
        const float visual = motion.stretch[axis];
        const float extent = vertical ? scrollport_height(node) : scrollport_width(node);
        if (visual == 0.0f || !(extent > 0.0f)) {
            continue;
        }
        if (bounce) {
            overscroll = (vertical ? rhi::Mat3::translation(0.0f, -visual)
                                   : rhi::Mat3::translation(-visual, 0.0f)) *
                         overscroll;
            continue;
        }
        // Past the end the end edge is the pivot; past the start, the start edge.
        const float start = vertical ? node.scrollport_top() : node.scrollport_left();
        const float pivot = visual > 0.0f ? start + extent : start;
        overscroll = scale_about(vertical, pivot, 1.0f + std::abs(visual) / extent) * overscroll;
    }
    return overscroll * offset;
}

} // namespace tessera::ui::paint::detail
