// SPDX-License-Identifier: MIT

#include "tessera/ui/behavior/menu_aim_geometry.hpp"

#include <array>
#include <cmath>
#include <cstddef>

namespace tessera::ui::behavior {
namespace {

// Cross product of (b - a) x (p - a) in double precision: the inputs are scene coordinates in
// float, and a float cross product loses the sign for points a few pixels from an edge.
[[nodiscard]] double cross(AimPoint a, AimPoint b, AimPoint p) noexcept {
    const double abx = static_cast<double>(b.x) - static_cast<double>(a.x);
    const double aby = static_cast<double>(b.y) - static_cast<double>(a.y);
    const double apx = static_cast<double>(p.x) - static_cast<double>(a.x);
    const double apy = static_cast<double>(p.y) - static_cast<double>(a.y);
    return abx * apy - aby * apx;
}

[[nodiscard]] double distance_squared(AimPoint a, AimPoint b) noexcept {
    const double dx = static_cast<double>(a.x) - static_cast<double>(b.x);
    const double dy = static_cast<double>(a.y) - static_cast<double>(b.y);
    return dx * dx + dy * dy;
}

} // namespace

AimTriangle menu_aim_triangle(AimPoint apex, const rhi::Rect& panel) {
    const std::array<AimPoint, 4> corners{{{panel.x, panel.y},
                                           {panel.right(), panel.y},
                                           {panel.right(), panel.bottom()},
                                           {panel.x, panel.bottom()}}};
    // A four-entry insertion sort by (distance, corner index): stable, branch-light and exactly
    // reproducible across compilers. The corner index order is the tie-break.
    std::array<std::size_t, 4> order{0, 1, 2, 3};
    std::array<double, 4> distances{};
    for (std::size_t i = 0; i < 4; ++i) {
        distances[i] = distance_squared(apex, corners[i]);
    }
    for (std::size_t i = 1; i < 4; ++i) {
        const std::size_t key = order[i];
        std::size_t j = i;
        while (j > 0 && (distances[order[j - 1]] > distances[key] ||
                         (distances[order[j - 1]] == distances[key] && order[j - 1] > key))) {
            order[j] = order[j - 1];
            --j;
        }
        order[j] = key;
    }
    AimTriangle triangle;
    triangle.apex = apex;
    triangle.near_a = corners[order[0]];
    triangle.near_b = corners[order[1]];
    return triangle;
}

bool menu_aim_in_triangle(AimPoint point, const AimTriangle& triangle) {
    const double area = cross(triangle.apex, triangle.near_a, triangle.near_b);
    if (area == 0.0 || !std::isfinite(area)) {
        return false;
    }
    const double d0 = cross(triangle.apex, triangle.near_a, point);
    const double d1 = cross(triangle.near_a, triangle.near_b, point);
    const double d2 = cross(triangle.near_b, triangle.apex, point);
    // Closed triangle: a point on an edge (d == 0) belongs to the region. A point is outside when
    // the three cross products have both a strictly positive and a strictly negative value.
    const bool negative = d0 < 0.0 || d1 < 0.0 || d2 < 0.0;
    const bool positive = d0 > 0.0 || d1 > 0.0 || d2 > 0.0;
    return !(negative && positive);
}

bool menu_aim_in_rect(AimPoint point, const rhi::Rect& rect) {
    if (!(rect.width > 0.0f) || !(rect.height > 0.0f)) {
        return false;
    }
    return point.x >= rect.x && point.x <= rect.right() && point.y >= rect.y &&
           point.y <= rect.bottom();
}

bool menu_aim_on_rect_edge(AimPoint point, const rhi::Rect& rect) {
    if (!menu_aim_in_rect(point, rect)) {
        return false;
    }
    return point.x == rect.x || point.x == rect.right() || point.y == rect.y ||
           point.y == rect.bottom();
}

} // namespace tessera::ui::behavior
