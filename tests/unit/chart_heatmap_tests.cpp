// SPDX-License-Identifier: MIT
// Heatmap layout unit (docs/design/chart-matrix-types.md section 2): cell geometry, the sequential
// and range colour scales, no-data cells, forced extents, hit testing and diagnostics.

#include "chart_anim_support.hpp"
#include "tessera/ui/chart/chart_heatmap.hpp"

#include <cmath>
#include <limits>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::rhi::Rect;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::near;

HeatmapData sample() {
    HeatmapData d;
    d.rows = {"Mon", "Tue"};
    d.columns = {"9", "10", "11"};
    d.values = {{0, 5, 10}, {2.5, 7.5, 10}};
    return d;
}

void test_geometry() {
    const HeatmapLayout l = layout_heatmap(sample(), {}, Rect{10, 20, 300, 100}, 0.0f);
    expect(l.rows == 2 && l.columns == 3 && l.cells.size() == 6, "2 x 3 cells");
    expect(near(l.cells[0].rect.x, 10) && near(l.cells[0].rect.y, 20) &&
               near(l.cells[0].rect.width, 100) && near(l.cells[0].rect.height, 50),
           "the first cell is the top left tile of the grid");
    expect(near(l.cells[5].rect.right(), 310) && near(l.cells[5].rect.bottom(), 120),
           "the last cell ends at the grid corner");
    const HeatmapLayout g = layout_heatmap(sample(), {}, Rect{0, 0, 300, 100}, 4.0f);
    expect(near(g.cells[0].rect.width, 96) && near(g.cells[1].rect.x - g.cells[0].rect.right(), 4),
           "neighbours are gap apart");
    expect(l.diagnostics.empty(), "valid data has no diagnostic");
}

void test_sequential() {
    HeatmapScale s;
    s.low = {0, 0, 0, 255};
    s.high = {200, 100, 50, 255};
    const auto c0 = heatmap_color(s, 0, 0, 10);
    const auto c1 = heatmap_color(s, 10, 0, 10);
    const auto cm = heatmap_color(s, 5, 0, 10);
    expect(c0.r == 0 && c1.r == 200 && c1.g == 100 && c1.b == 50, "the ends are the scale colours");
    expect(cm.r == 100 && cm.g == 50 && cm.b == 25, "the middle is the mix");
    expect(heatmap_color(s, 99, 0, 10).r == 200 && heatmap_color(s, -5, 0, 10).r == 0,
           "values clamp to the ends");
    s.reverse = true;
    expect(heatmap_color(s, 0, 0, 10).r == 200, "reverse swaps the ends");
    s.reverse = false;
    expect(heatmap_color(s, 3, 7, 7).r == 100, "a flat extent reads as the middle");
    const auto nd = heatmap_color(s, std::nan(""), 0, 10);
    expect(nd.a == s.no_data.a && nd.r == s.no_data.r, "a non-finite value is the no-data colour");
    const HeatmapLayout l = layout_heatmap(sample(), s, Rect{0, 0, 300, 100}, 0.0f);
    expect(near(l.min, 0) && near(l.max, 10), "the extent is the data extent");
    expect(near(l.cells[1].t, 0.5f) && l.cells[2].color.r == 200, "t and colour follow the value");
    s.min = -10;
    s.max = 10;
    const HeatmapLayout f = layout_heatmap(sample(), s, Rect{0, 0, 300, 100}, 0.0f);
    expect(near(f.min, -10) && near(f.cells[0].t, 0.5f), "forced min and max set the extent");
    s.min = 20;
    s.max = 0;
    const HeatmapLayout sw = layout_heatmap(sample(), s, Rect{0, 0, 300, 100}, 0.0f);
    expect(near(sw.min, 0) && near(sw.max, 20) && !sw.diagnostics.empty() &&
               sw.diagnostics[0].code == kMatrixScale,
           "an inverted forced extent is swapped with a diagnostic");
}

void test_ranges() {
    HeatmapScale s;
    s.use_ranges = true;
    s.ranges = {{0, 3, {10, 200, 10, 255}, "low"},
                {3, 7, {250, 200, 0, 255}, "mid"},
                {7, 10, {250, 20, 20, 255}, "high"}};
    std::size_t range = 99;
    expect(heatmap_color(s, 1, 0, 10, &range).g == 200 && range == 0, "a value in the first range");
    expect(heatmap_color(s, 3, 0, 10, &range).r == 10 && range == 0,
           "a shared edge goes to the first matching range");
    expect(heatmap_color(s, 10, 0, 10, &range).r == 250 && range == 2, "the top end is inclusive");
    expect(heatmap_color(s, 11, 0, 10, &range).a == s.no_data.a && range == kMatrixNone,
           "outside every range is no-data");
    const HeatmapLayout l = layout_heatmap(sample(), s, Rect{0, 0, 300, 100}, 0.0f);
    expect(heatmap_cells_in_range(l, 2).size() == 3, "three cells fall in the high range");
    expect(heatmap_cells_in_range(l, 0).size() == 2, "0 and 2.5 fall in the low range");
    s.ranges.push_back({5, 1, {0, 0, 0, 255}, ""});
    const HeatmapLayout bad = layout_heatmap(sample(), s, Rect{0, 0, 300, 100}, 0.0f);
    expect(!bad.diagnostics.empty() && bad.diagnostics.back().path == "scale.ranges[3]",
           "a backwards range is reported");
}

void test_gaps_and_ragged() {
    HeatmapData d = sample();
    d.values[0][1] = std::numeric_limits<double>::quiet_NaN();
    d.values[1].pop_back(); // a ragged row
    const HeatmapLayout l = layout_heatmap(d, {}, Rect{0, 0, 300, 100}, 0.0f);
    expect(l.cells.size() == 6 && !l.cells[1].has_value && !l.cells[5].has_value,
           "gaps are no-data cells");
    expect(l.cells[0].has_value && l.cells[4].has_value, "the rest keep values");
    expect(!l.diagnostics.empty() && l.diagnostics[0].code == kMatrixData,
           "non-finite values are reported");
    expect(near(l.max, 10) && near(l.min, 0), "no-data cells do not move the extent");
}

void test_hit_and_limits() {
    const HeatmapLayout l = layout_heatmap(sample(), {}, Rect{10, 20, 300, 100}, 4.0f);
    expect(heatmap_cell_at(l, {60, 45}) == 0, "a point in the first cell");
    expect(heatmap_cell_at(l, {250, 100}) == 5, "a point in the last cell");
    expect(heatmap_cell_at(l, {160, 70}) == 4 || heatmap_cell_at(l, {160, 70}) == kMatrixNone,
           "the middle");
    expect(heatmap_cell_at(l, {5, 5}) == kMatrixNone, "outside the grid");
    expect(heatmap_cell_at(l, {110, 45}) == kMatrixNone, "the gap between cells hits nothing");
    HeatmapData empty;
    expect(layout_heatmap(empty, {}, Rect{0, 0, 10, 10}).cells.empty(), "no data, no cells");
    HeatmapData big;
    big.values.assign(600, std::vector<double>(600, 1.0));
    const HeatmapLayout b = layout_heatmap(big, {}, Rect{0, 0, 10, 10});
    expect(b.cells.empty() && !b.diagnostics.empty(), "over the cell limit gives an empty layout");
    const HeatmapLayout a = layout_heatmap(sample(), {}, Rect{10, 20, 300, 100}, 4.0f);
    expect(a.cells[3].rect.x == l.cells[3].rect.x && a.cells[3].color.r == l.cells[3].color.r,
           "deterministic");
}

} // namespace

int main() {
    test_geometry();
    test_sequential();
    test_ranges();
    test_gaps_and_ragged();
    test_hit_and_limits();
    return finish("chart_heatmap");
}
