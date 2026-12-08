// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_tree_edge.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

namespace path = tessera::rendering::path;

bool horizontal(TreeDirection d) noexcept {
    return d == TreeDirection::LeftToRight || d == TreeDirection::RightToLeft;
}

// A point from its (breadth, depth) pair back to x, y.
path::PointF at(bool horiz, float breadth, float depth) noexcept {
    return horiz ? path::PointF{depth, breadth} : path::PointF{breadth, depth};
}

} // namespace

std::pair<path::PointF, path::PointF> tree_edge_anchors(const rendering::rhi::Rect& parent,
                                                        const rendering::rhi::Rect& child,
                                                        TreeDirection direction) noexcept {
    const path::PointF pc{parent.x + parent.width * 0.5f, parent.y + parent.height * 0.5f};
    const path::PointF cc{child.x + child.width * 0.5f, child.y + child.height * 0.5f};
    switch (direction) {
    case TreeDirection::TopToBottom:
        return {{pc.x, parent.bottom()}, {cc.x, child.y}};
    case TreeDirection::BottomToTop:
        return {{pc.x, parent.y}, {cc.x, child.bottom()}};
    case TreeDirection::LeftToRight:
        return {{parent.right(), pc.y}, {child.x, cc.y}};
    case TreeDirection::RightToLeft:
        return {{parent.x, pc.y}, {child.right(), cc.y}};
    }
    return {pc, cc};
}

path::Path route_tree_edge(const rendering::rhi::Rect& parent, const rendering::rhi::Rect& child,
                           const TreeEdgeOptions& options) {
    const auto [a, b] = tree_edge_anchors(parent, child, options.direction);
    const bool horiz = horizontal(options.direction);
    const float ab = horiz ? a.y : a.x;
    const float ad = horiz ? a.x : a.y;
    const float bb = horiz ? b.y : b.x;
    const float bd = horiz ? b.x : b.y;
    const float ratio =
        std::isfinite(options.bus_ratio) ? std::clamp(options.bus_ratio, 0.0f, 1.0f) : 0.5f;
    const float mid = ad + (bd - ad) * ratio;

    path::Path p;
    p.segments.push_back({path::SegmentKind::move_to, a, {}, {}});
    switch (options.style) {
    case TreeEdgeStyle::Straight:
        p.segments.push_back({path::SegmentKind::line_to, b, {}, {}});
        break;
    case TreeEdgeStyle::Curved:
        p.segments.push_back(
            {path::SegmentKind::cubic_to, at(horiz, ab, mid), at(horiz, bb, mid), b});
        break;
    case TreeEdgeStyle::Orthogonal:
        if (ab != bb) {
            p.segments.push_back({path::SegmentKind::line_to, at(horiz, ab, mid), {}, {}});
            p.segments.push_back({path::SegmentKind::line_to, at(horiz, bb, mid), {}, {}});
        }
        p.segments.push_back({path::SegmentKind::line_to, b, {}, {}});
        break;
    }
    return p;
}

} // namespace tessera::ui::chart
