// SPDX-License-Identifier: MIT
// Composed (mixed) options charts, text half (docs/design/chart-axes-composition.md sections 1 and
// 2): the axis tick labels and titles of a second and an opposite axis, and the description.

#include "chart_composed_support.hpp"

#include <algorithm>
#include <cmath>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::composed;
using tessera::rendering::rhi::Rect;

void text() {
    const ChartSpec spec = combo();
    const OptionsChartScene sc = scene_of(spec, 480, 320, true);
    const Rect& plot = sc.plot;
    int right = 0;
    int left = 0;
    const ChartTextRun* title = nullptr;
    for (const ChartTextRun& r : sc.text.runs) {
        right += (r.anchor == ChartTextAnchor::Start && r.x >= plot.right() && r.rotation == 0.0f)
                     ? 1
                     : 0;
        left += (r.anchor == ChartTextAnchor::End && r.x < plot.x) ? 1 : 0;
        if (r.text == "Margin %") {
            title = &r;
        }
    }
    expect(right == static_cast<int>(sc.axes[1].ticks.size()) && left > 0,
           "tick labels on both sides");
    expect(title != nullptr && title->rotation == 90.0f && title->x > plot.right(),
           "the right axis title is rotated and outside the plot");
    expect(sc.tick_labels.size() == static_cast<std::size_t>(left + right),
           "every tick label can follow its tick");
    bool texts = true;
    for (const ChartTickLabelRef& ref : sc.tick_labels) {
        texts = texts && ref.run < sc.text.runs.size() && ref.axis < sc.axes.size() &&
                sc.axes[ref.axis].contains(ref.value);
    }
    expect(texts, "tick label refs name a run, an axis and a tick");
    ChartSpec single = spec;
    single.options.extra_yaxes.clear();
    single.series[1].y_axis = 0;
    single.options.yaxis.title.text.clear();
    expect(scene_of(single, 480, 320, true).plot.width > plot.width,
           "the right axis takes room from the plot");
    expect(sc.plot.right() + 8.0f < 480.0f, "everything stays inside the image");
    for (const ChartTextRun& r : sc.text.runs) {
        if (r.rotation == 0.0f) {
            const float w = backend().width(r.text, r.px);
            const float l = r.anchor == ChartTextAnchor::Middle
                                ? r.x - w * 0.5f
                                : (r.anchor == ChartTextAnchor::End ? r.x - w : r.x);
            expect(l >= 0.0f && l + w <= 480.0f, "a horizontal run is inside the image");
        }
    }

    ChartSpec both = spec;
    both.options.extra_yaxes.push_back(both.options.extra_yaxes[0]);
    both.options.extra_yaxes[1].title.text = "Third";
    both.series.push_back(series("Third", {1, 2, 3, 4}, ChartType::Line, 2));
    const OptionsChartScene bs = scene_of(both, 560, 320, true);
    bool shifted = false;
    for (const ChartTextRun& r : bs.text.runs) {
        shifted = shifted || (r.text == "Third" && r.x > bs.plot.right() + 40.0f);
    }
    expect(shifted && !bs.overlay.empty(),
           "a second right axis is a column further out, with its own rule");

    ChartSpec opp = plain_line({1, 2, 3});
    opp.options.yaxis.opposite = true;
    const OptionsChartScene os = scene_of(opp, 400, 260, true);
    int on_left = 0;
    int on_right = 0;
    for (const ChartTextRun& r : os.text.runs) {
        on_left += (r.anchor == ChartTextAnchor::End && r.x < os.plot.x) ? 1 : 0;
        on_right += (r.anchor == ChartTextAnchor::Start && r.x >= os.plot.right()) ? 1 : 0;
    }
    expect(on_left == 0 && on_right > 0, "an opposite y axis moves its labels to the right");

    ChartSpec top = plain_line({1, 2, 3});
    top.options.xaxis.opposite = true;
    top.options.xaxis.title.text = "Month";
    top.options.legend.show = false;
    const OptionsChartScene ts = scene_of(top, 400, 260, true);
    const ChartTextRun* a = nullptr;
    const ChartTextRun* m = nullptr;
    for (const ChartTextRun& r : ts.text.runs) {
        a = r.text == "A" ? &r : a;
        m = r.text == "Month" ? &r : m;
    }
    expect(a != nullptr && a->y < ts.plot.y && m != nullptr && m->y < a->y,
           "an opposite x axis puts labels and title above the plot");
    expect(a != nullptr && !tessera::test::chart_text::find_run(ts.text.runs, "B")->text.empty(),
           "all category labels are there");

    ChartSpec log = plain_line({10, 100, 1000, 10000});
    log.options.yaxis.scale = ChartAxisScale::Log;
    const OptionsChartScene ls = scene_of(log, 400, 260, true);
    expect(tessera::test::chart_text::find_run(ls.text.runs, "1000") != nullptr &&
               tessera::test::chart_text::find_run(ls.text.runs, "10000") != nullptr,
           "log ticks are labelled with their values");
    ChartSpec small = plain_line({0.01, 0.1, 1});
    small.options.yaxis.scale = ChartAxisScale::Log;
    expect(tessera::test::chart_text::find_run(scene_of(small, 400, 260, true).text.runs, "0.01") !=
               nullptr,
           "fractional log ticks keep the digits they need");
    expect(scene_of(spec, 480, 320, true).text.runs.size() == sc.text.runs.size(),
           "the text is deterministic");

    ChartSpec labels = combo();
    labels.options.data_labels.enabled = true;
    const OptionsChartScene dl = scene_of(labels, 480, 320, true);
    expect(dl.data_labels.size() >= 8, "data labels for columns and line points");
}

void description() {
    ChartSpec s = combo();
    s.options.yaxis.scale = ChartAxisScale::Log;
    s.options.extra_yaxes[0].scale = ChartAxisScale::Log;
    const std::string d = describe_options_chart(s);
    expect(d.find("combination chart") != std::string::npos &&
               d.find("Revenue: columns,") != std::string::npos &&
               d.find("Margin: line on y axis 2,") != std::string::npos &&
               d.find("Trend: area,") != std::string::npos &&
               d.find("Q1 100") != std::string::npos &&
               d.find("Y axis 2: Margin %.") != std::string::npos &&
               d.find("The y axis is logarithmic.") != std::string::npos &&
               d.find("Y axis 2 is logarithmic.") != std::string::npos,
           "the description names the kinds, axes, scales and every point");
    ChartSpec p;
    p.type = ChartType::Bar;
    p.series = {series("a", {1})};
    expect(describe_options_chart(p).find("bar chart") == 0,
           "a plain chart is described as before");
}

} // namespace

int main() {
    text();
    description();
    return finish("chart_composed_text");
}
