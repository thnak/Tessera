// SPDX-License-Identifier: MIT
//
// Pie/Donut geometry (issue #1076): slice angles, arc path accuracy by flattened area, hit test.

#include "tessera/ui/chart/chart_pie.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {

using namespace tessera::ui::chart;

bool expect(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
    return ok;
}

bool near(double a, double b, double tol) {
    return std::fabs(a - b) <= tol;
}

// Flattens every sub-path (cubics sampled) and returns the absolute even-odd area: outer minus
// inner for a ring. Also reports the largest deviation of any sample from the two radii.
struct Flat {
    double area = 0.0;
    double max_radius_error = 0.0;
};

Flat flatten(const PieGeometry& g, const path::Path& p) {
    Flat flat;
    double signed_total = 0.0;
    std::vector<path::PointF> poly;
    path::PointF cur;
    const auto flush = [&] {
        double a = 0.0;
        for (std::size_t i = 0; i < poly.size(); ++i) {
            const auto& q = poly[i];
            const auto& n = poly[(i + 1) % poly.size()];
            a += static_cast<double>(q.x) * n.y - static_cast<double>(n.x) * q.y;
        }
        signed_total += std::fabs(a) * 0.5 * (flat.area == 0.0 && signed_total == 0.0 ? 1.0 : -1.0);
        poly.clear();
    };
    for (const auto& s : p.segments) {
        switch (s.kind) {
        case path::SegmentKind::move_to:
            if (!poly.empty()) {
                flush();
            }
            poly.push_back(s.p0);
            cur = s.p0;
            break;
        case path::SegmentKind::line_to:
            poly.push_back(s.p0);
            cur = s.p0;
            break;
        case path::SegmentKind::cubic_to:
            for (int i = 1; i <= 64; ++i) {
                const double t = i / 64.0;
                const double u = 1.0 - t;
                const double x = u * u * u * cur.x + 3 * u * u * t * s.p0.x +
                                 3 * u * t * t * s.p1.x + t * t * t * s.p2.x;
                const double y = u * u * u * cur.y + 3 * u * u * t * s.p0.y +
                                 3 * u * t * t * s.p1.y + t * t * t * s.p2.y;
                poly.push_back({static_cast<float>(x), static_cast<float>(y)});
                const double r = std::hypot(x - g.center.x, y - g.center.y);
                const double e =
                    std::min(std::fabs(r - g.outer_radius), std::fabs(r - g.inner_radius));
                flat.max_radius_error = std::max(flat.max_radius_error, e);
            }
            cur = s.p2;
            break;
        default:
            break;
        }
    }
    if (!poly.empty()) {
        flush();
    }
    flat.area = signed_total;
    return flat;
}

bool slices_follow_values() {
    PieGeometry g;
    std::array<float, 4> v{1.0f, 2.0f, 1.0f, 0.0f};
    std::array<PieSlice, 4> s;
    bool ok = expect(compute_pie_slices(v, g, s) == 4, "count");
    ok &= expect(near(s[0].fraction, 0.25, 1e-6) && near(s[1].fraction, 0.5, 1e-6), "fractions");
    ok &= expect(near(s[0].raw_start, g.start_angle, 1e-6), "first slice starts at 12 o'clock");
    ok &= expect(near(s[1].raw_start, s[0].raw_end, 1e-6) && near(s[3].start, s[3].end, 1e-9),
                 "slices are contiguous, zero value has no sweep");
    ok &= expect(near(s[2].raw_end - g.start_angle, kPieTwoPi, 1e-5), "slices close the circle");
    PieGeometry ccw = g;
    ccw.clockwise = false;
    compute_pie_slices(v, ccw, s);
    ok &= expect(s[0].end < s[0].start, "counter-clockwise sweeps negative");
    return ok;
}

bool bad_values_count_as_zero() {
    PieGeometry g;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::array<float, 4> v{-3.0f, nan, std::numeric_limits<float>::infinity(), 2.0f};
    std::array<PieSlice, 4> s;
    compute_pie_slices(v, g, s);
    bool ok = expect(s[3].fraction == 1.0f && s[0].fraction == 0.0f && s[2].fraction == 0.0f,
                     "non-finite and negative are zero");
    std::array<float, 2> zeros{0.0f, 0.0f};
    std::array<PieSlice, 2> z;
    compute_pie_slices(zeros, g, z);
    ok &= expect(z[0].fraction == 0.0f && z[0].start == z[0].end, "all zero, no sweep");
    std::array<PieSlice, 1> small;
    ok &= expect(compute_pie_slices(v, g, small) == 1, "bounded by out size");
    return ok;
}

bool gap_trims_and_collapses() {
    PieGeometry g;
    g.gap = 0.1f;
    std::array<float, 3> v{1.0f, 1.0f, 0.001f};
    std::array<PieSlice, 3> s;
    compute_pie_slices(v, g, s);
    bool ok = expect(near(s[0].start - s[0].raw_start, 0.1, 1e-6) &&
                         near(s[0].raw_end - s[0].end, 0.1, 1e-6),
                     "gap trims both sides");
    ok &= expect(s[2].end >= s[2].start, "a thin slice collapses instead of inverting");
    std::array<float, 1> one{5.0f};
    std::array<PieSlice, 1> o;
    compute_pie_slices(one, g, o);
    ok &= expect(near(o[0].end - o[0].start, kPieTwoPi, 1e-5), "a lone slice ignores the gap");
    return ok;
}

bool paths_match_analytic_area() {
    bool ok = true;
    for (const float inner : {0.0f, 30.0f}) {
        PieGeometry g;
        g.center = {100.0f, 80.0f};
        g.outer_radius = 60.0f;
        g.inner_radius = inner;
        std::array<float, 3> v{1.0f, 3.0f, 0.2f};
        std::array<PieSlice, 3> s;
        compute_pie_slices(v, g, s);
        path::Path p;
        for (const auto& slice : s) {
            build_pie_slice_path(g, slice, p);
            const double sweep = std::fabs(slice.end - slice.start);
            const double want = 0.5 * sweep * (60.0 * 60.0 - double(inner) * inner);
            const Flat f = flatten(g, p);
            ok &= expect(near(f.area, want, want * 2e-3 + 0.5), "sector area matches");
            ok &= expect(f.max_radius_error < 0.05, "arcs hug the radius");
        }
        // A full-circle slice: one slice, ring or disc.
        std::array<float, 1> one{1.0f};
        std::array<PieSlice, 1> full;
        compute_pie_slices(one, g, full);
        build_pie_slice_path(g, full[0], p);
        const double want = 3.14159265358979 * (60.0 * 60.0 - double(inner) * inner);
        ok &= expect(near(flatten(g, p).area, want, want * 2e-3), "full circle area");
        ok &= expect(p.fill_rule == path::FillRule::even_odd, "even-odd fill");
    }
    return ok;
}

bool empty_slice_empty_path() {
    PieGeometry g;
    PieSlice zero;
    path::Path p;
    p.segments.push_back({});
    build_pie_slice_path(g, zero, p);
    return expect(p.segments.empty(), "zero sweep leaves the path empty");
}

bool hit_test() {
    PieGeometry g;
    g.center = {50.0f, 50.0f};
    g.outer_radius = 40.0f;
    g.inner_radius = 10.0f;
    g.gap = 0.05f;
    std::array<float, 2> v{1.0f, 3.0f};
    std::array<PieSlice, 2> s;
    compute_pie_slices(v, g, s);
    bool ok =
        expect(pie_slice_at(g, s, {60.0f, 30.0f}) == 0u, "top-right is slice 0 (first quarter)");
    ok &= expect(pie_slice_at(g, s, {30.0f, 60.0f}) == 1u, "bottom-left is slice 1");
    ok &= expect(!pie_slice_at(g, s, {50.0f, 50.0f}), "the hole hits nothing");
    ok &= expect(!pie_slice_at(g, s, {100.0f, 50.0f}), "outside hits nothing");
    ok &=
        expect(pie_slice_at(g, s, {50.0f, 11.0f}) == 1u || pie_slice_at(g, s, {50.0f, 11.0f}) == 0u,
               "the boundary belongs to a slice, gaps are not dead");
    PieGeometry ccw = g;
    ccw.clockwise = false;
    compute_pie_slices(v, ccw, s);
    ok &= expect(pie_slice_at(ccw, s, {40.0f, 30.0f}) == 0u,
                 "counter-clockwise first quarter is top-left");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok &= slices_follow_values();
    ok &= bad_values_count_as_zero();
    ok &= gap_trims_and_collapses();
    ok &= paths_match_analytic_area();
    ok &= empty_slice_empty_path();
    ok &= hit_test();
    std::puts(ok ? "chart-pie: ok" : "chart-pie: FAILED");
    return ok ? 0 : 1;
}
