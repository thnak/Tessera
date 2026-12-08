// SPDX-License-Identifier: MIT
//
// Text on the options chart (docs/design/chart-text.md): the plot the text leaves, tick labels
// from the scale, titles, legend swatches, data labels at the bar, point and mark anchors, the
// validation codes, the accessibility description, and the pixels through OptionsChartRaster with
// the block-font backend.

#include "chart_text_support.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <cstdio>
#include <expected>
#include <limits>
#include <string>

namespace {

using namespace tessera::test::chart_text;
using namespace tessera::ui::chart;
namespace rp = tessera::rendering::path;

constexpr std::uint32_t kW = 400;
constexpr std::uint32_t kH = 240;

BlockBackend g_backend;

class NullRasterizer final : public rp::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "null-test";
    }
    [[nodiscard]] std::expected<rp::RasterStats, rp::RasterError>
    rasterize(std::span<const rp::PathShape> shapes, const rp::RasterTarget&) override {
        return rp::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
};

ChartSpec bars(bool legend = false) {
    ChartSpec s;
    s.type = ChartType::Bar;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3"};
    s.series = {{"Sales", {10, -5, 20}, {}}, {"Cost", {4, 8, 6}, {}}};
    s.options.legend.show = legend;
    return s;
}

ChartTextContext ctx(float scale = 1.0f) {
    return {&g_backend, scale};
}

bool has_code(const std::vector<ChartDiagnostic>& d, const char* code,
              ChartDiagnosticSeverity severity = ChartDiagnosticSeverity::Error) {
    return std::ranges::any_of(
        d, [&](const ChartDiagnostic& x) { return x.code == code && x.severity == severity; });
}

void plot_and_ticks() {
    const ChartSpec s = bars();
    const OptionsChartScene plain = build_options_chart_scene(s, kW, kH);
    expect(near(plain.plot.x, 8) && plain.text.runs.empty() && plain.data_labels.empty(),
           "without a text context the scene is the inset plot and has no text");
    const ChartTextContext c = ctx();
    const OptionsChartScene scene = build_options_chart_scene(s, kW, kH, &c);
    expect(scene.plot.x > plain.plot.x + 10 && scene.plot.height < plain.plot.height - 10,
           "tick labels shrink the plot");
    expect(near(scene.plot.x, scene.text.plot.x) && near(scene.plot.width, scene.text.plot.width),
           "the marks are laid out in the plot the text left");
    expect(!scene.bars.empty() && scene.bars[0].rect.x >= scene.plot.x - 0.01f &&
               scene.bars[0].rect.right() <= scene.plot.right() + 0.01f,
           "the bars stay inside that plot");

    // The y labels are the scale's ticks, formatted with the digits the step needs.
    std::size_t matched = 0;
    for (const double t : scene.value_ticks) {
        matched += find_run(scene.text.runs, format_chart_number(t, {}, 0)) != nullptr ? 1 : 0;
    }
    expect(matched == scene.value_ticks.size() && !scene.value_ticks.empty(),
           "every value tick has a label");
    expect(find_run(scene.text.runs, "Q2") != nullptr, "the categories label the bottom axis");
    const auto* q2 = find_run(scene.text.runs, "Q2");
    expect(q2 != nullptr && near(q2->x, scene.plot.x + scene.plot.width * 0.5f),
           "a category label is centred in its band");

    // A tick at a given value is at that value's pixel row (right aligned, centred on the tick).
    const double t0 = scene.value_ticks.front();
    const std::string zero = format_chart_number(t0, {}, 0);
    const auto* label = find_run(scene.text.runs, zero);
    const float tick_y =
        scene.plot.bottom() -
        static_cast<float>((t0 - scene.value_min) / (scene.value_max - scene.value_min)) *
            scene.plot.height;
    expect(label != nullptr && near(label->y, tick_y + 3.3f, 0.05) &&
               near(label->x, scene.plot.x - 6),
           "a y label sits on its gridline");
}

void formats() {
    ChartSpec s = bars();
    s.options.yaxis.labels.format.number.prefix = "$";
    s.options.yaxis.labels.format.number.compact = true;
    s.series[0].data = {1000, 2000, 3000};
    s.series[1].data = {500, 1500, 2500};
    const ChartTextContext c = ctx();
    const OptionsChartScene scene = build_options_chart_scene(s, kW, kH, &c);
    expect(std::ranges::any_of(
               scene.text.runs,
               [](const ChartTextRun& r) { return r.text == "$1K" || r.text == "$2K"; }),
           "yaxis.labels.format applies prefix and compact K");
    s.options.yaxis.labels.show = false;
    const OptionsChartScene hidden = build_options_chart_scene(s, kW, kH, &c);
    expect(hidden.plot.x < scene.plot.x - 10, "hidden y labels give their margin back");
}

void axes_by_type() {
    ChartSpec h = bars();
    h.options.bar.horizontal = true;
    const ChartTextContext c = ctx();
    const OptionsChartScene hs = build_options_chart_scene(h, kW, kH, &c);
    const auto* cat = find_run(hs.text.runs, "Q1");
    expect(cat != nullptr && cat->anchor == ChartTextAnchor::End && near(cat->x, hs.plot.x - 6),
           "a horizontal bar chart labels its categories on the left");
    const auto* q3 = find_run(hs.text.runs, "Q3");
    const auto* q1 = find_run(hs.text.runs, "Q1");
    expect(q3 != nullptr && q1 != nullptr && q1->y < q3->y, "the first category is at the top");

    ChartSpec sc;
    sc.type = ChartType::Scatter;
    sc.series = {{"A", {}, {{1, 2, 0}, {5, 8, 0}, {9, 4, 0}}}};
    sc.options.legend.show = false;
    const OptionsChartScene ss = build_options_chart_scene(sc, kW, kH, &c);
    expect(!ss.x_ticks.empty() &&
               find_run(ss.text.runs, format_chart_number(ss.x_ticks.front(), {}, 0)) != nullptr,
           "a scatter chart labels its numeric x ticks");

    ChartSpec ln;
    ln.type = ChartType::Line;
    ln.options.xaxis.categories = {"Jan", "Feb", "Mar", "Apr"};
    ln.series = {{"V", {3, 6, 2, 8}, {}}};
    ln.options.legend.show = false;
    const OptionsChartScene ls = build_options_chart_scene(ln, kW, kH, &c);
    const auto* feb = find_run(ls.text.runs, "Feb");
    expect(feb != nullptr && near(feb->x, ls.line_points[0][1].x),
           "a line chart's category label is under its point");
}

void titles_legend_describe() {
    ChartSpec s = bars(true);
    s.options.title.text = "Revenue";
    s.options.subtitle.text = "2026";
    s.options.xaxis.title.text = "Quarter";
    s.options.yaxis.title.text = "Dollars";
    const ChartTextContext c = ctx();
    const OptionsChartScene scene = build_options_chart_scene(s, kW, kH, &c);
    expect(find_run(scene.text.runs, "Revenue") != nullptr &&
               find_run(scene.text.runs, "2026") != nullptr &&
               find_run(scene.text.runs, "Quarter") != nullptr &&
               find_run(scene.text.runs, "Dollars") != nullptr,
           "titles and axis titles are drawn");
    expect(scene.text.swatches.size() == 2 && scene.overlay.size() == 2 &&
               find_run(scene.text.runs, "Sales") != nullptr &&
               find_run(scene.text.runs, "Cost") != nullptr,
           "a legend entry per series with a swatch shape");
    const OptionsChartPalette pal = options_chart_palette(s.options);
    expect(scene.text.swatches[1].color.r == pal.series[1].r &&
               scene.text.swatches[1].color.g == pal.series[1].g,
           "a swatch has its series colour");
    ChartSpec off = s;
    off.options.legend.show = false;
    expect(build_options_chart_scene(off, kW, kH, &c).plot.height > scene.plot.height &&
               build_options_chart_scene(off, kW, kH, &c).overlay.empty(),
           "legend.show false removes the legend and its margin");

    const std::string d = describe_options_chart(s);
    expect(d.rfind("Revenue - 2026. bar chart", 0) == 0 &&
               d.find("X axis: Quarter.") != std::string::npos &&
               d.find("Y axis: Dollars.") != std::string::npos &&
               d.find("Q2 -5") != std::string::npos,
           "the accessibility description carries the titles and the values");
    expect(describe_options_chart(bars()).rfind("bar chart, 2 series.", 0) == 0,
           "without titles the description is unchanged");
}

void data_labels() {
    ChartSpec s = bars();
    s.options.data_labels.enabled = true;
    s.options.data_labels.format.number.decimals = 1;
    const ChartTextContext c = ctx();
    OptionsChartScene scene = build_options_chart_scene(s, kW, kH, &c);
    expect(scene.data_labels.size() == scene.bars.size(), "a label per bar");
    const ChartBarRect& first = scene.bars[0];
    const auto* pos = find_run(scene.data_labels, "10.0");
    expect(pos != nullptr && near(pos->x, first.anchor.x) && near(pos->y, first.rect.y - 4) &&
               pos->anchor == ChartTextAnchor::Middle,
           "an End label sits above a positive bar, centred on its anchor");
    const ChartBarRect* neg = nullptr;
    for (const ChartBarRect& b : scene.bars) {
        if (b.value < 0) {
            neg = &b;
        }
    }
    const auto* below = find_run(scene.data_labels, "-5.0");
    expect(neg != nullptr && below != nullptr &&
               near(below->y, neg->rect.bottom() + 4 + 8.8f, 0.05),
           "an End label sits below a negative bar");

    s.options.data_labels.position = ChartDataLabelPosition::Center;
    scene = build_options_chart_scene(s, kW, kH, &c);
    const auto* mid = find_run(scene.data_labels, "10.0");
    expect(mid != nullptr &&
               near(mid->y, scene.bars[0].rect.y + scene.bars[0].rect.height * 0.5f + 3.3f, 0.05),
           "a Center label is in the middle of the bar");
    expect(mid->color.r == 255 || mid->color.r == 10 || mid->color.r == 15,
           "an inside label picks a readable colour");

    ChartSpec narrow = bars();
    narrow.options.data_labels.enabled = true;
    narrow.options.data_labels.position = ChartDataLabelPosition::Center;
    narrow.options.data_labels.font_size = 72.0f;
    expect(build_options_chart_scene(narrow, kW, kH, &c).data_labels.empty(),
           "an inside label that does not fit its bar is dropped");

    ChartSpec stack = bars();
    stack.options.bar.stacked = true;
    stack.options.data_labels.enabled = true;
    scene = build_options_chart_scene(stack, kW, kH, &c);
    const auto* st = find_run(scene.data_labels, "10");
    expect(st != nullptr && st->y > scene.bars[0].rect.y &&
               st->y < scene.bars[0].rect.bottom() + 10,
           "Auto is Center in a stack");

    ChartSpec hb = bars();
    hb.options.bar.horizontal = true;
    hb.options.data_labels.enabled = true;
    scene = build_options_chart_scene(hb, kW, kH, &c);
    const auto* hl = find_run(scene.data_labels, "20");
    expect(hl != nullptr && hl->anchor == ChartTextAnchor::Start,
           "a horizontal End label starts after the bar");

    ChartSpec ln;
    ln.type = ChartType::Line;
    ln.series = {{"V", {3, 6, std::nan(""), 8}, {}}};
    ln.options.legend.show = false;
    ln.options.data_labels.enabled = true;
    ln.options.markers.size = 3.0f;
    scene = build_options_chart_scene(ln, kW, kH, &c);
    expect(scene.data_labels.size() == 3, "a gap has no data label");
    const auto* l6 = find_run(scene.data_labels, "6");
    expect(l6 != nullptr && near(l6->x, scene.line_points[0][1].x) &&
               near(l6->y, scene.line_points[0][1].y - 4 - 3),
           "a line label sits above its point and marker");

    ChartSpec sc;
    sc.type = ChartType::Scatter;
    sc.series = {{"A", {}, {{1, 2.5, 0}, {5, 8, 0}}}};
    sc.options.legend.show = false;
    sc.options.data_labels.enabled = true;
    scene = build_options_chart_scene(sc, kW, kH, &c);
    const auto* m = find_run(scene.data_labels, "2.5");
    expect(m != nullptr && near(m->y, scene.marks[0].center.y - scene.marks[0].radius - 4),
           "a scatter label sits above its mark");
}

void validation() {
    ChartSpec s = bars();
    expect(!has_chart_errors(validate_chart_options(s)), "the default text options are valid");
    ChartSpec f = s;
    f.options.title.font_size = 2.0f;
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_FONT_SIZE"),
           "a font size below 6 is an error");
    f = s;
    f.options.xaxis.labels.font_size = std::numeric_limits<float>::quiet_NaN();
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_FONT_SIZE"),
           "a NaN font size is an error");
    f = s;
    f.options.xaxis.labels.rotate = 120.0f;
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_LABEL_ROTATE"),
           "rotate over 90 is an error");
    f = s;
    f.options.yaxis.labels.rotate = 30.0f;
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_TEXT_IGNORED",
                    ChartDiagnosticSeverity::Warning),
           "rotating the left axis is a warning");
    f = s;
    f.options.data_labels.format.number.decimals = 11;
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_NUMBER_FORMAT"),
           "decimals over 10 are an error");
    f = s;
    f.options.yaxis.labels.format.number.decimal_separator.clear();
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_NUMBER_FORMAT"),
           "an empty decimal separator is an error");
    f = s;
    f.options.xaxis.labels.max_length = -1;
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_LABEL_TRIM"),
           "a negative max_length is an error");
    f = s;
    f.options.legend.marker_size = 1.0f;
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_LEGEND"),
           "a tiny legend marker is an error");
    f = s;
    f.options.data_labels.offset = 100.0f;
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_DATA_LABELS"),
           "a huge data label offset is an error");
    f = s;
    f.type = ChartType::Pie;
    f.options.data_labels.enabled = true;
    expect(has_code(validate_chart_options(f), "TESSERA_CHART_TEXT_IGNORED",
                    ChartDiagnosticSeverity::Warning),
           "data labels on a pie are a warning");
}

std::uint8_t alpha_at(const OptionsChartRaster& r, float x, float y) {
    const auto px = static_cast<std::size_t>(std::lround(y)) * r.width() +
                    static_cast<std::size_t>(std::lround(x));
    return r.pixels()[px * 4 + 3];
}

void raster_pixels() {
    NullRasterizer rasterizer;
    OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = bars(true);
    config.spec.options.title.text = "Revenue";
    config.spec.options.data_labels.enabled = true;
    config.spec.options.animations.enabled = true;
    config.spec.options.animations.speed_ms = 100;
    config.text = ctx();
    OptionsChartRaster raster(rasterizer, config);
    const ChartRasterUpdate first = raster.update();
    expect(first.changed && !first.failed, "an options chart with text draws");
    const ChartTextRun* title = find_run(raster.scene().text.runs, "Revenue");
    expect(title != nullptr && alpha_at(raster, title->x + 6, title->y - 4) == 255,
           "the title's ink is in the image");
    const ChartTextRun* y_label = &raster.scene().text.runs.back();
    (void)y_label;
    expect(alpha_at(raster, 1, 1) == 0, "pixels away from any text are untouched");
    expect(raster.animating(), "the first draw animates");
    const ChartTextRun& label = raster.scene().data_labels.front();
    expect(alpha_at(raster, label.x, label.y - 3) == 0,
           "a data label is not drawn while the bars grow");
    raster.advance(1000.0);
    (void)raster.update();
    expect(!raster.animating() && alpha_at(raster, label.x, label.y - 3) == 255,
           "once the tween ends the data label is drawn");
    expect(alpha_at(raster, title->x + 6, title->y - 4) == 255, "the title stays");

    // A new spec rebuilds the text.
    ChartSpec next = config.spec;
    next.options.title.text = "Profit";
    next.options.animations.enabled = false;
    expect(raster.set_spec(next), "a text change is accepted");
    (void)raster.update();
    expect(find_run(raster.scene().text.runs, "Profit") != nullptr &&
               find_run(raster.scene().text.runs, "Revenue") == nullptr,
           "set_spec rebuilds the title");

    // Two independent rasters of the same spec give the same bytes.
    OptionsChartRaster a(rasterizer, config);
    OptionsChartRaster b(rasterizer, config);
    (void)a.update();
    (void)b.update();
    expect(std::equal(a.pixels().begin(), a.pixels().end(), b.pixels().begin()),
           "the same spec gives the same image");

    // Too small for text: the inset plot stays and nothing is drawn.
    OptionsChartConfig tiny = config;
    tiny.width = 60;
    tiny.height = 40;
    OptionsChartRaster small(rasterizer, tiny);
    (void)small.update();
    expect(small.scene().text.runs.empty() && near(small.scene().plot.x, 8),
           "a raster too small for the text keeps the plain plot");

    // The device scale: the same chart at 2x has twice the margins.
    OptionsChartConfig big = config;
    big.width = kW * 2;
    big.height = kH * 2;
    big.text = ctx(2.0f);
    OptionsChartRaster doubled(rasterizer, big);
    (void)doubled.update();
    expect(near(doubled.scene().plot.x, raster.scene().plot.x * 2, 0.05),
           "a 2x raster with scale 2 keeps the logical layout");
}

} // namespace

int main() {
    plot_and_ticks();
    formats();
    axes_by_type();
    titles_legend_describe();
    data_labels();
    validation();
    raster_pixels();
    if (g_failures == 0) {
        std::puts("chart_options_text_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
