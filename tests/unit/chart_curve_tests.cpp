// SPDX-License-Identifier: MIT
//
// Curve builders, dash splitting and the GPU stroke hook (chart_curve.hpp).

#include "chart_fill_support.hpp"
#include "tessera/ui/chart/chart_curve.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::chart_fill;
using path::PathSegment;
using path::PointF;
using path::SegmentKind;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

PointF cubic_at(PointF p0, const PathSegment& s, float t) {
    const float u = 1.0f - t;
    const float a = u * u * u;
    const float b = 3.0f * u * u * t;
    const float c = 3.0f * u * t * t;
    const float d = t * t * t;
    return {a * p0.x + b * s.p0.x + c * s.p1.x + d * s.p2.x,
            a * p0.y + b * s.p0.y + c * s.p1.y + d * s.p2.y};
}

PointF end_of(const PathSegment& s) {
    return s.kind == SegmentKind::cubic_to ? s.p2 : s.p0;
}

void straight_and_gaps() {
    const std::vector<PointF> pts{{0, 0}, {10, 5}, {20, 2}};
    const auto line = build_curve_path(pts, ChartCurve::Straight);
    expect(line.size() == 3 && line[0].kind == SegmentKind::move_to &&
               line[1].kind == SegmentKind::line_to && line[2].p0.x == 20.0f,
           "a straight line is a move and two line_to");

    const std::vector<PointF> gaps{{0, 0},  {10, 5}, {20, kNaN}, {30, 1},
                                   {40, 2}, {50, 3}, {kNaN, 9},  {70, 4}};
    const auto runs = build_curve_path(gaps, ChartCurve::Straight);
    expect(count_kind({runs, {}}, SegmentKind::move_to) == 2 && runs.size() == 2 + 1 + 2,
           "gaps split the line into runs; a single point draws no line");
    expect(build_curve_path({}, ChartCurve::Smooth).empty() &&
               build_curve_path(std::vector<PointF>{{1, 1}}, ChartCurve::Monotone).empty(),
           "no points or one point has no curve");
}

void smooth() {
    const std::vector<PointF> pts{{0, 0}, {10, 10}, {20, 0}};
    const auto curve = build_curve_path(pts, ChartCurve::Smooth);
    expect(curve.size() == 3 && curve[1].kind == SegmentKind::cubic_to &&
               end_of(curve[1]).x == 10.0f && end_of(curve[2]).x == 20.0f,
           "a smooth curve passes through every point");
    expect(near(curve[1].p0.x, 10.0 / 6.0) && near(curve[1].p0.y, 10.0 / 6.0) &&
               near(curve[1].p1.x, 10.0 - 20.0 / 6.0) && near(curve[1].p1.y, 10.0),
           "Catmull-Rom control points with the end points repeated");
    const auto two = build_curve_path(std::vector<PointF>{{0, 0}, {10, 10}}, ChartCurve::Smooth);
    expect(two.size() == 2 && two[1].kind == SegmentKind::line_to, "two points stay a line");

    // Overshoot of the plain spline, which the monotone curve removes.
    const std::vector<PointF> step{{0, 0}, {10, 0}, {20, 10}, {30, 10}, {40, 0}};
    auto extremes = [&](ChartCurve kind) {
        const auto c = build_curve_path(step, kind);
        float lo = 1e9f;
        float hi = -1e9f;
        PointF prev = c[0].p0;
        for (std::size_t i = 1; i < c.size(); ++i) {
            for (int k = 0; k <= 20; ++k) {
                const PointF p = cubic_at(prev, c[i], static_cast<float>(k) / 20.0f);
                lo = std::min(lo, p.y);
                hi = std::max(hi, p.y);
            }
            prev = end_of(c[i]);
        }
        return std::pair{lo, hi};
    };
    const auto spline = extremes(ChartCurve::Smooth);
    expect(spline.first < -0.5f || spline.second > 10.5f, "the Catmull-Rom spline overshoots");
    const auto mono = extremes(ChartCurve::Monotone);
    expect(mono.first >= -1e-4f && mono.second <= 10.0001f, "the monotone curve never overshoots");
}

void monotone() {
    const std::vector<PointF> step{{0, 0}, {10, 0}, {20, 10}, {30, 10}, {40, 0}};
    const auto c = build_curve_path(step, ChartCurve::Monotone);
    expect(c.size() == 5 && c[1].p0.y == 0.0f && c[1].p1.y == 0.0f,
           "a flat interval has flat tangents");
    expect(c[3].p0.y == 10.0f && c[3].p1.y == 10.0f, "so does a flat top");
    // Each interval is monotone between its end y values.
    bool bounded = true;
    PointF prev = c[0].p0;
    for (std::size_t i = 1; i < c.size(); ++i) {
        const float lo = std::min(prev.y, end_of(c[i]).y);
        const float hi = std::max(prev.y, end_of(c[i]).y);
        for (int k = 0; k <= 20; ++k) {
            const float y = cubic_at(prev, c[i], static_cast<float>(k) / 20.0f).y;
            bounded = bounded && y >= lo - 1e-4f && y <= hi + 1e-4f;
        }
        prev = end_of(c[i]);
    }
    expect(bounded, "every interval stays between its end values");
    const std::vector<PointF> back{{0, 0}, {10, 5}, {10, 8}, {20, 2}};
    const auto fallback = build_curve_path(back, ChartCurve::Monotone);
    expect(count_kind({fallback, {}}, SegmentKind::cubic_to) == 0,
           "x that does not increase falls back to straight segments");
}

void stepline_and_area() {
    const std::vector<PointF> pts{{0, 0}, {10, 5}, {20, 2}};
    const auto s = build_curve_path(pts, ChartCurve::Stepline);
    expect(s.size() == 5 && s[1].p0.x == 10.0f && s[1].p0.y == 0.0f && s[2].p0.x == 10.0f &&
               s[2].p0.y == 5.0f && s[3].p0.x == 20.0f && s[3].p0.y == 5.0f && s[4].p0.y == 2.0f,
           "stepline holds each value, then jumps");

    const auto a = build_area_path(pts, ChartCurve::Straight, 30.0f);
    expect(a.size() == 6 && a[3].p0.x == 20.0f && a[3].p0.y == 30.0f && a[4].p0.x == 0.0f &&
               a[4].p0.y == 30.0f && a[5].kind == SegmentKind::close,
           "the area drops to the baseline, runs back to the first x and closes");
    path::Path as_path;
    as_path.segments = a;
    expect(near(path_area(as_path), 540.0, 1e-3), "the area under the line is 540");
    expect(build_area_path(std::vector<PointF>{{0, 0}}, ChartCurve::Smooth, 5.0f).empty(),
           "a single point has no area");
    const std::vector<PointF> gap{{0, 1}, {10, 2}, {20, kNaN}, {30, 3}, {40, 4}};
    expect(count_kind({build_area_path(gap, ChartCurve::Straight, 9.0f), {}}, SegmentKind::close) ==
               2,
           "each run is its own closed area");
}

void flatten() {
    const std::vector<PointF> pts{{0, 0}, {10, 10}, {20, 0}};
    const auto curve = build_curve_path(pts, ChartCurve::Smooth);
    const auto flat = flatten_segments(curve, 8);
    expect(flat.size() == 1 && flat[0].size() == 1 + 8 + 8, "each cubic becomes 8 chords");
    expect(flat[0].back().x == 20.0f && flat[0].back().y == 0.0f, "the end point is exact");
    const auto closed = flatten_segments(build_area_path(pts, ChartCurve::Straight, 5.0f));
    expect(closed.size() == 1 && closed[0].front().x == closed[0].back().x &&
               closed[0].front().y == closed[0].back().y,
           "a close repeats the first point");
}

void dashes() {
    const std::vector<float> pattern{4.0f, 2.0f};
    const auto spans = dash_spans(20.0f, pattern);
    expect(spans.size() == 4 && spans[0].from == 0.0f && spans[0].to == 4.0f &&
               spans[1].from == 6.0f && spans[1].to == 10.0f && spans[3].from == 18.0f &&
               spans[3].to == 20.0f,
           "4 on, 2 off along a line of 20");
    const auto shifted = dash_spans(20.0f, pattern, 1.0f);
    expect(shifted.size() == 4 && shifted[0].to == 3.0f && shifted[1].from == 5.0f &&
               shifted[3].from == 17.0f && shifted[3].to == 20.0f,
           "an offset starts part way into the pattern");
    const auto negative = dash_spans(20.0f, pattern, -1.0f);
    expect(negative[0].from == 1.0f && negative[0].to == 5.0f, "a negative offset starts in a gap");
    expect(dash_spans(20.0f, {}).size() == 1 && dash_spans(20.0f, {}).front().to == 20.0f,
           "no pattern is one solid span");
    expect(dash_spans(0.0f, pattern).empty(), "no length, no spans");
    const std::vector<float> tiny{0.01f, 0.01f};
    expect(dash_spans(1e6f, tiny).size() <= kMaxChartDashSpans, "the span count is bounded");
    const std::vector<float> zero_on{0.0f, 1e-9f};
    expect(dash_spans(10.0f, zero_on).empty() ||
               dash_spans(10.0f, zero_on).size() <= kMaxChartDashSpans,
           "a pattern with no on length terminates");
}

void polyline_dashes() {
    const std::vector<PointF> poly{{0, 0}, {10, 0}, {10, 10}};
    const std::vector<float> pattern{6.0f, 2.0f};
    const auto pieces = dash_polyline(poly, pattern);
    expect(pieces.size() == 3, "three on pieces along a 20 long L");
    expect(pieces[0].size() == 2 && pieces[0][1].x == 6.0f, "the first dash is straight");
    expect(pieces[1].size() == 3 && near(pieces[1][0].x, 8.0) && pieces[1][1].x == 10.0f &&
               pieces[1][1].y == 0.0f && near(pieces[1][2].y, 4.0),
           "the second dash turns the corner and keeps the vertex");
    expect(pieces[2].size() == 2 && near(pieces[2][0].y, 6.0) && near(pieces[2][1].y, 10.0),
           "the third dash ends at the end of the line");
    expect(dash_polyline(std::vector<PointF>{{0, 0}}, pattern).empty(), "one point has no dashes");
}

void patterns_and_gpu() {
    expect(chart_dash_pattern({}).empty(), "no entries is solid");
    const std::vector<float> odd{3.0f};
    expect(chart_dash_pattern(odd) == std::vector<float>({3.0f, 3.0f}), "an odd array repeats");
    const std::vector<float> negative{-1.0f, 2.0f};
    expect(chart_dash_pattern(negative).empty(), "a negative entry makes the pattern solid");
    const std::vector<float> many(12, 1.0f);
    expect(chart_dash_pattern(many).size() == path::kGpuMaxDashEntries,
           "at most eight entries are kept");
    const std::vector<float> zeros{0.0f, 0.0f};
    expect(chart_dash_pattern(zeros).empty(), "all zeros is solid");
    expect(chart_dash_array_valid(odd) && !chart_dash_array_valid(negative) &&
               !chart_dash_array_valid(many),
           "validity: finite, not negative, at most eight");

    const std::vector<PointF> poly{{0, 0}, {10, 0}, {10, 10}};
    const std::vector<float> dash{4.0f, 2.0f};
    const path::GpuPathShape g = chart_gpu_stroke(poly, 3.0f, {10, 20, 30, 255}, dash);
    expect(g.contours.size() == 8 && g.contours[2] == 10.0f && g.contours[4] == 10.0f &&
               g.half_width == 1.5f && g.open && g.dash == dash &&
               g.rgba == path::pack_rgba({10, 20, 30, 255}),
           "the GPU shape carries the centerline, half width and dash entries");
    expect(chart_gpu_stroke(poly, 1.0f, {0, 0, 0, 255}, {}).dash.empty(),
           "no dash array is a solid GPU stroke");
}

} // namespace

int main() {
    straight_and_gaps();
    smooth();
    monotone();
    stepline_and_area();
    flatten();
    dashes();
    polyline_dashes();
    patterns_and_gpu();
    if (g_failures == 0) {
        std::puts("chart_curve_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
