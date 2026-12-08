// SPDX-License-Identifier: MIT
//
// Private helpers shared by chart_pattern.cpp (rectangles) and chart_pattern_region.cpp (convex
// outlines and sectors): interval sets along a hatch line, the line families and the grid cells of
// squares and circles. Not installed, not public API.

#pragma once

#include "tessera/ui/chart/chart_pattern.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace tessera::ui::chart::pattern_detail {

using path::PointF;
using rendering::rhi::Rect;

using path::PointF;
using rendering::rhi::Rect;

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kEps = 1e-9;
inline constexpr int kCircleChords = 16;

using Interval = std::pair<double, double>;
using Intervals = std::vector<Interval>;

inline void intersect(Intervals& set, double lo, double hi) {
    Intervals out;
    for (const auto& [a, b] : set) {
        const double s = std::max(a, lo);
        const double e = std::min(b, hi);
        if (e > s) {
            out.emplace_back(s, e);
        }
    }
    set = std::move(out);
}

inline void subtract(Intervals& set, double lo, double hi) {
    Intervals out;
    for (const auto& [a, b] : set) {
        if (hi <= a || lo >= b) {
            out.emplace_back(a, b);
            continue;
        }
        if (lo > a) {
            out.emplace_back(a, lo);
        }
        if (hi < b) {
            out.emplace_back(hi, b);
        }
    }
    set = std::move(out);
}

// {s : a + b s >= 0} as [lo, hi] (infinite bounds allowed); empty when never true.
inline std::optional<Interval> half_line(double a, double b) {
    constexpr double kInf = 1e30;
    if (std::fabs(b) < kEps) {
        return a >= -kEps ? std::optional<Interval>{{-kInf, kInf}} : std::nullopt;
    }
    const double at = -a / b;
    return b > 0.0 ? Interval{at, kInf} : Interval{-kInf, at};
}

// {s : |w + t s|^2 <= r^2} for a unit t.
inline std::optional<Interval> disc_interval(double wx, double wy, double tx, double ty, double r) {
    const double b = wx * tx + wy * ty;
    const double c = wx * wx + wy * wy - r * r;
    const double disc = b * b - c;
    if (disc < 0.0) {
        return std::nullopt;
    }
    const double root = std::sqrt(disc);
    return Interval{-b - root, -b + root};
}

struct LineFamily {
    double nx = 0.0; // unit normal: the lines are n . p = const
    double ny = 0.0;
    double tx = 0.0; // unit direction along a line
    double ty = 0.0;
};

inline LineFamily family_of(ChartPatternKind kind) noexcept {
    const double h = std::sqrt(0.5);
    switch (kind) {
    case ChartPatternKind::VerticalLines:
        return {1.0, 0.0, 0.0, 1.0};
    case ChartPatternKind::HorizontalLines:
        return {0.0, 1.0, 1.0, 0.0};
    default:
        return {h, h, h, -h}; // x + y = c: lower left to upper right on screen
    }
}

inline bool is_lines(ChartPatternKind kind) noexcept {
    return kind != ChartPatternKind::Squares && kind != ChartPatternKind::Circles;
}

inline float clamped_spacing(float spacing) noexcept {
    if (!std::isfinite(spacing)) {
        return 6.0f;
    }
    return std::clamp(spacing, kMinPatternSpacing, kMaxPatternSpacing);
}

// The sub-intervals of one hatch line that lie in the region. `clip` narrows an interval set that
// starts as the line's extent over the bounding box.
template<class Clip>
inline void hatch_lines(const Rect& box, const ChartPatternStyle& style, PointF origin,
                        ChartHatch& out, Clip&& clip) {
    const LineFamily f = family_of(style.kind);
    const double spacing = clamped_spacing(style.spacing);
    const double base = f.nx * origin.x + f.ny * origin.y;
    const std::array<std::pair<double, double>, 4> corners{
        {{box.x, box.y},
         {box.x + box.width, box.y},
         {box.x, box.y + box.height},
         {box.x + box.width, box.y + box.height}}};
    double dmin = 1e300;
    double dmax = -1e300;
    double smin = 1e300;
    double smax = -1e300;
    for (const auto& [cx, cy] : corners) {
        dmin = std::min(dmin, f.nx * cx + f.ny * cy);
        dmax = std::max(dmax, f.nx * cx + f.ny * cy);
        smin = std::min(smin, f.tx * cx + f.ty * cy);
        smax = std::max(smax, f.tx * cx + f.ty * cy);
    }
    const auto first = static_cast<long long>(std::ceil((dmin - base) / spacing));
    const auto last = static_cast<long long>(std::floor((dmax - base) / spacing));
    out.line_width = std::max(style.line_width, 0.0f);
    const auto steps = static_cast<long long>(4 * kMaxHatchElements);
    for (long long k = first;
         k <= last && k - first < steps && out.lines.size() < kMaxHatchElements; ++k) {
        const double d = base + static_cast<double>(k) * spacing;
        // A point on the line, and the line's direction as the parameter s.
        const double px = f.nx * d;
        const double py = f.ny * d;
        Intervals set{{smin - 1.0, smax + 1.0}};
        clip(set, px, py, f);
        for (const auto& [s0, s1] : set) {
            if (s1 - s0 < 1e-3) {
                continue;
            }
            out.lines.push_back(
                {{static_cast<float>(px + f.tx * s0), static_cast<float>(py + f.ty * s0)},
                 {static_cast<float>(px + f.tx * s1), static_cast<float>(py + f.ty * s1)}});
        }
    }
}

inline std::vector<PointF> element_polygon(ChartPatternKind kind, PointF c, float size) {
    const float h = size * 0.5f;
    if (kind == ChartPatternKind::Squares) {
        return {{c.x - h, c.y - h}, {c.x + h, c.y - h}, {c.x + h, c.y + h}, {c.x - h, c.y + h}};
    }
    std::vector<PointF> poly;
    poly.reserve(kCircleChords);
    for (int i = 0; i < kCircleChords; ++i) {
        const double a = 2.0 * kPi * i / kCircleChords;
        poly.push_back(
            {c.x + h * static_cast<float>(std::cos(a)), c.y + h * static_cast<float>(std::sin(a))});
    }
    return poly;
}

// Calls `emit(centre)` for every grid cell centre of the pattern inside the box.
template<class Emit>
inline void grid_cells(const Rect& box, const ChartPatternStyle& style, PointF origin,
                       Emit&& emit) {
    const double spacing = clamped_spacing(style.spacing);
    const double elem = (std::isfinite(style.element_size) && style.element_size > 0.0f)
                            ? style.element_size
                            : spacing * 0.5;
    const auto i0 = static_cast<long long>(std::floor((box.x - elem - origin.x) / spacing - 0.5));
    const auto i1 =
        static_cast<long long>(std::ceil((box.x + box.width + elem - origin.x) / spacing - 0.5));
    const auto j0 = static_cast<long long>(std::floor((box.y - elem - origin.y) / spacing - 0.5));
    const auto j1 =
        static_cast<long long>(std::ceil((box.y + box.height + elem - origin.y) / spacing - 0.5));
    std::size_t count = 0;
    std::size_t visited = 0;
    for (long long j = j0; j <= j1; ++j) {
        for (long long i = i0; i <= i1; ++i) {
            if (count >= kMaxHatchElements || ++visited > 16 * kMaxHatchElements) {
                return;
            }
            const PointF c{static_cast<float>(origin.x + (static_cast<double>(i) + 0.5) * spacing),
                           static_cast<float>(origin.y + (static_cast<double>(j) + 0.5) * spacing)};
            if (emit(c, static_cast<float>(elem))) {
                ++count;
            }
        }
    }
}

inline bool finite_origin(PointF o) noexcept {
    return std::isfinite(o.x) && std::isfinite(o.y);
}

} // namespace tessera::ui::chart::pattern_detail
