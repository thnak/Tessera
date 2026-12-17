// SPDX-License-Identifier: MIT
//
// Chart text units (docs/design/chart-text.md): the number formatter, the UTF-8 helpers and the
// pure layout (margins, tick labels, rotation, trimming, skipping, titles, legend), measured
// against the block-font backend so every number below is exact.

#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_text.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"

#include <cstdio>
#include <string>

namespace {

using namespace tessera::test::chart_text;
using chart::ChartNumberFormat;
using chart::ChartSpec;
using chart::ChartTextAnchor;
using chart::ChartTextAxes;
using chart::ChartTextContext;
using chart::ChartTextLayout;

constexpr std::uint32_t kW = 400;
constexpr std::uint32_t kH = 240;
const std::string kEllipsis = "\xE2\x80\xA6";

BlockBackend g_backend;

chart::ChartTextPalette palette() {
    chart::ChartTextPalette p;
    p.text = {10, 10, 10, 255};
    p.muted = {90, 90, 90, 255};
    p.series = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}};
    return p;
}

ChartSpec base_spec(std::size_t series = 1) {
    ChartSpec s;
    s.type = chart::ChartType::Bar;
    for (std::size_t i = 0; i < series; ++i) {
        s.series.push_back({"S" + std::to_string(i + 1), {1, 2, 3, 4}, {}});
    }
    s.options.xaxis.categories = {"A", "B", "C", "D"};
    s.options.legend.show = false;
    return s;
}

ChartTextAxes axes(std::vector<std::string> cats = {"A", "B", "C", "D"}) {
    ChartTextAxes a;
    a.x.category = true;
    for (std::size_t i = 0; i < cats.size(); ++i) {
        a.x.labels.push_back(cats[i]);
        a.x.positions.push_back((static_cast<float>(i) + 0.5f) / static_cast<float>(cats.size()));
    }
    a.y.labels = {"0", "50", "100"};
    a.y.positions = {1.0f, 0.5f, 0.0f};
    return a;
}

ChartTextLayout lay(const ChartSpec& s, const ChartTextAxes& a, float scale = 1.0f,
                    std::uint32_t w = kW, std::uint32_t h = kH) {
    return chart::layout_chart_text(s, a, {&g_backend, scale}, palette(), w, h);
}

void number_format() {
    ChartNumberFormat f;
    expect(chart::format_chart_number(1234.5, f) == "1234.5", "auto digits keep a needed fraction");
    expect(chart::format_chart_number(1234.567, f) == "1234.57", "auto rounds to 2 digits");
    expect(chart::format_chart_number(10.0, f) == "10", "auto trims trailing zeros");
    expect(chart::format_chart_number(0.5, f, 4) == "0.5", "the tick hint raises the digit count");
    f.decimals = 2;
    expect(chart::format_chart_number(0.5, f) == "0.50", "explicit decimals keep their zeros");
    f.decimals = 0;
    expect(chart::format_chart_number(2.6, f) == "3" && chart::format_chart_number(-2.6, f) == "-3",
           "zero decimals round to the nearest whole number");
    f = {};
    f.thousands = true;
    f.decimals = 1;
    expect(chart::format_chart_number(1234567.891, f) == "1,234,567.9", "thousands separator");
    expect(chart::format_chart_number(-1234.0, f) == "-1,234.0", "negative with thousands");
    expect(chart::format_chart_number(999.0, f) == "999.0", "no separator under 1000");
    f.thousands_separator = " ";
    f.decimal_separator = ",";
    expect(chart::format_chart_number(1234.5, f) == "1 234,5", "separators are data, not locale");
    f = {};
    f.prefix = "$";
    f.suffix = "%";
    expect(chart::format_chart_number(5.0, f) == "$5%", "prefix and suffix");
    expect(chart::format_chart_number(-5.0, f) == "-$5%", "the sign goes before the prefix");
    expect(chart::format_chart_number(-0.0, ChartNumberFormat{}) == "0", "negative zero is 0");
    ChartNumberFormat two;
    two.decimals = 2;
    expect(chart::format_chart_number(-0.001, two) == "0.00",
           "a negative that rounds to zero has no sign");
    expect(chart::format_chart_number(std::nan(""), f).empty(), "a gap has no label");

    ChartNumberFormat c;
    c.compact = true;
    expect(chart::format_chart_number(999.0, c) == "999", "compact leaves hundreds alone");
    expect(chart::format_chart_number(1200.0, c) == "1.2K", "compact K");
    expect(chart::format_chart_number(3400000.0, c) == "3.4M", "compact M");
    expect(chart::format_chart_number(1500000000.0, c) == "1.5B", "compact B");
    expect(chart::format_chart_number(2.0e12, c) == "2T", "compact T");
    expect(chart::format_chart_number(999999.0, c) == "1M", "999999 rounds up to 1M, not 1000K");
    expect(chart::format_chart_number(-2500.0, c) == "-2.5K", "compact negative");
    c.decimals = 0;
    expect(chart::format_chart_number(12345.0, c) == "12K", "compact with explicit decimals");

    ChartNumberFormat clamp;
    clamp.decimals = 99;
    expect(chart::format_chart_number(1.0, clamp).size() == 12, "decimals are clamped to 10");
}

std::string hook(double v, const void* user) {
    return std::string(static_cast<const char*>(user)) + std::to_string(static_cast<int>(v));
}

void label_hook_and_ticks() {
    chart::ChartLabelFormat f;
    f.number.prefix = "x";
    f.hook = &hook;
    f.hook_user = "T";
    expect(chart::format_chart_label(7.0, f) == "T7", "the hook replaces the number format");
    f.hook = nullptr;
    expect(chart::format_chart_label(7.0, f) == "x7", "without a hook the number format applies");

    const double whole[] = {0, 10, 20};
    const double half[] = {0, 0.5, 1};
    const double quarter[] = {0, 0.25, 0.5};
    const double one[] = {5};
    expect(chart::chart_tick_decimals(whole) == 0, "whole steps need no decimals");
    expect(chart::chart_tick_decimals(half) == 1, "half steps need one decimal");
    expect(chart::chart_tick_decimals(quarter) == 2, "quarter steps need two decimals");
    expect(chart::chart_tick_decimals(one) == 0, "one tick needs none");

    expect(chart::chart_utf8_length("h\xC3\xA9llo") == 5, "UTF-8 length counts code points");
    expect(chart::chart_utf8_prefix("h\xC3\xA9llo", 2) == "h\xC3\xA9",
           "a prefix never splits a sequence");
    expect(chart::chart_utf8_prefix("abc", 9) == "abc", "a long prefix is the whole text");
}

void margins_and_ticks() {
    ChartSpec off = base_spec();
    off.options.xaxis.labels.show = false;
    off.options.yaxis.labels.show = false;
    const ChartTextLayout bare = lay(off, axes());
    expect(near(bare.plot.x, 8) && near(bare.plot.y, 8) && near(bare.plot.width, 384) &&
               near(bare.plot.height, 224) && bare.runs.empty(),
           "with no text the plot is the inset rectangle");

    const ChartTextLayout l = lay(base_spec(), axes());
    // widest y label "100" is 3 * 0.6 * 11 = 19.8 px; gap 6.
    expect(near(l.plot.x, 8 + 6 + 19.8f), "the left margin holds the widest y label");
    expect(near(l.plot.bottom(), kH - 8 - (4 + 11)),
           "the bottom margin holds one line of x labels");
    expect(l.y_labels_shown == 3 && l.x_labels_shown == 4, "every label fits");

    const auto* y50 = find_run(l.runs, "50");
    expect(y50 != nullptr && y50->anchor == ChartTextAnchor::End && near(y50->x, l.plot.x - 6) &&
               near(y50->y, l.plot.y + l.plot.height * 0.5f + 3.3f),
           "a y label is right aligned at the plot and centred on its tick");
    const auto* b = find_run(l.runs, "B");
    expect(b != nullptr && b->anchor == ChartTextAnchor::Middle &&
               near(b->x, l.plot.x + l.plot.width * 0.375f) &&
               near(b->y, l.plot.bottom() + 4 + 8.8f),
           "a category label is centred in its band under the plot");
    expect(find_run(l.runs, "0")->color.r == 90, "tick labels use the muted colour");
}

void titles() {
    ChartSpec s = base_spec();
    s.options.title.text = "Revenue";
    ChartTextLayout l = lay(s, axes());
    const auto* t = find_run(l.runs, "Revenue");
    expect(t != nullptr && near(t->x, 8) && near(t->y, 8 + 0.8f * 16) && t->px == 16.0f &&
               t->anchor == ChartTextAnchor::Start && t->color.r == 10,
           "a left title sits at the inset with its ascent as baseline");
    expect(near(l.plot.y, 8 + 16 + 6),
           "the title block pushes the plot down by its height and gap");

    s.options.subtitle.text = "By quarter";
    s.options.title.align = chart::ChartTextAlign::Center;
    s.options.subtitle.align = chart::ChartTextAlign::Right;
    l = lay(s, axes());
    const auto* c = find_run(l.runs, "Revenue");
    const auto* sub = find_run(l.runs, "By quarter");
    expect(c != nullptr && c->anchor == ChartTextAnchor::Middle && near(c->x, 200),
           "a centred title anchors at the middle of the chart");
    expect(sub != nullptr && sub->anchor == ChartTextAnchor::End && near(sub->x, 392) &&
               near(sub->y, 8 + 16 + 4 + 0.8f * 12) && sub->color.r == 90,
           "a right subtitle ends at the inset, below the title, in the muted colour");
    expect(near(l.plot.y, 8 + 16 + 4 + 12 + 6), "title and subtitle both push the plot down");
}

void axis_titles() {
    ChartSpec s = base_spec();
    s.options.xaxis.title.text = "Quarter";
    s.options.yaxis.title.text = "Dollars";
    const ChartTextLayout plain = lay(base_spec(), axes());
    const ChartTextLayout l = lay(s, axes());
    expect(near(l.plot.x, plain.plot.x + 12 + 4) &&
               near(l.plot.height, plain.plot.height - (4 + 12)),
           "axis titles take a line of margin each");
    const auto* y = find_run(l.runs, "Dollars");
    expect(y != nullptr && y->rotation == -90.0f && y->anchor == ChartTextAnchor::Middle &&
               near(y->x, 8 + 0.8f * 12) && near(y->y, l.plot.y + l.plot.height * 0.5f),
           "the y title reads upward, centred on the plot, at the left edge");
    const auto* x = find_run(l.runs, "Quarter");
    expect(x != nullptr && near(x->x, l.plot.x + l.plot.width * 0.5f) &&
               near(x->y, l.plot.bottom() + (4 + 11) + 4 + 0.8f * 12),
           "the x title is centred under the labels");
    s.options.xaxis.show = false;
    expect(find_run(lay(s, axes()).runs, "Quarter") == nullptr, "a hidden axis hides its title");
}

void rotation_trim_skip() {
    ChartSpec s = base_spec();
    s.options.xaxis.labels.rotate = -45.0f;
    const ChartTextAxes a = axes({"January", "February", "March", "April"});
    const ChartTextLayout r = lay(s, a);
    const ChartTextLayout flat = lay(base_spec(), a);
    expect(r.x_rotation == -45.0f && r.plot.height < flat.plot.height,
           "rotated labels need more bottom margin");
    const auto* f = find_run(r.runs, "February");
    expect(f != nullptr && f->rotation == -45.0f && f->anchor == ChartTextAnchor::End,
           "a rising label ends at its tick");
    s.options.xaxis.labels.rotate = 45.0f;
    // Named, not a temporary: `g` points into its runs, which die with the layout.
    const ChartTextLayout falling = lay(s, a);
    const auto* g = find_run(falling.runs, "February");
    expect(g != nullptr && g->anchor == ChartTextAnchor::Start,
           "a falling label starts at its tick");

    // Trimming to the band.
    ChartSpec t = base_spec();
    t.options.xaxis.labels.trim = true;
    const ChartTextAxes wide = axes({"A very long category", "B", "C", "D"});
    const ChartTextLayout trimmed = lay(t, wide);
    const chart::ChartTextRun* first = nullptr;
    for (const auto& run : trimmed.runs) {
        if (run.text.size() > 3 && run.text.find(kEllipsis) != std::string::npos) {
            first = &run;
        }
    }
    const float band = trimmed.plot.width / 4.0f;
    expect(first != nullptr && g_backend.width(first->text, first->px) <= band,
           "a label wider than its band is trimmed with an ellipsis to fit");
    expect(find_run(lay(base_spec(), wide).runs, "A very long category") != nullptr,
           "without trim the label is kept whole");
    ChartSpec m = base_spec();
    m.options.xaxis.labels.max_length = 5;
    expect(find_run(lay(m, wide).runs, "A ver" + kEllipsis) != nullptr,
           "max_length keeps that many characters and an ellipsis");

    // Skipping: 20 labels cannot all fit.
    std::vector<std::string> names;
    for (int i = 0; i < 20; ++i) {
        names.push_back("Category " + std::to_string(i));
    }
    const ChartTextAxes many = axes(names);
    const ChartTextLayout skipped = lay(base_spec(), many);
    expect(skipped.x_labels_shown > 0 && skipped.x_labels_shown < 20,
           "overlapping labels are skipped");
    std::vector<float> xs;
    for (const auto& run : skipped.runs) {
        if (run.text.rfind("Category", 0) == 0) {
            xs.push_back(run.x);
        }
    }
    bool uniform = xs.size() > 2;
    for (std::size_t i = 2; i < xs.size(); ++i) {
        uniform = uniform && near(xs[i] - xs[i - 1], xs[1] - xs[0], 0.01);
    }
    expect(uniform && find_run(skipped.runs, "Category 0") != nullptr,
           "labels are skipped by a uniform stride that keeps the first");
    ChartSpec keep = base_spec();
    keep.options.xaxis.labels.hide_overlapping = false;
    expect(lay(keep, many).x_labels_shown == 20, "hide_overlapping false draws every label");
}

void legend() {
    ChartSpec s = base_spec(3);
    s.options.legend.show = true;
    const ChartTextLayout bottom = lay(s, axes());
    expect(bottom.swatches.size() == 3 && bottom.swatches[0].color.r == 255 &&
               bottom.swatches[2].color.b == 255,
           "one swatch per series in its colour");
    expect(near(bottom.swatches[0].rect.width, 10) && near(bottom.swatches[0].rect.height, 10),
           "the swatch is the marker size");
    const auto* name = find_run(bottom.runs, "S2");
    expect(name != nullptr && near(name->x, bottom.swatches[1].rect.right() + 6) &&
               name->color.r == 10,
           "a name follows its swatch");
    expect(bottom.swatches[0].rect.y > bottom.plot.bottom() &&
               bottom.swatches[0].rect.bottom() <= kH - 8 + 0.01f,
           "a bottom legend sits under the plot, inside the inset");
    const float row_left = bottom.swatches[0].rect.x;
    const float row_right = find_run(bottom.runs, "S3")->x + g_backend.width("S3", 12);
    expect(near((row_left + row_right) * 0.5f, 200, 0.5), "a horizontal legend is centred");

    s.options.legend.position = chart::ChartLegendPosition::Top;
    const ChartTextLayout top = lay(s, axes());
    expect(top.swatches[0].rect.y < top.plot.y && top.plot.y > bottom.plot.y,
           "a top legend sits above the plot and pushes it down");
    s.options.legend.position = chart::ChartLegendPosition::Left;
    const ChartTextLayout left = lay(s, axes());
    expect(near(left.swatches[0].rect.x, 8) && left.plot.x > bottom.plot.x + 20 &&
               left.swatches[1].rect.y > left.swatches[0].rect.y,
           "a left legend stacks its entries and narrows the plot");
    s.options.legend.position = chart::ChartLegendPosition::Right;
    const ChartTextLayout right = lay(s, axes());
    expect(right.swatches[0].rect.x > right.plot.right() &&
               right.plot.width < bottom.plot.width - 20,
           "a right legend sits right of the plot");

    ChartSpec many = base_spec(6);
    many.options.legend.show = true;
    const ChartTextLayout wrapped = lay(many, axes(), 1.0f, 160, 200);
    expect(wrapped.swatches.size() == 6 && wrapped.swatches[5].rect.y > wrapped.swatches[0].rect.y,
           "a legend wider than the chart wraps to another row");
    ChartSpec unnamed = base_spec();
    unnamed.series[0].name.clear();
    unnamed.options.legend.show = true;
    expect(find_run(lay(unnamed, axes()).runs, "Series 1") != nullptr,
           "an unnamed series reads Series N");
}

void reserves() {
    ChartTextAxes a = axes();
    const ChartTextLayout plain = lay(base_spec(), a);
    a.top_reserve = 20.0f;
    a.right_reserve = 30.0f;
    a.bottom_reserve = 10.0f;
    const ChartTextLayout l = lay(base_spec(), a);
    expect(near(l.plot.y, plain.plot.y + 20) && near(l.plot.width, plain.plot.width - 30) &&
               near(l.plot.bottom(), plain.plot.bottom() - 10),
           "reserved margins for data labels shrink the plot on that side");
    expect(find_run(l.runs, "B")->y > l.plot.bottom() + 10,
           "the bottom labels start below the reserved band");
}

void scale_limits_and_determinism() {
    ChartSpec s = base_spec();
    s.options.title.text = "T";
    const ChartTextLayout one = lay(s, axes(), 1.0f);
    const ChartTextLayout two = lay(s, axes(), 2.0f, kW * 2, kH * 2);
    expect(find_run(two.runs, "T")->px == 32.0f && near(two.plot.x, one.plot.x * 2) &&
               near(two.plot.y, one.plot.y * 2),
           "the device scale multiplies sizes, gaps and insets");
    expect(same_runs(one.runs, lay(s, axes(), 1.0f).runs), "the same inputs give the same runs");

    expect(chart::layout_chart_text(s, axes(), {nullptr, 1.0f}, palette(), kW, kH).plot.width ==
               0.0f,
           "no backend gives an empty layout");
    expect(lay(s, axes(), 1.0f, 60, 40).plot.width == 0.0f,
           "a raster too small for the text gives an empty layout");

    // A first label wider than its margin stays inside the image.
    ChartSpec e = base_spec();
    ChartTextAxes a = axes();
    a.x.category = false;
    a.x.labels = {"a very wide first label", "b"};
    a.x.positions = {0.0f, 1.0f};
    const ChartTextLayout edge = lay(e, a);
    const auto* w = find_run(edge.runs, "a very wide first label");
    expect(w != nullptr && w->x - g_backend.width(w->text, w->px) * 0.5f >= 2.0f - 0.01f,
           "a label at the plot edge is kept inside the raster");
}

} // namespace

int main() {
    number_format();
    label_hook_and_ticks();
    margins_and_ticks();
    titles();
    axis_titles();
    rotation_trim_skip();
    legend();
    reserves();
    scale_limits_and_determinism();
    if (g_failures == 0) {
        std::puts("chart_text_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}