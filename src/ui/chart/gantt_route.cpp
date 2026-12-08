// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/gantt_route.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace tessera::ui::chart {

namespace {

namespace rhi = tessera::rendering::rhi;
using tessera::rendering::path::PointF;

// The block that a vertical line at x crosses in a row strictly between the two rows, if any.
std::optional<rhi::Rect> blocker(const GanttRouteContext& c, float x, std::uint32_t row_a,
                                 std::uint32_t row_b) {
    const std::uint32_t lo = std::min(row_a, row_b);
    const std::uint32_t hi = std::max(row_a, row_b);
    for (std::uint32_t r = lo + 1; r < hi && r < c.blocks.size(); ++r) {
        const rhi::Rect& b = c.blocks[r];
        if (b.width > 0.0f && x > b.x - c.margin && x < b.right() + c.margin) {
            return b;
        }
    }
    return std::nullopt;
}

// Moves x past blocking bars in direction `dir` (+1 right, -1 left). Each hop passes at least one
// more bar for good (x only moves one way), so the rows in between bound the hops.
float clear_x(const GanttRouteContext& c, float x, std::uint32_t row_a, std::uint32_t row_b,
              float dir) {
    const std::uint32_t hops = std::max(row_a, row_b) - std::min(row_a, row_b) + 1;
    for (std::uint32_t i = 0; i < hops; ++i) {
        const auto hit = blocker(c, x, row_a, row_b);
        if (!hit) {
            break;
        }
        x = dir > 0.0f ? hit->right() + c.margin : hit->x - c.margin;
    }
    return x;
}

void push_point(std::vector<PointF>& points, float x, float y) {
    if (!points.empty() && points.back().x == x && points.back().y == y) {
        return;
    }
    if (points.size() >= 2) {
        const PointF& a = points[points.size() - 2];
        const PointF& b = points.back();
        if ((a.x == b.x && b.x == x) || (a.y == b.y && b.y == y)) {
            points.back() = {x, y}; // extend the collinear segment instead of adding a corner
            return;
        }
    }
    points.push_back({x, y});
}

} // namespace

GanttRoute gantt_route_dependency(const GanttRouteContext& c, std::uint32_t from_row,
                                  const rhi::Rect& from_rect, std::uint32_t to_row,
                                  const rhi::Rect& to_rect, GanttLinkKind kind) {
    GanttRoute route;
    route.kind = kind;
    const bool leaves_finish =
        kind == GanttLinkKind::FinishToStart || kind == GanttLinkKind::FinishToFinish;
    const bool enters_start =
        kind == GanttLinkKind::FinishToStart || kind == GanttLinkKind::StartToStart;
    const float sx = leaves_finish ? from_rect.right() : from_rect.x;
    const float sy = from_rect.y + from_rect.height * 0.5f;
    const float tx = enters_start ? to_rect.x : to_rect.right();
    const float ty = to_rect.y + to_rect.height * 0.5f;
    const float exit_dir = leaves_finish ? 1.0f : -1.0f;
    const float enter_dir = enters_start ? 1.0f : -1.0f; // direction of travel on arrival
    route.arrow_dir_x = enter_dir;
    const float xe = sx + exit_dir * c.gap;
    float xn = tx - enter_dir * c.gap;

    std::vector<PointF>& pts = route.points;
    push_point(pts, sx, sy);
    const bool monotone = exit_dir == enter_dir && (xn - xe) * exit_dir >= 0.0f;
    bool done = false;
    if (monotone) {
        // One vertical run anywhere between the two gutters; prefer the one next to the source.
        for (const float candidate : {xe, xn, 0.5f * (xe + xn)}) {
            if (!blocker(c, candidate, from_row, to_row)) {
                push_point(pts, candidate, sy);
                push_point(pts, candidate, ty);
                push_point(pts, tx, ty);
                done = true;
                break;
            }
        }
    }
    if (!done) {
        // Around: out to the exit gutter, along the row boundary on the target's side, then down
        // or up a gutter in front of the target.
        const float row_bottom = c.row_top + static_cast<float>(from_row + 1) * c.row_height;
        const float row_up = c.row_top + static_cast<float>(from_row) * c.row_height;
        const float ymid = to_row > from_row ? row_bottom : row_up;
        xn = clear_x(c, xn, from_row, to_row, -enter_dir);
        push_point(pts, xe, sy);
        push_point(pts, xe, ymid);
        push_point(pts, xn, ymid);
        push_point(pts, xn, ty);
        push_point(pts, tx, ty);
    }
    if (pts.size() < 2) {
        pts.push_back({tx, ty});
    }
    return route;
}

} // namespace tessera::ui::chart
