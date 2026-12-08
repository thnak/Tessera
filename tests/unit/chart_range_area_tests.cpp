// SPDX-License-Identifier: MIT
// Range area layout unit (docs/design/chart-matrix-types.md section 6): band points, gaps,
// polygons, curves and category lookup.

#include "chart_anim_support.hpp"
#include "chart_fill_support.hpp"
#include "tessera/ui/chart/chart_range_area.hpp"

#include <cmath>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::rhi::Rect;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::near;

RangeAreaData sample() {
    RangeAreaData d;
    d.categories = {"a", "b", "c", "d"};
    d.series = {{"temp", {10, 12, 8, 14}, {20, 24, 18, 30}, std::nullopt}};
    return d;
}

RangeAreaOptions options() {
    RangeAreaOptions o;
    o.area = Rect{40, 10, 300, 100};
    return o;
}

void test_points() {
    const RangeAreaLayout l = layout_range_area(sample(), options());
    expect(l.points.size() == 4 && l.categories == 4 && l.x.size() == 4, "one point per category");
    expect(near(l.x[0], 40) && near(l.x[3], 340) && near(l.x[1], 140), "categories span the area");
    expect(l.scale.min <= 8 && l.scale.max >= 30, "the axis covers every low and high");
    for (const RangeAreaPoint& p : l.points) {
        expect(p.y_high < p.y_low && p.y_low <= 110.01f && p.y_high >= 9.99f,
               "high is above low, inside the area");
    }
    expect(near(range_area_value_to_pixel(l, l.scale.min), 110) &&
               near(range_area_value_to_pixel(l, l.scale.max), 10),
           "value mapping");
    RangeAreaData swapped = sample();
    swapped.series[0].low[0] = 25;
    const RangeAreaLayout s = layout_range_area(swapped, options());
    expect(near(s.points[0].low, 20) && near(s.points[0].high, 25), "low and high are ordered");
    RangeAreaData one;
    one.series = {{"x", {1}, {2}, std::nullopt}};
    expect(near(layout_range_area(one, options()).x[0], 190),
           "a single category sits in the middle");
}

void test_gaps_and_polygons() {
    RangeAreaData d = sample();
    d.series[0].low[2] = std::nan("");
    const RangeAreaLayout l = layout_range_area(d, options());
    expect(l.points.size() == 3 && !l.diagnostics.empty() && l.diagnostics[0].code == kMatrixData,
           "a gap drops the point");
    const auto polys = range_area_polygons(l.points, ChartCurve::Straight);
    expect(polys.size() == 2, "a gap splits the band in two");
    expect(polys[0].size() == 4 && polys[1].size() == 2 * 1, "run 1 has two points, run 2 has one");
    const RangeAreaLayout full = layout_range_area(sample(), options());
    const auto one = range_area_polygons(full.points, ChartCurve::Straight);
    expect(one.size() == 1 && one[0].size() == 8, "one run: high edge then low edge back");
    const double a = std::fabs(tessera::test::chart_fill::area(one[0]));
    expect(a > 0.0, "the band has area");
    expect(one[0][0].y < one[0][7].y, "the first point is on the high edge");
    const auto smooth = range_area_polygons(full.points, ChartCurve::Smooth, 8);
    expect(smooth.size() == 1 && smooth[0].size() > 8,
           "a smooth curve is flattened to more points");
    const auto mid = range_area_midlines(full.points, ChartCurve::Straight);
    expect(mid.size() == 1 && mid[0].size() == 4 &&
               near(mid[0][0].y, (full.points[0].y_high + full.points[0].y_low) * 0.5f),
           "the midline is halfway");
    expect(range_area_category_at(full, 150) == 1 && range_area_category_at(full, 1000) == 3 &&
               range_area_category_at(RangeAreaLayout{}, 0) == kMatrixNone,
           "nearest category");
}

void test_forced() {
    RangeAreaOptions o = options();
    o.min = 0;
    o.max = 40;
    const RangeAreaLayout l = layout_range_area(sample(), o);
    expect(near(l.scale.min, 0) && near(l.scale.max, 40) && near(l.ticks.back(), 40),
           "forced bounds");
    o.min = 50;
    expect(!layout_range_area(sample(), o).diagnostics.empty(), "an inverted range is reported");
    RangeAreaData none;
    expect(layout_range_area(none, options()).points.empty(), "no series, no points");
}

} // namespace

int main() {
    test_points();
    test_gaps_and_polygons();
    test_forced();
    return finish("chart_range_area");
}
