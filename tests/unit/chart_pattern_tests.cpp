// SPDX-License-Identifier: MIT
//
// Pattern hatch geometry (chart_pattern.hpp): lines clipped exactly to a rectangle, a rounded
// outline and a sector, squares and circles, anchoring and bounds.

#include "chart_fill_support.hpp"
#include "tessera/ui/chart/chart_pattern.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <cmath>
#include <cstdio>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::chart_fill;
using tessera::rendering::rhi::Rect;

constexpr double kPi = 3.14159265358979323846;

double length(const ChartHatchLine& l) {
    return std::hypot(static_cast<double>(l.b.x) - l.a.x, static_cast<double>(l.b.y) - l.a.y);
}

// Sum of line lengths times the spacing across the lines: the area they sample.
double sampled_area(const ChartHatch& h, double spacing) {
    double total = 0.0;
    for (const ChartHatchLine& l : h.lines) {
        total += length(l);
    }
    return total * spacing;
}

void names() {
    for (const ChartPatternKind k :
         {ChartPatternKind::VerticalLines, ChartPatternKind::HorizontalLines,
          ChartPatternKind::SlantedLines, ChartPatternKind::Squares, ChartPatternKind::Circles}) {
        expect(chart_pattern_from_name(chart_pattern_name(k)) == k, "pattern names round-trip");
    }
    expect(!chart_pattern_from_name("dots"), "an unknown pattern name is nothing");
}

void vertical_and_horizontal() {
    const Rect r{10.0f, 20.0f, 60.0f, 40.0f};
    ChartPatternStyle style;
    style.kind = ChartPatternKind::VerticalLines;
    style.spacing = 6.0f;
    const ChartHatch v = hatch_rect(r, style, {0.0f, 0.0f});
    expect(v.lines.size() == 10, "vertical lines at 12, 18, ..., 66");
    bool exact = !v.lines.empty();
    for (const ChartHatchLine& l : v.lines) {
        exact = exact && l.a.x == l.b.x && near(l.a.y, 20.0) && near(l.b.y, 60.0) &&
                std::fmod(l.a.x, 6.0f) == 0.0f;
    }
    expect(exact, "each vertical line spans the rect top to bottom on a multiple of the spacing");
    expect(near(v.lines.front().a.x, 12.0) && near(v.lines.back().a.x, 66.0), "first and last x");

    style.kind = ChartPatternKind::HorizontalLines;
    const ChartHatch h = hatch_rect(r, style, {0.0f, 0.0f});
    expect(h.lines.size() == 6, "horizontal lines at 24, 30, ..., 54");
    expect(near(h.lines.front().a.x, 10.0) && near(h.lines.front().b.x, 70.0) &&
               near(h.lines.front().a.y, 24.0),
           "a horizontal line spans left to right");

    style.kind = ChartPatternKind::VerticalLines;
    const ChartHatch shifted = hatch_rect(r, style, {1.0f, 0.0f});
    expect(near(shifted.lines.front().a.x, 13.0), "the pattern is anchored at the origin");
    const ChartHatch same = hatch_rect({10.0f + 6.0f, 20.0f, 60.0f, 40.0f}, style, {0.0f, 0.0f});
    expect(near(same.lines.front().a.x, 18.0), "equal origins line up across bars");
}

void slanted() {
    const Rect r{5.0f, 5.0f, 80.0f, 50.0f};
    ChartPatternStyle style;
    style.kind = ChartPatternKind::SlantedLines;
    style.spacing = 5.0f;
    const ChartHatch h = hatch_rect(r, style, {0.0f, 0.0f});
    bool inside = !h.lines.empty();
    bool on_family = true;
    const double step = 5.0 * std::sqrt(2.0);
    for (const ChartHatchLine& l : h.lines) {
        for (const auto p : {l.a, l.b}) {
            inside = inside && p.x >= 5.0f - 1e-3f && p.x <= 85.0f + 1e-3f && p.y >= 5.0f - 1e-3f &&
                     p.y <= 55.0f + 1e-3f;
        }
        const double c = (static_cast<double>(l.a.x) + l.a.y) / step;
        on_family =
            on_family && near(c, std::round(c), 1e-3) &&
            near(static_cast<double>(l.a.x) + l.a.y, static_cast<double>(l.b.x) + l.b.y, 1e-3);
    }
    expect(inside, "every slanted endpoint lies in the rect");
    expect(on_family, "every slanted line is x + y = k * spacing * sqrt(2)");
    expect(near(sampled_area(h, 5.0), 4000.0, 4000.0 * 0.02),
           "the slanted lines sample the rect area to within 2%");
}

void bounds_and_degenerate() {
    ChartPatternStyle style;
    style.spacing = 0.1f; // clamped to the minimum
    const ChartHatch fine = hatch_rect({0.0f, 0.0f, 60.0f, 20.0f}, style, {0.0f, 0.0f});
    expect(!fine.lines.empty() && fine.lines.size() < 100, "a tiny spacing clamps to the minimum");
    style.spacing = std::nanf("");
    expect(!hatch_rect({0.0f, 0.0f, 60.0f, 20.0f}, style, {0.0f, 0.0f}).lines.empty(),
           "a NaN spacing falls back to a default");
    style.spacing = 2.0f;
    const ChartHatch huge = hatch_rect({0.0f, 0.0f, 1e7f, 1e7f}, style, {0.0f, 0.0f});
    expect(huge.lines.size() <= kMaxHatchElements, "a huge rect stays bounded");
    expect(hatch_rect({0.0f, 0.0f, 0.0f, 20.0f}, style, {0.0f, 0.0f}).lines.empty(),
           "an empty rect has no hatch");
    expect(hatch_rect({0.0f, 0.0f, 20.0f, 20.0f}, style, {std::nanf(""), 0.0f}).lines.empty(),
           "a NaN origin has no hatch");
    style.kind = ChartPatternKind::Squares;
    const ChartHatch cells = hatch_rect({0.0f, 0.0f, 1e7f, 1e7f}, style, {0.0f, 0.0f});
    expect(cells.polygons.size() <= kMaxHatchElements, "squares stay bounded too");
}

void squares_and_circles() {
    ChartPatternStyle style;
    style.kind = ChartPatternKind::Squares;
    style.spacing = 10.0f; // squares of 5
    const ChartHatch inside = hatch_rect({0.0f, 0.0f, 30.0f, 30.0f}, style, {0.0f, 0.0f});
    expect(inside.polygons.size() == 9, "nine squares fit a 30 x 30 rect");
    bool areas = true;
    for (const auto& poly : inside.polygons) {
        areas = areas && near(area(poly), 25.0, 1e-3);
    }
    expect(areas, "whole squares have area 25");
    const ChartHatch clipped = hatch_rect({0.0f, 0.0f, 27.0f, 30.0f}, style, {0.0f, 0.0f});
    double smallest = 1e9;
    for (const auto& poly : clipped.polygons) {
        smallest = std::min(smallest, area(poly));
    }
    expect(clipped.polygons.size() == 9 && near(smallest, 4.5 * 5.0, 1e-3),
           "a square cut by the rect edge is clipped exactly (4.5 x 5)");
    const ChartHatch none = hatch_rect({28.0f, 0.0f, 4.0f, 30.0f}, style, {0.0f, 0.0f});
    expect(none.polygons.empty(), "squares wholly outside the rect are dropped");

    style.kind = ChartPatternKind::Circles;
    const ChartHatch dots = hatch_rect({0.0f, 0.0f, 30.0f, 30.0f}, style, {0.0f, 0.0f});
    bool dot_areas = dots.polygons.size() == 9;
    for (const auto& poly : dots.polygons) {
        const Bounds b = [&] {
            Bounds bb;
            for (const auto p : poly) {
                bb.add(p);
            }
            return bb;
        }();
        dot_areas = dot_areas && near(area(poly), 8.0 * 6.25 * std::sin(kPi / 8.0), 1e-3) &&
                    b.x0 >= 0.0f && b.x1 <= 30.0f && b.y0 >= 0.0f && b.y1 <= 30.0f;
    }
    expect(dot_areas, "nine circles, each a 16-gon of radius 2.5 inside the rect");
    style.element_size = 8.0f;
    const ChartHatch big = hatch_rect({0.0f, 0.0f, 30.0f, 30.0f}, style, {0.0f, 0.0f});
    expect(big.polygons.size() == 9 &&
               near(area(big.polygons[4]), 8.0 * 16.0 * std::sin(kPi / 8.0), 1e-3),
           "element_size sets the circle diameter (a 16-gon of radius 4)");
}

void sector_lines() {
    ChartPatternStyle style;
    style.kind = ChartPatternKind::HorizontalLines;
    style.spacing = 2.0f;
    const path::PointF c{100.0f, 100.0f};
    struct Case {
        ChartSector sector;
        double expected;
        const char* what;
    };
    const double r = 50.0;
    const Case cases[] = {
        {{c, 0.0f, 50.0f, -1.5707964f, 0.0f}, kPi * r * r / 4.0, "a quarter pie"},
        {{c, 20.0f, 50.0f, 0.0f, 3.1415927f}, kPi / 2.0 * (r * r - 400.0), "a half donut"},
        {{c, 0.0f, 50.0f, 0.0f, 4.712389f}, 0.75 * kPi * r * r, "a three-quarter pie (sweep > pi)"},
        {{c, 0.0f, 50.0f, 0.0f, 6.2831855f}, kPi * r * r, "the full disc"},
        {{c, 30.0f, 50.0f, 1.0f, 7.5f}, 0.0, "a ring with a sweep over 2 pi is a full ring"},
    };
    for (const Case& k : cases) {
        for (const ChartPatternKind kind :
             {ChartPatternKind::HorizontalLines, ChartPatternKind::VerticalLines,
              ChartPatternKind::SlantedLines}) {
            style.kind = kind;
            const ChartHatch h = hatch_sector(k.sector, style, {0.0f, 0.0f});
            bool contained = !h.lines.empty();
            for (const ChartHatchLine& l : h.lines) {
                contained =
                    contained && point_in_sector(k.sector, l.a) && point_in_sector(k.sector, l.b);
            }
            expect(contained, k.what);
            const double expected = k.expected > 0.0 ? k.expected : kPi * (r * r - 900.0);
            expect(near(sampled_area(h, 2.0), expected, expected * 0.04),
                   "the lines sample the sector area to within 4%");
        }
    }
}

void sector_elements_and_membership() {
    const ChartSector quarter{{100.0f, 100.0f}, 0.0f, 50.0f, -1.5707964f, 0.0f};
    expect(point_in_sector(quarter, {120.0f, 80.0f}), "up-right is in the top-right quarter");
    expect(!point_in_sector(quarter, {80.0f, 80.0f}), "up-left is not");
    expect(!point_in_sector(quarter, {120.0f, 120.0f}), "down-right is not");
    expect(!point_in_sector(quarter, {160.0f, 80.0f}), "beyond the radius is not");
    const ChartSector ring{{0.0f, 0.0f}, 20.0f, 40.0f, 0.0f, 6.3f};
    expect(!point_in_sector(ring, {5.0f, 0.0f}) && point_in_sector(ring, {30.0f, 0.0f}),
           "the hole is outside a ring");

    ChartPatternStyle style;
    style.kind = ChartPatternKind::Circles;
    style.spacing = 8.0f;
    const ChartHatch dots = hatch_sector(quarter, style, {0.0f, 0.0f});
    bool whole = !dots.polygons.empty();
    for (const auto& poly : dots.polygons) {
        for (const auto p : poly) {
            whole = whole && point_in_sector(quarter, p);
        }
    }
    expect(whole, "every circle in a sector lies wholly inside it");
    style.kind = ChartPatternKind::Squares;
    const ChartHatch squares = hatch_sector(ring, style, {0.0f, 0.0f});
    bool clear_of_hole = !squares.polygons.empty();
    for (const auto& poly : squares.polygons) {
        for (const auto p : poly) {
            clear_of_hole = clear_of_hole && point_in_sector(ring, p);
        }
    }
    expect(clear_of_hole, "no square touches the hole or the outside of a ring");
    expect(
        hatch_sector({{0.0f, 0.0f}, 0.0f, 0.0f, 0.0f, 1.0f}, style, {0.0f, 0.0f}).polygons.empty(),
        "a zero radius has no hatch");
}

void convex_outline() {
    const Rect r{0.0f, 0.0f, 40.0f, 40.0f};
    const ChartCornerRadii radii{10.0f, 10.0f, 10.0f, 10.0f};
    const std::vector<path::PointF> poly = rounded_rect_polygon(r, radii, 16);
    ChartPatternStyle style;
    style.kind = ChartPatternKind::VerticalLines;
    style.spacing = 2.0f;
    const ChartHatch h = hatch_convex(poly, style, {0.0f, 0.0f});
    expect(near(sampled_area(h, 2.0), area(poly), area(poly) * 0.03),
           "vertical lines sample a rounded outline's area");
    bool trimmed = false;
    for (const ChartHatchLine& l : h.lines) {
        trimmed = trimmed || (l.a.x < 4.0f && l.b.y - l.a.y < 39.0f);
    }
    expect(trimmed, "lines near a rounded corner are shorter than the full height");

    style.kind = ChartPatternKind::Circles;
    style.spacing = 6.0f;
    const ChartHatch dots = hatch_convex(poly, style, {0.0f, 0.0f});
    bool inside = !dots.polygons.empty();
    for (const auto& dot : dots.polygons) {
        inside = inside && area(dot) > 0.0;
    }
    expect(inside, "circles clip against the rounded outline");
    expect(hatch_convex(std::vector<path::PointF>{{0, 0}, {1, 1}}, style, {0, 0}).lines.empty(),
           "a polygon of two points has no hatch");
}

void shapes() {
    ChartPatternStyle style;
    style.kind = ChartPatternKind::VerticalLines;
    style.line_width = 2.5f;
    const ChartHatch lines = hatch_rect({0.0f, 0.0f, 30.0f, 10.0f}, style, {0.0f, 0.0f});
    const auto shapes = hatch_shapes(lines, {1, 2, 3, 255});
    expect(shapes.size() == 1 && shapes[0].paint.stroke && !shapes[0].paint.fill &&
               shapes[0].paint.stroke->width == 2.5f &&
               shapes[0].paint.stroke->cap == tessera::rendering::path::LineCap::butt &&
               shapes[0].path.segments.size() == lines.lines.size() * 2,
           "lines become one butt-capped stroke shape");
    style.kind = ChartPatternKind::Squares;
    const auto fills =
        hatch_shapes(hatch_rect({0.0f, 0.0f, 30.0f, 10.0f}, style, {0.0f, 0.0f}), {1, 2, 3, 255});
    expect(fills.size() == 1 && fills[0].paint.fill && !fills[0].paint.stroke,
           "squares become one fill shape");
    expect(hatch_shapes({}, {0, 0, 0, 255}).empty(), "an empty hatch adds no shape");
}

} // namespace

int main() {
    names();
    vertical_and_horizontal();
    slanted();
    bounds_and_degenerate();
    squares_and_circles();
    sector_lines();
    sector_elements_and_membership();
    convex_outline();
    shapes();
    if (g_failures == 0) {
        std::puts("chart_pattern_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
