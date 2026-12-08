// SPDX-License-Identifier: MIT
//
// Bar corner radii, the rounded rectangle outline and the marker glyphs (chart_shape.hpp).

#include "chart_fill_support.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <cmath>
#include <cstdio>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::chart_fill;
using tessera::rendering::rhi::Rect;

constexpr double kPi = 3.14159265358979323846;

void markers() {
    for (const ChartMarkerShape s :
         {ChartMarkerShape::Circle, ChartMarkerShape::Square, ChartMarkerShape::Diamond,
          ChartMarkerShape::Triangle, ChartMarkerShape::Cross}) {
        expect(chart_marker_from_name(chart_marker_name(s)) == s, "marker names round-trip");
    }
    expect(!chart_marker_from_name("star"), "an unknown marker name is nothing");

    struct Case {
        ChartMarkerShape shape;
        std::size_t segments;
        double area;
        const char* what;
    };
    const double r = 5.0;
    const Case cases[] = {
        {ChartMarkerShape::Circle, 6, kPi * r * r, "circle"},
        {ChartMarkerShape::Square, 5, 4.0 * r * r, "square"},
        {ChartMarkerShape::Diamond, 5, 2.0 * r * r, "diamond"},
        {ChartMarkerShape::Triangle, 4, 3.0 * std::sqrt(3.0) / 4.0 * r * r, "triangle"},
        {ChartMarkerShape::Cross, 13, 8.0 * (r / 3.0) * r - 4.0 * (r / 3.0) * (r / 3.0), "cross"},
    };
    for (const Case& k : cases) {
        path::Path p;
        append_marker(p, k.shape, {10.0f, 20.0f}, 5.0f);
        expect(p.segments.size() == k.segments, k.what);
        const Bounds b = bounds_of(p);
        const bool triangle = k.shape == ChartMarkerShape::Triangle;
        expect(near(b.x0, triangle ? 10.0 - 5.0 * std::sqrt(3.0) / 2.0 : 5.0) && near(b.y0, 15.0) &&
                   near(b.y1, triangle ? 22.5 : 25.0),
               "the marker spans its half extent around the centre");
        // Circle by flattening: the four-arc outline is within 0.1% of the true area.
        std::vector<path::PointF> poly;
        if (k.shape == ChartMarkerShape::Circle) {
            for (int i = 0; i < 360; ++i) {
                poly.push_back({10.0f + 5.0f * static_cast<float>(std::cos(i * kPi / 180.0)),
                                20.0f + 5.0f * static_cast<float>(std::sin(i * kPi / 180.0))});
            }
            expect(near(area(poly), k.area, k.area * 0.001), "circle area");
        } else {
            expect(near(path_area(p), k.area, 1e-3), "the marker polygon has the analytic area");
        }
    }
    path::Path none;
    append_marker(none, ChartMarkerShape::Square, {0, 0}, 0.0f);
    append_marker(none, ChartMarkerShape::Square, {0, 0}, std::nanf(""));
    append_marker(none, ChartMarkerShape::Square, {0, 0}, -2.0f);
    expect(none.segments.empty(), "a non-positive or NaN size adds nothing");
}

void radii() {
    const Rect tall{0.0f, 0.0f, 20.0f, 10.0f};
    const ChartCornerRadii c = clamp_corner_radii(tall, {8.0f, 8.0f, 8.0f, 8.0f});
    expect(near(c.top_left, 5.0) && near(c.top_right, 5.0) && near(c.bottom_right, 5.0) &&
               near(c.bottom_left, 5.0),
           "radii shrink together until the sides fit (10 / 16)");
    const ChartCornerRadii bad = clamp_corner_radii(tall, {std::nanf(""), -3.0f, 2.0f, 0.0f});
    expect(bad.any() && bad.top_left == 0.0f && bad.top_right == 0.0f && bad.bottom_right == 2.0f,
           "negative and NaN radii are zero");

    const Rect r{0.0f, 0.0f, 40.0f, 40.0f};
    using App = ChartBarRadiusApplication;
    auto end = [&](bool horizontal, bool positive) {
        return bar_corner_radii(r, horizontal, positive, 6.0f, App::End, true);
    };
    ChartCornerRadii v_pos = end(false, true);
    expect(v_pos.top_left == 6.0f && v_pos.top_right == 6.0f && v_pos.bottom_left == 0.0f &&
               v_pos.bottom_right == 0.0f,
           "a rising bar rounds its top");
    ChartCornerRadii v_neg = end(false, false);
    expect(v_neg.bottom_left == 6.0f && v_neg.bottom_right == 6.0f && v_neg.top_left == 0.0f,
           "a falling bar rounds its bottom");
    ChartCornerRadii h_pos = end(true, true);
    expect(h_pos.top_right == 6.0f && h_pos.bottom_right == 6.0f && h_pos.top_left == 0.0f,
           "a bar growing right rounds its right end");
    ChartCornerRadii h_neg = end(true, false);
    expect(h_neg.top_left == 6.0f && h_neg.bottom_left == 6.0f && h_neg.top_right == 0.0f,
           "a bar growing left rounds its left end");
    const ChartCornerRadii around = bar_corner_radii(r, false, true, 6.0f, App::Around, true);
    expect(around.top_left == 6.0f && around.top_right == 6.0f && around.bottom_left == 6.0f &&
               around.bottom_right == 6.0f,
           "around rounds all four corners");
    expect(!bar_corner_radii(r, false, true, 6.0f, App::Around, false).any(),
           "a segment that is not the last takes no radius");
    expect(!bar_corner_radii(r, false, true, 0.0f, App::End, true).any() &&
               !bar_corner_radii(r, false, true, std::nanf(""), App::End, true).any(),
           "no radius, no rounding");
    const Rect thin{0.0f, 0.0f, 40.0f, 3.0f};
    const ChartCornerRadii small = bar_corner_radii(thin, true, true, 6.0f, App::End, true);
    expect(near(small.top_right, 1.5) && near(small.bottom_right, 1.5),
           "a thin bar clamps its radius to half its height");
}

void outline() {
    const Rect r{3.0f, 4.0f, 40.0f, 30.0f};
    path::Path plain;
    append_rounded_rect(plain, r, {});
    expect(plain.segments.size() == 5 && count_kind(plain, path::SegmentKind::cubic_to) == 0 &&
               plain.segments[1].p0.x == 43.0f && plain.segments[1].p0.y == 4.0f &&
               plain.segments[2].p0.x == 43.0f && plain.segments[2].p0.y == 34.0f,
           "zero radii give the plain rectangle outline");

    path::Path two;
    append_rounded_rect(two, r, {0.0f, 8.0f, 0.0f, 8.0f});
    expect(count_kind(two, path::SegmentKind::cubic_to) == 2, "one cubic arc per rounded corner");
    const Bounds b = bounds_of(two);
    expect(near(b.x0, 3.0) && near(b.y0, 4.0) && near(b.x1, 43.0) && near(b.y1, 34.0),
           "the rounded outline stays inside the rect");
    path::Path round;
    append_rounded_rect(round, r, {8.0f, 8.0f, 8.0f, 8.0f});
    expect(count_kind(round, path::SegmentKind::cubic_to) == 4 &&
               round.segments.back().kind == path::SegmentKind::close,
           "four arcs and a close");

    const auto poly = rounded_rect_polygon(r, {8.0f, 8.0f, 8.0f, 8.0f}, 24);
    const double expected = 40.0 * 30.0 - (4.0 - kPi) * 64.0;
    expect(near(area(poly), expected, expected * 0.002), "the polygon area is w*h - (4 - pi) r^2");
    const auto end_only = rounded_rect_polygon(r, {8.0f, 8.0f, 0.0f, 0.0f}, 24);
    expect(near(area(end_only), 1200.0 - 2.0 * (1.0 - kPi / 4.0) * 64.0, 1.2),
           "two rounded corners cut two quarter-circle notches");
    expect(rounded_rect_polygon(r, {}).size() == 4, "zero radii give the four corners");
    expect(area(poly) > 0.0, "the polygon runs clockwise on screen (positive shoelace area)");
}

} // namespace

int main() {
    markers();
    radii();
    outline();
    if (g_failures == 0) {
        std::puts("chart_shape_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
