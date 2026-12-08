// SPDX-License-Identifier: MIT
//
// The polar chart group (docs/design/chart-polar.md), layout units: radialBar, gauge, polarArea,
// radar, funnel and pyramid layout, the hit model and the tween records.
//

#include "chart_polar_support.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <limits>

namespace {

using namespace tessera::test::chart_polar;

void radial_bar_layout() {
    ChartSpec s = make(ChartType::RadialBar, {{80, 50, 20}}, {"A", "B", "C"});
    const PolarLayout l = layout_polar(s, params());
    expect(l.marks.size() == 3 && l.tracks.size() == 3, "one ring and one track per value");
    expect(near(l.outer_radius, 98.0, 1e-3), "the outer radius fits the plot with a 2 px margin");
    expect(l.marks[0].r_out > l.marks[1].r_out && l.marks[1].r_out > l.marks[2].r_out,
           "the first value is the outermost ring");
    expect(l.marks[2].r_in >= l.inner_radius - 1e-3f && near(l.inner_radius, 98.0 * 0.3, 1e-3),
           "the hollow keeps its share of the radius");
    expect(near(l.marks[0].fraction, 0.8) && near(l.marks[2].fraction, 0.2),
           "fractions follow the 0 to 100 domain");
    expect(near(l.marks[0].a1 - l.marks[0].a0, 0.8 * 2.0 * kPi, 1e-4),
           "a ring sweeps its fraction of the full circle");
    expect(near(l.marks[0].a0, -kPi / 2, 1e-5), "rings start at 12 o'clock");
    const float pitch = l.marks[0].r_out - l.marks[1].r_out;
    expect(near(l.marks[0].r_out - l.marks[0].r_in, pitch * 0.75, 1e-3),
           "a ring takes its pitch less the gap");
    expect(l.tracks[0].sector.end_angle - l.tracks[0].sector.start_angle > 6.28f,
           "a track spans the whole dial");

    s.options.polar.start_angle = -90.0f;
    s.options.polar.end_angle = 90.0f;
    s.options.polar.min = 0.0;
    s.options.polar.max = 200.0;
    const PolarLayout half = layout_polar(s, params());
    expect(near(half.marks[0].a1 - half.marks[0].a0, 0.4 * kPi, 1e-4) &&
               near(half.marks[0].a0, -kPi, 1e-5),
           "a custom dial and domain scale the sweep");

    const bool hide[]{false, true, false};
    PolarLayoutParams p = params();
    p.hidden = hide;
    const PolarLayout hidden = layout_polar(s, p);
    expect(hidden.marks[1].hidden && hidden.marks[1].fraction == 0.0f &&
               hidden.marks[1].a1 == hidden.marks[1].a0 && hidden.visible_items == 2,
           "a hidden ring keeps its mark with zero sweep");

    s.series[0].data = {std::numeric_limits<double>::quiet_NaN(), 500.0, -20.0};
    const PolarLayout wild = layout_polar(s, params());
    expect(finite_marks(wild) && wild.marks[1].fraction == 1.0f && wild.marks[2].fraction == 0.0f,
           "gaps and out of range values clamp, nothing is NaN");
    expect(layout_polar(s, params(1.0f, 1.0f)).marks.empty(), "a plot with no extent has no marks");
    expect(layout_polar(make(ChartType::Bar, {{1, 2}}), params()).marks.empty(),
           "a non-polar type has no marks");
}

void gauge_layout() {
    ChartSpec s = make(ChartType::Gauge, {{72}});
    s.options.polar.thresholds = {
        {50.0, {70, 170, 120, 255}}, {80.0, {240, 170, 50, 255}}, {100.0, {220, 70, 80, 255}}};
    const PolarLayout l = layout_polar(s, params(240.0f, 200.0f));
    expect(l.marks.size() == 1 && l.marks[0].kind == PolarMarkKind::Arc, "one arc");
    expect(near(l.marks[0].fraction, 0.72) &&
               near(l.marks[0].a1 - l.marks[0].a0, 0.72 * 240.0 * kPi / 180.0, 1e-4),
           "the arc sweeps its share of the 240 degree dial");
    expect(l.tracks.size() == 3 && l.tracks[1].zone, "one track zone per threshold");
    expect(l.marks[0].has_color && l.marks[0].color.r == 240, "the arc takes its zone's colour");
    expect(near(l.tracks[1].sector.start_angle, l.start_angle + 0.5 * (l.end_angle - l.start_angle),
                1e-4),
           "zones tile the dial");
    ChartSpec full = s;
    full.series[0].data = {100.0};
    const PolarLayout fl = layout_polar(full, params(240.0f, 200.0f));
    const Rect fb = polar_mark_bounds(fl, fl.marks[0]);
    expect(fb.x >= -0.01f && fb.y >= -0.01f && fb.right() <= 240.01f && fb.bottom() <= 200.01f &&
               (fb.width > 235.0f || fb.height > 195.0f),
           "the dial fits its plot and fills it along one side");
    expect(near(l.inner_radius, l.outer_radius * 0.8, 1e-3),
           "the thickness is a share of the radius");

    s.options.polar.thresholds.clear();
    s.options.polar.start_angle = -90.0f;
    s.options.polar.end_angle = 90.0f;
    PolarLayoutParams p = params(240.0f, 140.0f);
    p.pad_y = 20.0f;
    const PolarLayout semi = layout_polar(s, p);
    expect(near(semi.start_angle, -kPi, 1e-5) && near(semi.end_angle, 0.0, 1e-5),
           "a semicircle dial runs from 9 to 3 o'clock");
    expect(semi.center.y > 70.0f && near(semi.center.y, 118.0f, 0.5),
           "a semicircle sits on the bottom of the plot above the range label pad");
    expect(semi.tracks.size() == 1 && !semi.tracks[0].zone, "no thresholds: one neutral track");
    expect(!has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_ANGLE"),
           "a semicircle is valid");
    s.series[0].data = {-5.0};
    expect(layout_polar(s, p).marks[0].fraction == 0.0f,
           "a value below the minimum clamps to empty");
}

void polar_area_layout() {
    const ChartSpec s = make(ChartType::PolarArea, {{10, 20, 40, 0}}, {"a", "b", "c", "d"});
    const PolarLayout l = layout_polar(s, params());
    expect(l.marks.size() == 4 && l.marks[0].kind == PolarMarkKind::Wedge, "one wedge per value");
    expect(near(l.domain_max, 40.0), "the radius domain is the nice scale of the data");
    expect(near(l.marks[2].r_out, l.outer_radius, 1e-3) &&
               near(l.marks[1].r_out, l.outer_radius * 0.5, 1e-3) &&
               near(l.marks[0].r_out, l.outer_radius * 0.25, 1e-3) && l.marks[3].r_out == 0.0f,
           "a wedge's radius follows its value");
    expect(near(l.marks[1].a0 - l.marks[0].a0, kPi / 2, 1e-5) &&
               near(l.marks[0].a1, l.marks[1].a0, 1e-5),
           "wedges share the circle equally and touch");
    expect(!l.grid_radii.empty() && l.grid_radii.size() == l.grid_values.size() &&
               near(l.grid_radii.back(), l.outer_radius, 1e-3),
           "rings at the nice ticks, the last at the edge");
    ChartSpec neg = s;
    neg.series[0].data = {-3, 5, 5};
    expect(layout_polar(neg, params()).marks[0].r_out == 0.0f, "a negative value draws no wedge");
}

void radar_layout() {
    ChartSpec s = make(ChartType::Radar, {{10, 20, 30, 40, 50}, {50, 40, 30, 20, 10}},
                       {"Speed", "Power", "Range", "Armor", "Cost"});
    const PolarLayout l = layout_polar(s, params());
    expect(l.spokes == 5 && l.series_count == 2 && l.marks.size() == 10,
           "a vertex per series and spoke");
    expect(near(l.spoke_angles[0], -kPi / 2, 1e-5) &&
               near(l.spoke_angles[1] - l.spoke_angles[0], 2.0 * kPi / 5.0, 1e-5),
           "the first spoke points up, the rest are evenly spaced");
    expect(near(l.domain_min, 0.0) && near(l.domain_max, 50.0),
           "the domain is the nice scale from zero");
    expect(near(l.marks[4].r_out, l.outer_radius, 1e-3) &&
               near(l.marks[0].r_out, l.outer_radius * 0.2, 1e-3),
           "a vertex's distance follows its value");
    expect(l.marks[5].series == 1 && l.marks[5].index == 0, "marks are series-major");
    expect(!l.grid_radii.empty() && near(l.grid_radii.back(), l.outer_radius, 1e-3), "grid rings");
    PolarLayoutParams p = params();
    p.pad_x = 30.0f;
    p.pad_y = 12.0f;
    expect(near(layout_polar(s, p).outer_radius, 70.0, 1e-3), "label pads shrink the ring");
    s.options.yaxis.min = 0.0;
    s.options.yaxis.max = 100.0;
    expect(near(layout_polar(s, params()).marks[4].fraction, 0.5), "a forced axis sets the domain");
    s.series[1].data = {1, 2};
    expect(finite_marks(layout_polar(s, params())), "a short series pads with the minimum");
    const bool hide[]{false, true};
    p = params();
    p.hidden = hide;
    expect(layout_polar(s, p).marks[5].r_out == 0.0f && layout_polar(s, p).visible_items == 1,
           "a hidden series collapses to the centre");
}

void stack_layout() {
    ChartSpec f = make(ChartType::Funnel, {{100, 60, 30}}, {"Visit", "Cart", "Buy"});
    f.options.polar.segment_gap = 4.0f;
    const PolarLayout l = layout_polar(f, params(200.0f, 120.0f));
    expect(l.marks.size() == 3 && l.marks[0].kind == PolarMarkKind::Segment, "a segment per value");
    expect(near(l.marks[0].rect.width, 196.0, 1e-3) &&
               near(l.marks[1].rect.width, 196.0 * 0.6, 1e-3),
           "a funnel's width follows its value");
    const float h = l.marks[0].rect.height;
    expect(near(l.marks[1].rect.height, h, 1e-3) &&
               near(l.marks[1].rect.y - l.marks[0].rect.y, h + 4.0f, 1e-3),
           "heights are equal and separated by the gap");
    expect(near(l.marks[2].rect.y + l.marks[2].rect.height, 118.0, 1e-3),
           "the stack fills the plot");
    expect(near(l.marks[0].bottom_half, l.marks[0].rect.width * 0.5, 1e-3), "bars are rectangles");
    expect(near(l.marks[0].rect.x + l.marks[0].rect.width * 0.5, 100.0, 1e-3), "centred");

    f.options.polar.funnel_style = ChartFunnelStyle::Trapezoids;
    const PolarLayout t = layout_polar(f, params(200.0f, 120.0f));
    expect(near(t.marks[0].bottom_half, t.marks[1].rect.width * 0.5, 1e-3),
           "a trapezoid ends where the next begins");
    expect(near(t.marks[2].bottom_half, t.marks[2].rect.width * 0.5 * 0.6, 1e-3),
           "the last one narrows to the neck");

    const ChartSpec py = make(ChartType::Pyramid, {{10, 30, 60}});
    const PolarLayout p = layout_polar(py, params(200.0f, 100.0f));
    expect(near(p.marks[0].rect.width, 0.0, 1e-3), "the apex is a point");
    expect(near(p.marks[0].rect.height + p.marks[1].rect.height + p.marks[2].rect.height + 6.0f,
                96.0, 1e-2) ||
               near(p.marks[0].rect.height + p.marks[1].rect.height + p.marks[2].rect.height,
                    96.0 - 6.0, 1e-2),
           "heights and gaps fill the plot");
    expect(p.marks[2].rect.height > p.marks[1].rect.height &&
               p.marks[1].rect.height > p.marks[0].rect.height,
           "a pyramid's heights follow the values");
    expect(near(p.marks[2].bottom_half, 98.0, 1e-3), "the base spans the plot");
    expect(p.marks[0].bottom_half <= p.marks[1].rect.width * 0.5 + 1e-3 &&
               near(p.marks[1].rect.width * 0.5 - p.marks[0].bottom_half, 98.0 * 3.0 / 96.0, 0.5),
           "edges follow the triangle: the gap widens the next top by one gap's slope");
    const bool hide[]{false, true, false};
    PolarLayoutParams hp = params(200.0f, 100.0f);
    hp.hidden = hide;
    const PolarLayout hl = layout_polar(py, hp);
    expect(hl.marks[1].rect.height == 0.0f && hl.marks[1].hidden && hl.visible_items == 2,
           "a hidden segment takes no height");
    expect(finite_marks(layout_polar(make(ChartType::Funnel, {{0, 0, 0}}), params())),
           "all zero is finite");
}

void hit_model() {
    const ChartSpec s = make(ChartType::RadialBar, {{80, 50}});
    const PolarLayout l = layout_polar(s, params());
    const rp::PointF top{l.center.x, l.center.y - 0.5f * (l.marks[0].r_in + l.marks[0].r_out)};
    expect(polar_hit(l, l.marks, top) == 0u, "a point on the outer ring's track hits it");
    const rp::PointF on_track{l.center.x - 0.5f * (l.marks[0].r_in + l.marks[0].r_out), l.center.y};
    expect(polar_hit(l, l.marks, on_track) == 0u,
           "the track beyond the value arc still hits (hover is generous)");
    expect(!polar_hit(l, l.marks, l.center).has_value(), "the hollow is a miss");
    expect(!polar_hit(l, l.marks, {1.0f, 1.0f}).has_value(), "outside is a miss");

    const PolarLayout w = layout_polar(make(ChartType::PolarArea, {{10, 20, 40, 5}}), params());
    const float mid = 0.5f * (w.marks[2].a0 + w.marks[2].a1);
    const rp::PointF in_c{w.center.x + 0.5f * w.marks[2].r_out * std::cos(mid),
                          w.center.y + 0.5f * w.marks[2].r_out * std::sin(mid)};
    expect(polar_hit(w, w.marks, in_c) == 2u, "a point inside a wedge hits it");
    const float mid0 = 0.5f * (w.marks[0].a0 + w.marks[0].a1);
    const rp::PointF out0{w.center.x + 0.9f * w.outer_radius * std::cos(mid0),
                          w.center.y + 0.9f * w.outer_radius * std::sin(mid0)};
    expect(!polar_hit(w, w.marks, out0).has_value(), "beyond a short wedge's radius is a miss");

    const PolarLayout f =
        layout_polar(make(ChartType::Funnel, {{100, 40}}), params(200.0f, 100.0f));
    expect(polar_hit(f, f.marks, f.marks[1].anchor) == 1u, "the anchor of a segment hits it");
    expect(!polar_hit(f, f.marks, {f.marks[1].rect.x - 5.0f, f.marks[1].anchor.y}).has_value(),
           "beside a narrow segment is a miss");

    const PolarLayout r =
        layout_polar(make(ChartType::Radar, {{10, 20, 30}, {30, 20, 10}}), params());
    expect(polar_hit(r, r.marks, {r.marks[4].anchor.x + 3.0f, r.marks[4].anchor.y}) == 4u,
           "a radar vertex is hit within its reach, the nearest one");
    expect(!polar_hit(r, r.marks, {r.center.x + 400.0f, r.center.y}).has_value(),
           "far away is a miss");
}

void records() {
    const ChartSpec s = make(ChartType::PolarArea, {{10, 20, 40}});
    const PolarLayout l = layout_polar(s, params());
    std::vector<ChartTweenRecord> recs = polar_records(l);
    expect(recs.size() == 3 && recs[1].key == options_chart_key(0, 1),
           "one record per mark, keyed by identity");
    expect(near(recs[2].radius, l.marks[2].r_out) && near(recs[2].start_angle, l.marks[2].a0),
           "wedge fields");
    recs[2].radius = 7.0f;
    recs[2].emphasis = 0.5f;
    recs[2].opacity = 0.25f;
    std::vector<PolarMark> out;
    apply_polar_records(l, recs, out);
    expect(out.size() == 3 && out[2].r_out == 7.0f && out[2].emphasis == 0.5f &&
               out[2].opacity == 0.25f,
           "a tween's output lands on a copy of the marks");
    expect(l.marks[2].r_out != 7.0f, "the layout itself is not touched");
    std::ranges::reverse(recs);
    apply_polar_records(l, recs, out);
    expect(out[2].r_out == 7.0f, "records match by key, not by position");

    const PolarLayout f = layout_polar(make(ChartType::Funnel, {{5, 3}}), params());
    const std::vector<ChartTweenRecord> fr = polar_records(f);
    expect(near(fr[0].rect.width, f.marks[0].rect.width) &&
               near(fr[0].radius, f.marks[0].bottom_half),
           "segment fields");
    expect(polar_baseline(f).axis == ChartGrowAxis::Horizontal &&
               near(polar_baseline(f).coord, f.center.x),
           "segments grow from the centre line");
}

} // namespace

int main() {
    radial_bar_layout();
    gauge_layout();
    polar_area_layout();
    radar_layout();
    stack_layout();
    hit_model();
    records();
    return finish("chart_polar");
}
