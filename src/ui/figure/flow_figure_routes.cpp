// SPDX-License-Identifier: MIT

// Route geometry of compiled flow edges (ADR-135): portal selection shared by the straight,
// orthogonal and curved routes, split out of flow_figure_build.cpp so the builder stays under
// the size limit. The dominant-axis portal choice lives in orthogonal_points; the curved route
// mirrors its portal expressions so the two routes always agree on endpoints.

#include "flow_figure_internal.hpp"

#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace tessera::ui::figure {
namespace {

using rendering::path::PathSegment;
using rendering::path::PointF;
using rendering::path::SegmentKind;

PointF centre(const rhi::Rect& rect) noexcept {
    return {rect.x + rect.width * 0.5F, rect.y + rect.height * 0.5F};
}

} // namespace

std::vector<PathSegment> segments_from_points(std::span<const PointF> points) {
    std::vector<PathSegment> out;
    if (points.empty()) {
        return out;
    }
    out.reserve(points.size());
    out.push_back(PathSegment{SegmentKind::move_to, points.front(), {}, {}});
    for (std::size_t i = 1; i < points.size(); ++i) {
        out.push_back(PathSegment{SegmentKind::line_to, points[i], {}, {}});
    }
    return out;
}

// Orthogonal portal: leave the source box on the side facing the target, travel at mid-gap,
// then enter the target side. The dominant axis picks the portal pair: a mostly-horizontal
// relation leaves through a vertical side and bends at mid-gap x; a mostly-vertical one
// leaves through a horizontal side and bends at mid-gap y. Picking by dx alone sent a
// vertically stacked pair out of the right sides, so the route hugged the right edges and
// its end stamps poked past the boxes as stray dots.
std::vector<PointF> orthogonal_points(const rhi::Rect& from, const rhi::Rect& to) {
    const PointF fc = centre(from);
    const PointF tc = centre(to);
    const float dx = tc.x - fc.x;
    const float dy = tc.y - fc.y;
    if (std::abs(dy) > std::abs(dx)) {
        const bool downward = dy > 0.0F;
        const PointF a{fc.x, downward ? from.bottom() : from.y};
        const PointF b{tc.x, downward ? to.y : to.bottom()};
        const float mid_y = (a.y + b.y) * 0.5F;
        if (std::abs(b.x - a.x) < 0.01F) {
            return {a, b};
        }
        return {a, {a.x, mid_y}, {b.x, mid_y}, b};
    }
    const bool to_right = dx >= 0.0F;
    const PointF a{to_right ? from.right() : from.x, fc.y};
    const PointF b{to_right ? to.x : to.right(), tc.y};
    const float mid_x = (a.x + b.x) * 0.5F;
    if (std::abs(b.y - a.y) < 0.01F) {
        return {a, b};
    }
    return {a, {mid_x, a.y}, {mid_x, b.y}, b};
}

// The curved route (ADR-135 slice 16): one cubic between the portals `orthogonal_points`
// chooses. The portal expressions below deliberately mirror that helper (dominant axis, same
// portal points) rather than factoring a shared picker: the orthogonal geometry is pinned by
// tests, and the curve only needs the endpoints and their exit/entry directions. Each control
// point sits half the portal distance out along its portal's direction, which makes the curve
// leave and enter squarely like the orthogonal bends but smoothed; collinear portals give a
// collinear cubic, i.e. the straight segment.
std::vector<PathSegment> curved_segments(const rhi::Rect& from, const rhi::Rect& to) {
    const PointF fc = centre(from);
    const PointF tc = centre(to);
    const float dx = tc.x - fc.x;
    const float dy = tc.y - fc.y;
    PointF a;
    PointF b;
    PointF exit_dir;
    PointF entry_dir; // direction of travel as it enters b
    if (std::abs(dy) > std::abs(dx)) {
        const bool downward = dy > 0.0F;
        a = {fc.x, downward ? from.bottom() : from.y};
        b = {tc.x, downward ? to.y : to.bottom()};
        exit_dir = {0.0F, downward ? 1.0F : -1.0F};
        entry_dir = exit_dir;
    } else {
        const bool to_right = dx >= 0.0F;
        a = {to_right ? from.right() : from.x, fc.y};
        b = {to_right ? to.x : to.right(), tc.y};
        exit_dir = {to_right ? 1.0F : -1.0F, 0.0F};
        entry_dir = exit_dir;
    }
    const float reach = 0.5F * std::hypot(b.x - a.x, b.y - a.y);
    const PointF c1{a.x + exit_dir.x * reach, a.y + exit_dir.y * reach};
    const PointF c2{b.x - entry_dir.x * reach, b.y - entry_dir.y * reach};
    return {PathSegment{SegmentKind::move_to, a, {}, {}},
            PathSegment{SegmentKind::cubic_to, c1, c2, b}};
}

// Catmull-Rom through explicit waypoints (ADR-135 slice 25): each span becomes one cubic
// segment whose controls are the neighbouring points pulled one sixth of the way across the
// span. Endpoints use reflected phantom points, so the spline interpolates every authored
// waypoint and starts/ends with the first/last span's direction. Two points are a plain line
// (MotionPath would flatten the collinear cubic identically, but the segment list stays honest).
std::vector<PathSegment> smooth_waypoint_segments(std::span<const PointF> points) {
    std::vector<PathSegment> out;
    if (points.size() < 2) {
        return out;
    }
    out.reserve(points.size());
    out.push_back(PathSegment{SegmentKind::move_to, points.front(), {}, {}});
    auto at = [&](std::ptrdiff_t index) -> PointF {
        if (index < 0) {
            const PointF& first = points.front();
            const PointF& second = points[1];
            return {2.0F * first.x - second.x, 2.0F * first.y - second.y};
        }
        if (index >= static_cast<std::ptrdiff_t>(points.size())) {
            const PointF& last = points.back();
            const PointF& before_last = points[points.size() - 2];
            return {2.0F * last.x - before_last.x, 2.0F * last.y - before_last.y};
        }
        return points[static_cast<std::size_t>(index)];
    };
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const PointF p0 = at(static_cast<std::ptrdiff_t>(i) - 1);
        const PointF p1 = points[i];
        const PointF p2 = points[i + 1];
        const PointF p3 = at(static_cast<std::ptrdiff_t>(i) + 2);
        const PointF c1{(p1.x + (p2.x - p0.x) / 6.0F), (p1.y + (p2.y - p0.y) / 6.0F)};
        const PointF c2{(p2.x - (p3.x - p1.x) / 6.0F), (p2.y - (p3.y - p1.y) / 6.0F)};
        out.push_back(PathSegment{SegmentKind::cubic_to, c1, c2, p2});
    }
    return out;
}

std::vector<PointF> straight_points(const rhi::Rect& from, const rhi::Rect& to) {
    const PointF fc = centre(from);
    const PointF tc = centre(to);
    const bool to_right = tc.x >= fc.x;
    return {{to_right ? from.right() : from.x, fc.y}, {to_right ? to.x : to.right(), tc.y}};
}

} // namespace tessera::ui::figure
