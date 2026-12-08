// SPDX-License-Identifier: MIT
//
// The polar chart group (docs/design/chart-polar.md), drawing units: arc and ring geometry against
// analytic areas, shapes per type, hover and focus, fills and storage reuse.
//

#include "chart_polar_support.hpp"
#include "tessera/ui/chart/chart_curve.hpp"
#include "tessera/ui/chart/chart_polar_draw.hpp"

namespace {

using namespace tessera::test::chart_polar;

double polyline_area(const rp::Path& p, int steps = 24) {
    double total = 0.0;
    for (const auto& poly : flatten_segments(p.segments, steps)) {
        if (poly.size() >= 3) {
            total += std::fabs(fill::area(poly));
        }
    }
    return total;
}

void arcs() {
    rp::Path ring;
    append_ring_segment(ring, {50.0f, 50.0f}, 20.0f, 40.0f, 0.0f, static_cast<float>(kPi), false);
    expect(near(polyline_area(ring), 0.5 * (1600.0 - 400.0) * kPi,
                0.5 * (1600.0 - 400.0) * kPi * 0.005),
           "a half ring has the analytic area");
    rp::Path sector;
    append_ring_segment(sector, {0.0f, 0.0f}, 0.0f, 30.0f, 0.0f, 1.0f, false);
    expect(near(polyline_area(sector), 0.5 * 900.0 * 1.0, 0.5 * 900.0 * 0.005),
           "a sector has the analytic area");

    rp::Path full;
    append_ring_segment(full, {0.0f, 0.0f}, 10.0f, 30.0f, 0.0f, 6.3f, true);
    expect(full.fill_rule == rp::FillRule::even_odd &&
               fill::count_kind(full, rp::SegmentKind::move_to) == 2,
           "a full turn is an even-odd ring and ignores the caps");
    rp::Path disc;
    append_ring_segment(disc, {0.0f, 0.0f}, 0.0f, 30.0f, 0.0f, 6.3f, false);
    expect(disc.fill_rule == rp::FillRule::non_zero &&
               fill::count_kind(disc, rp::SegmentKind::move_to) == 1,
           "a full turn without a hole is one disc");

    rp::Path round;
    append_ring_segment(round, {0.0f, 0.0f}, 20.0f, 40.0f, 0.0f, 3.0f, true);
    const double h = 10.0;
    const double d = h / 30.0;
    const double expected = 0.5 * (1600.0 - 400.0) * (3.0 - 2.0 * d) + kPi * h * h;
    expect(near(polyline_area(round), expected, expected * 0.01),
           "round caps add a half disc at each end");
    const fill::Bounds b = fill::bounds_of(round);
    expect(b.x1 >= 39.0f, "the cap tip at angle 0 reaches the outer radius midpoint on the axis");
    rp::Path blunt;
    append_ring_segment(blunt, {0.0f, 0.0f}, 20.0f, 40.0f, 0.0f, 0.2f, true);
    rp::Path plain;
    append_ring_segment(plain, {0.0f, 0.0f}, 20.0f, 40.0f, 0.0f, 0.2f, false);
    expect(blunt.segments.size() == plain.segments.size(),
           "a segment shorter than its thickness stays square");
    rp::Path none;
    append_ring_segment(none, {0.0f, 0.0f}, 0.0f, 0.0f, 0.0f, 1.0f, false);
    append_arc(none, {0.0f, 0.0f}, 5.0f, 1.0f, 1.0f);
    expect(none.segments.empty(), "empty input draws nothing");
    const std::vector<rp::PointF> poly =
        ring_segment_polygon({{0.0f, 0.0f}, 10.0f, 20.0f, 0.0f, 1.5f});
    expect(poly.size() > 8 && std::fabs(fill::area(poly)) > 0.0, "the polygon form has area");
}

std::size_t count_fills(const PolarShapes& s) {
    return static_cast<std::size_t>(std::ranges::count_if(
        s.shapes(), [](const rp::PathShape& p) { return p.paint.fill.has_value(); }));
}

void shapes() {
    ChartSpec s = make(ChartType::RadialBar, {{80, 50, 20}});
    const OptionsChartPalette pal = options_chart_palette(s.options);
    PolarLayout l = layout_polar(s, params());
    PolarShapes out;
    build_polar_shapes(out, s, pal, l, l.marks, std::nullopt, 1.0f);
    expect(out.size() == 6, "three tracks and three rings");
    expect(out.shapes()[3].paint.fill->r == pal.series[0].r &&
               out.shapes()[4].paint.fill->g == pal.series[1].g,
           "rings take the palette colours by point");
    expect(out.shapes()[0].paint.fill->a < 80, "a track is faint");
    const rp::PathSegment* first = out.shapes()[3].path.segments.data();
    build_polar_shapes(out, s, pal, l, l.marks, std::nullopt, 1.0f);
    expect(out.shapes()[3].path.segments.data() == first,
           "a second build reuses the shape storage");

    std::vector<PolarMark> hovered = l.marks;
    hovered[0].emphasis = 1.0f;
    build_polar_shapes(out, s, pal, l, hovered, std::nullopt, 1.0f);
    const fill::Bounds grown = fill::bounds_of(out.shapes()[3].path);
    build_polar_shapes(out, s, pal, l, l.marks, std::nullopt, 1.0f);
    const fill::Bounds plain = fill::bounds_of(out.shapes()[3].path);
    expect(grown.x1 - grown.x0 > plain.x1 - plain.x0 + 2.0f, "hover grows the ring");
    expect(out.shapes()[4].paint.fill->a == 255, "without hover nothing dims");
    build_polar_shapes(out, s, pal, l, hovered, std::nullopt, 1.0f);
    expect(out.shapes()[4].paint.fill->a < 200, "the others dim while one is emphasised");

    build_polar_shapes(out, s, pal, l, l.marks, 1u, 1.0f);
    expect(out.size() == 7 && out.shapes()[6].paint.stroke.has_value() &&
               !out.shapes()[6].paint.fill.has_value(),
           "the focused mark gets an outline");

    s.options.fill.type = ChartFillType::Pattern;
    build_polar_shapes(out, s, pal, l, l.marks, std::nullopt, 1.0f);
    expect(out.size() > 8 && count_fills(out) >= 6, "a pattern hatches the rings");
    s.options.fill.type = ChartFillType::Gradient;
    build_polar_shapes(out, s, pal, l, l.marks, std::nullopt, 1.0f);
    expect(out.size() > 12, "a gradient steps each ring into bands");
    s.options.fill.type = ChartFillType::Solid;
    s.options.fill.opacity = 0.5f;
    build_polar_shapes(out, s, pal, l, l.marks, std::nullopt, 1.0f);
    expect(out.shapes()[3].paint.fill->a == 128, "fill.opacity applies");

    // Every type draws, with and without hidden items.
    for (const ChartType t : {ChartType::Gauge, ChartType::PolarArea, ChartType::Radar,
                              ChartType::Funnel, ChartType::Pyramid}) {
        ChartSpec c =
            make(t, t == ChartType::Gauge
                        ? std::vector<std::vector<double>>{{60}}
                        : std::vector<std::vector<double>>{{10, 30, 20, 40}, {20, 10, 40, 30}});
        c.options.markers.size = 3.0f;
        const PolarLayout cl = layout_polar(c, params());
        const OptionsChartPalette cp = options_chart_palette(c.options);
        build_polar_shapes(out, c, cp, cl, cl.marks, 0u, 1.0f);
        expect(out.size() > 0 && !cl.marks.empty(), "the type draws shapes");
        for (const ChartFillType ft : {ChartFillType::Gradient, ChartFillType::Pattern}) {
            c.options.fill.type = ft;
            build_polar_shapes(out, c, cp, cl, cl.marks, std::nullopt, 1.0f);
            expect(out.size() > 0, "every fill type draws");
        }
    }
    ChartSpec radar = make(ChartType::Radar, {{10, 20, 30}, {30, 20, 10}});
    const PolarLayout rl = layout_polar(radar, params());
    const OptionsChartPalette rp_ = options_chart_palette(radar.options);
    build_polar_shapes(out, radar, rp_, rl, rl.marks, std::nullopt, 1.0f);
    const std::size_t solid_count = out.size();
    radar.options.fill.type = ChartFillType::Pattern;
    build_polar_shapes(out, radar, rp_, rl, rl.marks, std::nullopt, 1.0f);
    expect(out.size() == solid_count, "a radar polygon takes no pattern (drawn solid)");
    radar.options.polar.filled = false;
    build_polar_shapes(out, radar, rp_, rl, rl.marks, std::nullopt, 1.0f);
    expect(out.size() < solid_count, "lines only skips the polygon fill");
    radar.options.stroke.dash_array = {4.0f, 3.0f};
    build_polar_shapes(out, radar, rp_, rl, rl.marks, std::nullopt, 1.0f);
    expect(out.size() > 0, "a dashed radar outline draws");

    const ChartSpec g = [] {
        ChartSpec c = make(ChartType::Gauge, {{90}});
        c.options.polar.thresholds = {{50.0, {1, 2, 3, 255}}, {100.0, {9, 8, 7, 255}}};
        return c;
    }();
    const PolarLayout gl = layout_polar(g, params());
    expect(polar_mark_color(g, options_chart_palette(g.options), gl.marks[0]).r == 9,
           "a threshold colour wins");
}

} // namespace

int main() {
    arcs();
    shapes();
    return finish("chart_polar_draw");
}
