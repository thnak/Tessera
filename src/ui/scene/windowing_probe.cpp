// SPDX-License-Identifier: MIT

#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/windowing_probe.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui {

namespace {

// Rows must meet within this of the gap the first pair showed (sub-pixel layout rounding).
constexpr float kStackTolerance = 0.5f;

Node* vertical_scroller(Node& from) {
    for (Node* node = &from; node != nullptr; node = node->parent()) {
        if (node->scrollable_y()) {
            return node;
        }
    }
    return nullptr;
}

// False when the children are not one column with a constant gap; `gap` is the first pair's.
bool stacks_as_column(const Node& parent, float& gap) {
    const auto& children = parent.live_children();
    gap = 0.0f;
    if (children.size() < 2) {
        return true;
    }
    for (std::size_t i = 1; i < children.size(); ++i) {
        const auto& previous = children[i - 1]->bounds();
        const auto& current = children[i]->bounds();
        const float between = current.y - (previous.y + previous.height);
        if (i == 1) {
            if (between < -kStackTolerance) {
                return false;
            }
            gap = std::max(between, 0.0f);
        } else if (std::fabs(between - gap) > kStackTolerance) {
            return false;
        }
    }
    return true;
}

} // namespace

WindowingProbe probe_windowing(Node& list_parent) {
    WindowingProbe probe;
    probe.scroller = vertical_scroller(list_parent);
    if (probe.scroller == nullptr) {
        probe.fallback = WindowingFallback::NoScroller;
        return probe;
    }
    if (!stacks_as_column(list_parent, probe.gap)) {
        probe.fallback = WindowingFallback::NotColumn;
        probe.scroller = nullptr;
        return probe;
    }
    probe.scroll = probe.scroller->scroll_y();
    probe.viewport = scrollport_height(*probe.scroller);
    if (!(probe.viewport > 0.0f)) {
        probe.fallback = WindowingFallback::NoViewport;
        return probe;
    }

    // Content space of the scroller: undo its world transform and scroll translation.
    rhi::Mat3 inverse;
    if (!probe.scroller->content_transform().try_inverse(inverse)) {
        probe.fallback = WindowingFallback::NoViewport;
        return probe;
    }
    const auto& children = list_parent.live_children();
    const rhi::Rect first =
        children.empty() ? list_parent.world_bounds() : children.front()->world_bounds();
    float x = 0.0f;
    float y = 0.0f;
    inverse.transform_point(first.x, first.y, x, y);
    probe.origin = y;
    return probe;
}

void count_windowing_fallback(WindowingFallback reason) noexcept {
    switch (reason) {
    case WindowingFallback::NotColumn:
        perf::bump(perf::Counter::WindowFallbackNotColumn);
        break;
    case WindowingFallback::NoScroller:
        perf::bump(perf::Counter::WindowFallbackNoScroller);
        break;
    case WindowingFallback::SmallList:
        perf::bump(perf::Counter::WindowFallbackSmall);
        break;
    case WindowingFallback::NoViewport:
        perf::bump(perf::Counter::WindowFallbackNoViewport);
        break;
    case WindowingFallback::None:
        break;
    }
}

bool shift_scroll_y(Node& scroller, float delta) {
    return scroller.set_scroll_offset(scroller.scroll_x(), scroller.scroll_y() + delta);
}

} // namespace tessera::ui
