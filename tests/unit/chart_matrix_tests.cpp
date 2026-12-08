// SPDX-License-Identifier: MIT
// Matrix chart scene (docs/design/chart-matrix-types.md): items, keys, hover families, keyboard
// links, text labels and legend, RTL mirroring, tooltip lines, the text alternative and the data
// table, for every kind in light and dark.

#include "chart_anim_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_matrix.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::rhi::Rect;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::near;
using tessera::test::chart_text::BlockBackend;

BlockBackend g_backend;

ChartTextContext text_ctx() {
    return ChartTextContext{&g_backend, 1.0f};
}

MatrixSpec heat_spec() {
    MatrixSpec s;
    s.kind = MatrixKind::Heatmap;
    s.heatmap.rows = {"Mon", "Tue", "Wed"};
    s.heatmap.columns = {"9am", "10am", "11am", "12pm"};
    s.heatmap.values = {{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, std::nan(""), 12}};
    return s;
}

MatrixSpec tree_spec() {
    MatrixSpec s;
    s.kind = MatrixKind::Treemap;
    s.treemap.name = "root";
    TreemapNode a;
    a.name = "Group";
    a.children = {
        {"x", 6, {}, std::nullopt}, {"y", 3, {}, std::nullopt}, {"z", 1, {}, std::nullopt}};
    s.treemap.children = {a, {"solo", 10, {}, std::nullopt}};
    return s;
}

MatrixSpec box_spec() {
    MatrixSpec s;
    s.kind = MatrixKind::BoxPlot;
    s.boxes = {{"A", {1, 2, 3, 4, 5, 6, 7, 8, 9, 40}, std::nullopt, std::nullopt},
               {"B", {10, 12, 14, 16, 18}, std::nullopt, std::nullopt}};
    return s;
}

MatrixSpec range_spec(MatrixKind kind) {
    MatrixSpec s;
    s.kind = kind;
    s.bars.categories = {"Design", "Build"};
    s.bars.series = {{"plan", {{0, 0, 10, "a", std::nullopt}, {1, 5, 20, "b", std::nullopt}}},
                     {"actual", {{0, 2, 12, "c", std::nullopt}, {1, 8, 25, "d", std::nullopt}}}};
    return s;
}

MatrixSpec area_spec() {
    MatrixSpec s;
    s.kind = MatrixKind::RangeArea;
    s.area.categories = {"Q1", "Q2", "Q3", "Q4"};
    s.area.series = {{"2025", {10, 12, 8, 14}, {20, 24, 18, 30}, std::nullopt},
                     {"2026", {5, 6, 4, 9}, {12, 15, 11, 17}, std::nullopt}};
    return s;
}

bool unique_keys(const MatrixScene& s) {
    std::set<std::size_t> keys;
    for (const MatrixItem& i : s.items) {
        keys.insert(i.key);
    }
    return keys.size() == s.items.size();
}

void test_every_kind_builds() {
    const MatrixSpec specs[] = {heat_spec(),
                                tree_spec(),
                                box_spec(),
                                range_spec(MatrixKind::RangeBar),
                                range_spec(MatrixKind::Timeline),
                                area_spec()};
    for (const MatrixSpec& base : specs) {
        for (bool dark : {false, true}) {
            MatrixSpec s = base;
            s.options.dark = dark;
            const MatrixScene a = build_matrix_scene(s, 400, 300, text_ctx());
            const MatrixScene b = build_matrix_scene(s, 400, 300, text_ctx());
            expect(!a.items.empty(), "the scene has items");
            expect(unique_keys(a), "tween keys are unique");
            expect(a.items.size() == b.items.size() && a.labels.size() == b.labels.size() &&
                       a.items.back().rect.x == b.items.back().rect.x,
                   "the scene is deterministic");
            expect(a.plot.width > 0 && a.plot.height > 0 && a.plot.right() <= 400.01f &&
                       a.plot.bottom() <= 300.01f,
                   "the plot is inside the raster");
            for (const MatrixItem& it : a.items) {
                expect(it.primary < a.items.size() && a.items[it.primary].group == it.group,
                       "primary belongs to the group");
            }
            const MatrixScene plain = build_matrix_scene(s, 400, 300);
            expect(plain.labels.empty() && plain.legend.empty() &&
                       plain.items.size() == a.items.size(),
                   "without a text backend: no labels or legend, same items");
            expect(plain.plot.width >= a.plot.width, "no text leaves a larger plot");
        }
    }
    expect(build_matrix_scene(heat_spec(), 0, 10).items.empty(),
           "a zero raster gives an empty scene");
    expect(matrix_kind_from_name("boxPlot") == MatrixKind::BoxPlot &&
               matrix_kind_name(MatrixKind::RangeArea) == "rangeArea" &&
               !matrix_kind_from_name("pie"),
           "kind names round trip");
}

void test_heatmap() {
    const MatrixScene s = build_matrix_scene(heat_spec(), 400, 300, text_ctx());
    expect(s.items.size() == 12, "3 x 4 cells");
    const MatrixItem& c = s.items[5]; // Tue, 10am
    expect(c.title == "Tue, 10am" && c.value_text == "6" && c.hit &&
               c.hover == MatrixHover::Outline,
           "cell text");
    expect(s.items[10].value_text == "no data", "a gap says so");
    expect(s.items[1].nav[0] == 0 && s.items[1].nav[1] == 2 && s.items[1].nav[2] == kMatrixNone &&
               s.items[1].nav[3] == 5,
           "grid neighbours");
    expect(!c.label.empty() && s.items[10].label.empty(),
           "a fitting cell shows its value; a gap shows none");
    std::size_t names = 0;
    for (const ChartTextRun& r : s.labels) {
        names += (r.text == "Mon" || r.text == "9am" || r.text == "12pm") ? 1 : 0;
    }
    expect(names == 3, "row and column names are labels");
    expect(s.legend.size() == 24, "a sequential scale draws a 24 step gradient bar");
    MatrixSpec ranged = heat_spec();
    ranged.options.heat_scale.use_ranges = true;
    ranged.options.heat_scale.ranges = {{0, 6, {0, 150, 0, 255}, "low"},
                                        {6, 20, {200, 0, 0, 255}, "high"}};
    const MatrixScene r = build_matrix_scene(ranged, 400, 300, text_ctx());
    expect(r.legend.size() == 2 && r.legend[0].text == "low", "a range scale lists its ranges");
    expect(r.items[5].value_text == "6 (low)", "a cell names its range");
    MatrixSpec tiny = heat_spec();
    tiny.options.value_format.suffix = " units";
    const MatrixScene t = build_matrix_scene(tiny, 160, 120, text_ctx());
    expect(std::none_of(t.items.begin(), t.items.end(),
                        [](const MatrixItem& i) { return !i.label.empty(); }),
           "cells too small for text show none");
    expect(matrix_hit_test(s, {c.rect.x + 2, c.rect.y + 2}) == 5 &&
               matrix_hit_test(s, {1, 1}) == kMatrixNone,
           "hit test");
    expect(matrix_item_text(s, 5) == "Tue, 10am: 6" && matrix_item_text(s, 999).empty(),
           "live text");
    const auto lines = matrix_tooltip_lines(s, 5);
    expect(lines.size() == 2 && lines[0] == "Tue, 10am" && lines[1] == "6" &&
               matrix_tooltip_lines(s, 99).empty(),
           "tooltip lines");
}

void test_treemap() {
    MatrixSpec spec = tree_spec();
    const MatrixScene s = build_matrix_scene(spec, 400, 300, text_ctx());
    expect(s.items.size() == 5 && s.breadcrumb.empty(), "two top tiles and three children");
    const MatrixItem& group = s.items[0].title == "solo" ? s.items[1] : s.items[0];
    expect(group.title == "Group" || s.items[1].title == "Group", "the group is a tile");
    std::size_t gi = 0;
    for (std::size_t i = 0; i < s.items.size(); ++i) {
        if (s.items[i].title == "Group") {
            gi = i;
        }
    }
    expect(s.items[gi].label_at == MatrixLabelAt::Top && s.items[gi].key == 1,
           "the group header label; key is the node id");
    expect(s.items[gi].nav[3] == gi + 1 && s.items[gi + 1].nav[2] == gi,
           "down is the first child, up the parent");
    expect(s.items[gi + 1].nav[1] == gi + 2 && s.items[gi + 2].nav[0] == gi + 1, "siblings link");
    expect(s.items[gi].value_text.find("%") != std::string::npos, "the share is shown");
    spec.drill.drill(spec.treemap, 1);
    const MatrixScene d = build_matrix_scene(spec, 400, 300, text_ctx());
    expect(d.items.size() == 3 && d.breadcrumb == "root > Group",
           "drilled in: only the group's children and a breadcrumb");
    expect(d.items[0].key == 2 && d.plot.y > s.plot.y,
           "keys stay the node ids; the breadcrumb takes a band");
    const MatrixScene deep = build_matrix_scene(tree_spec(), 400, 300);
    expect(deep.items.size() == 5, "no text, same tiles");
}

void test_box() {
    const MatrixScene s = build_matrix_scene(box_spec(), 400, 300, text_ctx());
    std::size_t boxes = 0;
    std::size_t outliers = 0;
    std::size_t decor = 0;
    for (const MatrixItem& i : s.items) {
        if (i.hit && i.shape == MatrixShape::Rect) {
            ++boxes;
        } else if (i.hit && i.shape == MatrixShape::Circle) {
            ++outliers;
        } else {
            ++decor;
        }
    }
    expect(boxes == 2 && outliers == 1 && decor == 2 * 5,
           "two boxes, one outlier, five decor parts each");
    const std::size_t box = s.items[0].primary;
    expect(s.items[box].hit && s.items[box].value_text.find("median") != std::string::npos,
           "the box carries the summary text");
    bool same_group = true;
    for (const MatrixItem& i : s.items) {
        if (i.group == 0) {
            same_group = same_group && i.primary == box;
        }
    }
    expect(same_group, "every part of a glyph hovers through its box");
    expect(s.guides.size() >= 2 + 4, "grid lines at the ticks plus two axis lines");
    std::size_t median_labels = 0;
    for (const MatrixItem& i : s.items) {
        median_labels += i.label.empty() ? 0 : 1;
    }
    expect(median_labels == 2, "a median label per box");
    std::size_t outlier = kMatrixNone;
    for (std::size_t i = 0; i < s.items.size(); ++i) {
        if (s.items[i].shape == MatrixShape::Circle) {
            outlier = i;
        }
    }
    const Rect& r = s.items[outlier].rect;
    expect(matrix_hit_test(s, {r.x + r.width * 0.5f, r.y + r.height * 0.5f}) == outlier,
           "a circle is hit by its centre");
    expect(matrix_hit_test(s, {r.x - 20, r.y - 20}) != outlier, "and not outside it");
    const std::size_t b2 = s.items[s.items.size() - 1].primary;
    (void)b2;
    MatrixSpec h = box_spec();
    h.options.horizontal = true;
    const MatrixScene hs = build_matrix_scene(h, 400, 300, text_ctx());
    expect(hs.items[s.items[0].primary].rect.width > 0, "horizontal boxes build");
    std::size_t first_box = kMatrixNone;
    std::size_t second_box = kMatrixNone;
    for (std::size_t i = 0; i < hs.items.size(); ++i) {
        if (hs.items[i].hit && hs.items[i].shape == MatrixShape::Rect) {
            (first_box == kMatrixNone ? first_box : second_box) = i;
        }
    }
    expect(hs.items[first_box].nav[3] == second_box, "horizontal groups move with up and down");
}

void test_range() {
    const MatrixScene s =
        build_matrix_scene(range_spec(MatrixKind::RangeBar), 400, 300, text_ctx());
    expect(s.items.size() == 4 && s.legend.size() == 2, "four bars and a two entry legend");
    expect(s.items[0].title == "Design, plan (a)" && s.items[0].value_text == "0 - 10", "bar text");
    const MatrixScene tl =
        build_matrix_scene(range_spec(MatrixKind::Timeline), 400, 300, text_ctx());
    expect(tl.items.size() == 4, "timeline bars");
    // Across categories: down from a Design bar reaches a Build bar.
    expect(s.items[0].nav[3] != kMatrixNone && s.items[s.items[0].nav[3]].title.find("Build") == 0,
           "down moves to the next category");
    expect(s.items[0].nav[1] != kMatrixNone, "right moves along the category");
    MatrixSpec single = range_spec(MatrixKind::RangeBar);
    single.bars.series.pop_back();
    expect(build_matrix_scene(single, 400, 300, text_ctx()).legend.empty(),
           "one series needs no legend");
    MatrixSpec timed = range_spec(MatrixKind::Timeline);
    timed.options.axis.time = true;
    const std::int64_t t0 = 1'767'225'600'000'000;
    for (auto& ser : timed.bars.series) {
        for (auto& it : ser.items) {
            it.start = double(t0) + it.start * 86.4e9;
            it.end = double(t0) + it.end * 86.4e9;
        }
    }
    const MatrixScene ts = build_matrix_scene(timed, 400, 300, text_ctx());
    expect(ts.items.size() == 4 && ts.items[0].value_text.find("2026-01-") == 0,
           "time bars read as dates");
    MatrixSpec vertical = range_spec(MatrixKind::RangeBar);
    vertical.options.horizontal = false;
    const MatrixScene vs = build_matrix_scene(vertical, 400, 300, text_ctx());
    expect(vs.items[0].rect.height > vs.items[0].rect.width * 0.0f &&
               vs.items[0].nav[3] != kMatrixNone,
           "vertical bars build");
}

void test_area() {
    const MatrixScene s = build_matrix_scene(area_spec(), 400, 300, text_ctx());
    expect(s.items.size() == 8 && s.series_first.size() == 2 && s.series_first[1] == 4,
           "eight band points, two series");
    expect(s.items[2].primary == 0 && s.items[6].primary == 4 && s.items[6].group == 1,
           "a series hovers as one group");
    expect(s.items[1].nav[0] == 0 && s.items[1].nav[1] == 2 && s.items[1].nav[3] == 5 &&
               s.items[5].nav[2] == 1,
           "keyboard links");
    expect(s.legend.size() == 2, "a legend entry per series");
    const MatrixItem& p = s.items[1];
    const std::size_t hit = matrix_hit_test(s, {p.rect.x, p.rect.y + p.rect.height * 0.5f});
    expect(hit != kMatrixNone && s.items[hit].series < 2, "a point inside the band hits a series");
    expect(matrix_hit_test(s, {p.rect.x, 2}) == kMatrixNone, "above the bands hits nothing");
    MatrixSpec curved = area_spec();
    curved.options.curve = ChartCurve::Smooth;
    expect(build_matrix_scene(curved, 400, 300).curve == ChartCurve::Smooth,
           "the curve reaches the scene");
}

void test_rtl_and_theme() {
    for (MatrixKind kind :
         {MatrixKind::Heatmap, MatrixKind::BoxPlot, MatrixKind::RangeBar, MatrixKind::RangeArea}) {
        MatrixSpec ltr = kind == MatrixKind::Heatmap    ? heat_spec()
                         : kind == MatrixKind::BoxPlot  ? box_spec()
                         : kind == MatrixKind::RangeBar ? range_spec(kind)
                                                        : area_spec();
        MatrixSpec rtl = ltr;
        rtl.options.rtl = true;
        const MatrixScene a = build_matrix_scene(ltr, 400, 300, text_ctx());
        const MatrixScene b = build_matrix_scene(rtl, 400, 300, text_ctx());
        expect(a.items.size() == b.items.size() && b.rtl, "same items, flagged rtl");
        bool mirrored = true;
        for (std::size_t i = 0; i < a.items.size(); ++i) {
            mirrored =
                mirrored &&
                near(b.items[i].rect.x, 400 - (a.items[i].rect.x + a.items[i].rect.width), 1e-3) &&
                near(b.items[i].rect.y, a.items[i].rect.y) &&
                a.items[i].nav[0] == b.items[i].nav[1];
        }
        expect(mirrored, "geometry is mirrored and left/right links swap");
        std::size_t flipped = 0;
        for (std::size_t i = 0; i < a.labels.size(); ++i) {
            if (a.labels[i].anchor == ChartTextAnchor::End) {
                flipped += b.labels[i].anchor == ChartTextAnchor::Start ? 1 : 0;
            }
        }
        expect(flipped > 0, "end-anchored labels flip to start");
    }
    MatrixSpec dark = heat_spec();
    dark.options.dark = true;
    const MatrixOptions light_o;
    expect(matrix_palette(light_o)[0].b != matrix_palette(dark.options)[0].b,
           "light and dark palettes differ");
    expect(matrix_background(true).r < matrix_background(false).r &&
               matrix_grid_color(true).r < matrix_grid_color(false).r,
           "dark backgrounds are darker");
    MatrixOptions custom;
    custom.colors = {{1, 2, 3, 255}};
    expect(matrix_palette(custom).size() == 1, "custom colours win");
    const MatrixScene a = build_matrix_scene(heat_spec(), 400, 300, text_ctx());
    const MatrixScene b = build_matrix_scene(dark, 400, 300, text_ctx());
    expect(a.labels[0].color.r != b.labels[0].color.r, "text colours follow the theme");
    MatrixSpec scaled = heat_spec();
    const MatrixScene s2 = build_matrix_scene(scaled, 800, 600, ChartTextContext{&g_backend, 2.0f});
    expect(s2.labels[0].px == 22.0f, "fonts scale with the device scale");
}

void test_a11y_text() {
    const MatrixDataTable t = matrix_data_table(heat_spec());
    expect(t.header.size() == 5 && t.rows.size() == 3 && t.rows[2][3] == "no data" &&
               t.rows[0][0] == "Mon",
           "heatmap table");
    const MatrixDataTable tt = matrix_data_table(tree_spec());
    expect(tt.header[0] == "Name" && tt.rows.size() == 5 && tt.rows[1][1] == "Group" &&
               tt.rows[1][3] == "30.0%",
           "treemap table");
    const MatrixDataTable bt = matrix_data_table(box_spec());
    expect(bt.rows.size() == 2 && bt.rows[0][3] == "5.5" && bt.rows[0][6] == "40",
           "box table has the median and the outlier");
    const MatrixDataTable rt = matrix_data_table(range_spec(MatrixKind::RangeBar));
    expect(rt.rows.size() == 4 && rt.rows[0][2] == "0" && rt.rows[0][3] == "10", "range table");
    const MatrixDataTable at = matrix_data_table(area_spec());
    expect(at.rows.size() == 8 && at.rows[0][2] == "10" && at.rows[0][3] == "20", "area table");
    const std::string d = describe_matrix(heat_spec());
    expect(d.find("heatmap chart") == 0 && d.find("Mon: 9am 1, 10am 2") != std::string::npos &&
               d.find("no data") != std::string::npos,
           "the description lists every point");
    MatrixSpec big = heat_spec();
    big.heatmap.values.assign(30, std::vector<double>(30, 1.0));
    big.heatmap.rows.clear();
    big.heatmap.columns.clear();
    const std::string capped = describe_matrix(big);
    expect(capped.find("and more") != std::string::npos, "the description is capped");
    big.heatmap.values.assign(700, std::vector<double>(2, 1.0));
    const MatrixDataTable bigt = matrix_data_table(big);
    expect(bigt.rows.size() == kMaxMatrixTableRows && bigt.truncated, "the table is capped");
    MatrixSpec titled = box_spec();
    titled.options.title = "Latency";
    expect(describe_matrix(titled).find("boxPlot chart, Latency") == 0, "the title leads");
    expect(!validate_matrix_spec(MatrixSpec{}).empty(), "an empty heatmap is reported");
    MatrixSpec e = tree_spec();
    e.options.value_format.decimals = 1;
    expect(matrix_data_table(e).rows[0][2] == "10.0", "the value format applies");
}

} // namespace

int main() {
    test_every_kind_builds();
    test_heatmap();
    test_treemap();
    test_box();
    test_range();
    test_area();
    test_rtl_and_theme();
    test_a11y_text();
    return finish("chart_matrix");
}
