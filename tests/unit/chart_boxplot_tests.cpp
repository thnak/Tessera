// SPDX-License-Identifier: MIT
// Box plot layout unit (docs/design/chart-matrix-types.md section 4): quartiles, whiskers and
// outliers from samples, given summaries, glyph geometry on a nice axis in both orientations.

#include "chart_anim_support.hpp"
#include "tessera/ui/chart/chart_boxplot.hpp"

#include <cmath>
#include <limits>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::rhi::Rect;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::near;

void test_summary() {
    const std::vector<double> v{1, 2, 3, 4, 5};
    const auto s = summarize_boxplot(v);
    expect(s && near(s->q1, 2) && near(s->median, 3) && near(s->q3, 4),
           "five samples give 2, 3, 4");
    expect(near(s->min, 1) && near(s->max, 5) && s->outliers.empty() && s->count == 5,
           "whiskers reach the extremes");
    const std::vector<double> even{1, 2, 3, 4};
    const auto e = summarize_boxplot(even);
    expect(near(e->median, 2.5) && near(e->q1, 1.75) && near(e->q3, 3.25),
           "linear interpolation on an even count");
    const std::vector<double> out{1, 2, 3, 4, 5, 6, 7, 8, 9, 40, -30};
    const auto o = summarize_boxplot(out);
    expect(o && o->outliers.size() == 2 && near(o->outliers[0], -30) && near(o->outliers[1], 40),
           "samples beyond 1.5 IQR are outliers, ascending");
    expect(near(o->max, 9) && near(o->min, 1),
           "whiskers stop at the last sample inside the fences");
    const auto wide = summarize_boxplot(out, 100.0);
    expect(wide->outliers.empty() && near(wide->max, 40), "a larger k keeps them");
    const std::vector<double> one{7};
    const auto s1 = summarize_boxplot(one);
    expect(s1 && near(s1->q1, 7) && near(s1->median, 7) && near(s1->max, 7),
           "one sample is a flat box");
    const std::vector<double> nan{std::nan(""), 3, std::numeric_limits<double>::infinity()};
    expect(summarize_boxplot(nan)->count == 1, "non-finite samples are ignored");
    expect(!summarize_boxplot(std::vector<double>{}), "no samples, no summary");
    BoxPlotSummary bad;
    bad.min = 5;
    bad.q1 = 1;
    expect(!boxplot_summary_valid(bad) && boxplot_summary_valid(*s), "summary validation");
}

BoxPlotOptions opts(bool horizontal) {
    BoxPlotOptions o;
    o.area = Rect{50, 10, 300, 200};
    o.horizontal = horizontal;
    return o;
}

std::vector<BoxPlotGroup> groups() {
    BoxPlotGroup a;
    a.name = "A";
    a.samples = {1, 2, 3, 4, 5, 6, 7, 8, 9, 40};
    BoxPlotGroup b;
    b.name = "B";
    BoxPlotSummary s;
    s.min = 10;
    s.q1 = 12;
    s.median = 15;
    s.q3 = 18;
    s.max = 30;
    s.outliers = {35};
    b.summary = s;
    BoxPlotGroup c;
    c.name = "empty";
    return {a, b, c};
}

void test_layout_vertical() {
    const BoxPlotLayout l = layout_boxplot(groups(), opts(false));
    expect(l.glyphs.size() == 2 && l.group_count == 3, "the empty group is skipped, its slot kept");
    expect(!l.diagnostics.empty() && l.diagnostics[0].path == "groups[2].samples",
           "the empty group is reported");
    expect(l.scale.min <= 1 && l.scale.max >= 40 && !l.ticks.empty(),
           "the axis covers the whiskers and outliers");
    const BoxPlotGlyph& g = l.glyphs[0];
    expect(near(g.center, 50 + 50) && near(g.width, 100 * 0.5),
           "the first slot is a third of the width");
    expect(g.p_min > g.p_q1 && g.p_q1 > g.p_median && g.p_median > g.p_q3 && g.p_q3 > g.p_max,
           "higher values are higher on screen");
    expect(near(g.box.y, g.p_q3) && near(g.box.height, g.p_q1 - g.p_q3) &&
               near(g.box.width, g.width),
           "the box spans q1 to q3");
    expect(g.p_outliers.size() == 1 && g.p_outliers[0] < g.p_max,
           "the outlier is beyond the whisker");
    expect(near(boxplot_value_to_pixel(l, l.scale.min), 210) &&
               near(boxplot_value_to_pixel(l, l.scale.max), 10),
           "the axis spans the area");
    expect(l.glyphs[1].group == 1 && near(l.glyphs[1].center, 50 + 150),
           "the second glyph keeps its slot");
    expect(boxplot_glyph_at(l, {100, 50}) == 0 && boxplot_glyph_at(l, {200, 50}) == 1 &&
               boxplot_glyph_at(l, {5, 5}) == kMatrixNone,
           "slot hit testing");
}

void test_layout_horizontal_and_forced() {
    const BoxPlotLayout l = layout_boxplot(groups(), opts(true));
    const BoxPlotGlyph& g = l.glyphs[0];
    expect(l.horizontal && g.p_min < g.p_q1 && g.p_q3 < g.p_max, "values grow to the right");
    expect(near(g.center, 10 + 200.0 / 6.0) && near(g.box.height, g.width),
           "groups stack down the y axis");
    BoxPlotOptions o = opts(false);
    o.min = 0;
    o.max = 50;
    o.tick_amount = 6;
    const BoxPlotLayout f = layout_boxplot(groups(), o);
    expect(near(f.scale.min, 0) && near(f.scale.max, 50) && f.ticks.size() == 6 &&
               near(f.ticks[1], 10) && near(f.ticks.back(), 50),
           "forced bounds are kept and divided evenly");
    o.min = 60;
    const BoxPlotLayout sw = layout_boxplot(groups(), o);
    expect(near(sw.scale.min, 50) && near(sw.scale.max, 60) && !sw.diagnostics.empty(),
           "an inverted forced range is swapped");
    BoxPlotGroup bad;
    BoxPlotSummary s;
    s.min = 9;
    s.q1 = 1;
    bad.summary = s;
    expect(layout_boxplot({bad}, opts(false)).glyphs.empty(),
           "an invalid given summary is skipped");
    expect(layout_boxplot({}, opts(false)).glyphs.empty(), "no groups, no glyphs");
}

} // namespace

int main() {
    test_summary();
    test_layout_vertical();
    test_layout_horizontal_and_forced();
    return finish("chart_boxplot");
}
