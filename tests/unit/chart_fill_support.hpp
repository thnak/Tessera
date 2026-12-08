// SPDX-License-Identifier: MIT
//
// Shared fixtures of the fill, stroke and pattern chart tests: the expect helper and small
// geometry measurements (polygon area, bounding box, segment counts).

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <span>
#include <vector>

namespace tessera::test::chart_fill {

namespace rp = tessera::rendering::path;

inline int g_failures = 0;

inline void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

inline bool near(double a, double b, double tol = 1e-3) {
    return std::fabs(a - b) <= tol;
}

// Shoelace area (positive for the clockwise-on-screen order the chart units use).
inline double area(std::span<const rp::PointF> poly) {
    double sum = 0.0;
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const rp::PointF a = poly[i];
        const rp::PointF b = poly[(i + 1) % poly.size()];
        sum += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
    }
    return sum * 0.5;
}

// The area of every closed sub-path of line segments in `p` (cubics count by their end points).
inline double path_area(const rp::Path& p) {
    double total = 0.0;
    std::vector<rp::PointF> poly;
    auto flush = [&] {
        if (poly.size() >= 3) {
            total += area(poly);
        }
        poly.clear();
    };
    for (const rp::PathSegment& s : p.segments) {
        switch (s.kind) {
        case rp::SegmentKind::move_to:
            flush();
            poly.push_back(s.p0);
            break;
        case rp::SegmentKind::line_to:
            poly.push_back(s.p0);
            break;
        case rp::SegmentKind::cubic_to:
            poly.push_back(s.p2);
            break;
        case rp::SegmentKind::quad_to:
            poly.push_back(s.p1);
            break;
        case rp::SegmentKind::close:
            flush();
            break;
        }
    }
    flush();
    return total;
}

struct Bounds {
    float x0 = 1e30f;
    float y0 = 1e30f;
    float x1 = -1e30f;
    float y1 = -1e30f;
    void add(rp::PointF p) {
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x);
        y1 = std::max(y1, p.y);
    }
};

// Bounds over every point of the path, control points included.
inline Bounds bounds_of(const rp::Path& p) {
    Bounds b;
    for (const rp::PathSegment& s : p.segments) {
        switch (s.kind) {
        case rp::SegmentKind::move_to:
        case rp::SegmentKind::line_to:
            b.add(s.p0);
            break;
        case rp::SegmentKind::quad_to:
            b.add(s.p0);
            b.add(s.p1);
            break;
        case rp::SegmentKind::cubic_to:
            b.add(s.p0);
            b.add(s.p1);
            b.add(s.p2);
            break;
        case rp::SegmentKind::close:
            break;
        }
    }
    return b;
}

inline std::size_t count_kind(const rp::Path& p, rp::SegmentKind kind) {
    return static_cast<std::size_t>(std::ranges::count_if(
        p.segments, [kind](const rp::PathSegment& s) { return s.kind == kind; }));
}

} // namespace tessera::test::chart_fill
