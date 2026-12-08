// SPDX-License-Identifier: MIT
//
// Gantt text (gantt_text.hpp): header cell labels, task and group names with their right, left and
// inside placement, the cell label rules, the task readout and the raster overlay (text takes part
// in the retained raster's change check). A block font makes every width exact.

#include "chart_text_support.hpp"
#include "gantt_test_support.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/gantt_raster.hpp"
#include "tessera/ui/chart/gantt_text.hpp"

#include <algorithm>
#include <cmath>
#include <expected>

namespace {

namespace ct = tessera::test::chart_text;
namespace gt = tessera::gantt_test;
namespace chart = tessera::ui::chart;
using ct::expect;

constexpr float kHeader = 24.0f;

class NullRasterizer final : public tessera::rendering::path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "null";
    }
    [[nodiscard]] std::expected<tessera::rendering::path::RasterStats,
                                tessera::rendering::path::RasterError>
    rasterize(std::span<const tessera::rendering::path::PathShape>,
              const tessera::rendering::path::RasterTarget&) override {
        return tessera::rendering::path::RasterStats{};
    }
};

std::vector<chart::GanttTask> sample() {
    std::vector<chart::GanttTask> t{
        gt::task("a", 0, 2, 0.5f, "Design"), gt::task("b", 2, 1, 0.0f, "Design"),
        gt::task("tail", 13, 1, 0.0f, "Build"), gt::task("m", 6, 0, 0.0f, "Build")};
    t[3].milestone = true;
    gt::after(t[1], "a");
    return t;
}

chart::GanttLayoutOptions layout_options() {
    chart::GanttLayoutOptions o;
    o.view = chart::ChartTimeView{gt::day(0), 14 * gt::kDay}; // 50 px per day over 700 px
    o.width = 700.0f;
    o.top = kHeader;
    return o;
}

chart::GanttTextOptions text_options() {
    chart::GanttTextOptions o;
    o.view = layout_options().view;
    o.header_height = kHeader;
    return o;
}

const chart::GanttRow& row_of(const chart::GanttLayout& l, std::uint32_t task) {
    return *std::ranges::find_if(l.rows, [&](const chart::GanttRow& r) {
        return r.kind == chart::GanttRowKind::Task && r.task == task;
    });
}

void header_labels() {
    ct::BlockBackend backend;
    const auto tasks = sample();
    const auto layout = chart::layout_gantt(tasks, layout_options());
    const chart::ChartTextPalette pal = chart::companion_text_palette(false);
    auto o = text_options();
    o.show_names = false;
    const auto runs = chart::gantt_text_runs(layout, tasks, o, {}, {&backend, 1.0f}, pal);
    expect(runs.size() == 14 || runs.size() == 15, "one label per day cell");
    expect(ct::find_run(runs, "5") != nullptr && ct::near(ct::find_run(runs, "5")->x, 25.0) &&
               ct::find_run(runs, "5")->anchor == chart::ChartTextAnchor::Middle,
           "the first day is centred in its cell");
    expect(ct::find_run(runs, "18") != nullptr && ct::near(ct::find_run(runs, "18")->x, 675.0),
           "the last day");
    const bool in_band = std::ranges::all_of(
        runs, [](const chart::ChartTextRun& r) { return r.y > 0.0f && r.y < kHeader; });
    expect(in_band, "header labels sit in the band above the rows");
    o.scale = chart::GanttScale::Week;
    const auto weeks = chart::gantt_text_runs(layout, tasks, o, {}, {&backend, 1.0f}, pal);
    expect(ct::find_run(weeks, "Jan 5") != nullptr && ct::find_run(weeks, "Jan 12") != nullptr,
           "week labels name the Monday");
    o.header_height = 0.0f;
    expect(chart::gantt_text_runs(layout, tasks, o, {}, {&backend, 1.0f}, pal).empty(),
           "no header band, no header labels");
    o = text_options();
    o.view.span_us = 400 * gt::kDay;
    o.scale = chart::GanttScale::Day;
    const auto narrow = chart::gantt_text_runs(chart::layout_gantt(tasks, layout_options()), tasks,
                                               o, {}, {&backend, 1.0f}, pal);
    expect(narrow.size() < 14, "a label wider than its cell is dropped");
}

void names() {
    ct::BlockBackend backend;
    const auto tasks = sample();
    const auto layout = chart::layout_gantt(tasks, layout_options());
    const chart::ChartTextPalette pal = chart::companion_text_palette(false);
    auto o = text_options();
    o.header_height = 0.0f;
    const auto runs = chart::gantt_text_runs(layout, tasks, o, {}, {&backend, 1.0f}, pal);
    const auto* a = ct::find_run(runs, "a");
    const auto& a_bar = layout.bars[0];
    expect(a != nullptr && a->anchor == chart::ChartTextAnchor::Start &&
               ct::near(a->x, a_bar.rect.right() + 4.0) &&
               ct::near(a->y, row_of(layout, 0).y + 0.5 * row_of(layout, 0).height + 3.3),
           "a name sits right of its bar, centred on the row");
    const auto* tail = ct::find_run(runs, "tail");
    expect(tail != nullptr && tail->anchor == chart::ChartTextAnchor::End &&
               ct::near(tail->x, layout.bars[2].rect.x - 4.0),
           "a name with no room on the right goes left of the bar");
    const auto* milestone = ct::find_run(runs, "m");
    expect(milestone != nullptr && milestone->x > layout.bars[3].rect.right(),
           "a milestone is named beside its diamond");
    const auto* group = ct::find_run(runs, "Design");
    expect(group != nullptr && group->color.r == pal.text.r, "groups are named in the text colour");
    expect(chart::gantt_text_runs(layout, tasks, o, {}, {}, pal).empty(), "no backend, no runs");
    o.show_names = false;
    expect(chart::gantt_text_runs(layout, tasks, o, {}, {&backend, 1.0f}, pal).empty(),
           "names can be turned off");
    // A bar that fills the width has no outside room: the name goes inside, cut to fit.
    std::vector<chart::GanttTask> wide{gt::task("a very long task name", 0, 14, 1.0f)};
    const auto wide_layout = chart::layout_gantt(wide, layout_options());
    o.show_names = true;
    const auto inside = chart::gantt_text_runs(wide_layout, wide, o, {}, {&backend, 1.0f}, pal);
    expect(inside.size() == 1 && inside[0].anchor == chart::ChartTextAnchor::Start &&
               inside[0].x > wide_layout.bars[0].rect.x &&
               backend.width(inside[0].text, inside[0].px) <= wide_layout.bars[0].rect.width,
           "a name with room nowhere else is drawn inside the bar");
    expect(inside[0].color.r == 255, "and contrasts with the bar colour");
}

void cell_labels() {
    const auto date = [](int y, int m, int d) { return *tessera::time::DateOnly::make(y, m, d); };
    const auto cell = [&](chart::GanttScale unit, tessera::time::DateOnly d) {
        chart::GanttTimelineCell c;
        c.unit = unit;
        c.date = d;
        return c;
    };
    expect(chart::gantt_cell_label(cell(chart::GanttScale::Day, date(2026, 2, 9)), false) == "9",
           "day cell");
    expect(chart::gantt_cell_label(cell(chart::GanttScale::Week, date(2026, 2, 9)), false) ==
               "Feb 9",
           "week cell");
    expect(chart::gantt_cell_label(cell(chart::GanttScale::Month, date(2026, 2, 1)), false) ==
               "Feb",
           "month cell");
    expect(chart::gantt_cell_label(cell(chart::GanttScale::Month, date(2026, 2, 1)), true) ==
               "Feb 2026",
           "the first month cell carries the year");
    expect(chart::gantt_cell_label(cell(chart::GanttScale::Month, date(2027, 1, 1)), false) ==
               "Jan 2027",
           "a January carries the year");
    expect(chart::gantt_cell_label(cell(chart::GanttScale::Quarter, date(2026, 4, 1)), false) ==
               "Q2 2026",
           "quarter cell");
    expect(chart::gantt_cell_label(cell(chart::GanttScale::Year, date(2026, 1, 1)), false) ==
               "2026",
           "year cell");
}

void task_lines() {
    const tessera::time::TimeZone zone;
    auto t = gt::task("design", 0, 3, 0.4f);
    t.label = "Design";
    const auto lines = chart::gantt_task_lines(t, zone, true);
    expect(lines.size() == 4 && lines[0] == "Design" && lines[1] == "2026-01-05 to 2026-01-08" &&
               lines[2] == "Progress 40%" && lines[3] == "Critical path",
           "the readout of a task");
    t.milestone = true;
    t.end = t.start;
    const auto m = chart::gantt_task_lines(t, zone, false);
    expect(m.size() == 2 && m[1] == "Milestone 2026-01-05", "the readout of a milestone");
    t.label.clear();
    expect(chart::gantt_task_lines(t, zone, false)[0] == "design", "the id stands in for a label");
}

void raster_overlay() {
    ct::BlockBackend backend;
    NullRasterizer rasterizer;
    const auto tasks = sample();
    const auto layout = chart::layout_gantt(tasks, layout_options());
    const chart::ChartTextPalette pal = chart::companion_text_palette(false);
    const auto runs =
        chart::gantt_text_runs(layout, tasks, text_options(), {}, {&backend, 1.0f}, pal);
    chart::GanttRaster raster(rasterizer, 700, 140);
    const chart::GanttStyle style;
    expect(raster.update(layout, style).changed && raster.draw_count() == 1, "the plain draw");
    const auto count_ink = [&] {
        std::size_t n = 0;
        for (std::size_t i = 0; i + 3 < raster.pixels().size(); i += 4) {
            n += raster.pixels()[i] != 255 ? 1U : 0U;
        }
        return n;
    };
    expect(count_ink() == 0, "the plain image is blank");
    const chart::ChartTextOverlay overlay{&backend, runs};
    expect(raster.update(layout, style, overlay).changed && raster.draw_count() == 2 &&
               count_ink() > 100,
           "adding text redraws and puts ink on the image");
    expect(!raster.update(layout, style, overlay).changed && raster.draw_count() == 2,
           "the same text does not redraw");
    std::vector<chart::ChartTextRun> moved = runs;
    moved[0].x += 3.0f;
    expect(raster.update(layout, style, {&backend, moved}).changed && raster.draw_count() == 3,
           "moved text redraws");
    expect(raster.update(layout, style).changed && count_ink() == 0,
           "dropping the text redraws without it");
}

} // namespace

int main() {
    header_labels();
    names();
    cell_labels();
    task_lines();
    raster_overlay();
    return ct::g_failures == 0 ? 0 : 1;
}
