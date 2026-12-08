// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/gantt_text.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

using rendering::path::Rgba8;
using rendering::rhi::Rect;

Rgba8 contrast(Rgba8 fill) {
    const int luma = (fill.r * 299 + fill.g * 587 + fill.b * 114) / 1000;
    return luma > 150 ? Rgba8{15, 23, 42, 255} : Rgba8{255, 255, 255, 255};
}

struct Metrics {
    const ChartTextBackend& backend;
    float px;
    float ascent;
    float descent;
    float gap;
    float margin;
};

// A run of `text` right of, else left of, else inside the box [x, x + w) of a bar centred on
// `mid_y`; nothing when even the inside has no room.
void place_name(const Metrics& m, const std::string& text, const Rect& box, float mid_y,
                float plot_width, Rgba8 outside, Rgba8 fill, std::vector<ChartTextRun>& out) {
    if (text.empty()) {
        return;
    }
    const float baseline = mid_y + 0.5f * (m.ascent - m.descent);
    const float width = m.backend.width(text, m.px);
    if (box.right() + m.gap + width <= plot_width - m.margin) {
        out.push_back(chart_text_run(text, m.px, box.right() + m.gap, baseline,
                                     ChartTextAnchor::Start, outside));
    } else if (box.x - m.gap - width >= m.margin) {
        out.push_back(
            chart_text_run(text, m.px, box.x - m.gap, baseline, ChartTextAnchor::End, outside));
    } else {
        const std::string fitted = chart_text_fit(m.backend, text, m.px, box.width - 2.0f * m.gap);
        if (!fitted.empty()) {
            out.push_back(chart_text_run(fitted, m.px, box.x + m.gap, baseline,
                                         ChartTextAnchor::Start, contrast(fill)));
        }
    }
}

void header(const GanttLayout& layout, const GanttTextOptions& o, const Metrics& m,
            const ChartTextPalette& palette, std::vector<ChartTextRun>& out) {
    if (o.header_height <= 0.0f) {
        return;
    }
    const auto cells = gantt_timeline_cells(o.view, o.scale, o.zone);
    const double width = layout.width;
    const float baseline = 0.5f * o.header_height + 0.5f * (m.ascent - m.descent);
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const float x0 = std::max(0.0f, static_cast<float>(o.view.to_pixel(cells[i].start, width)));
        const float x1 =
            std::min(layout.width, static_cast<float>(o.view.to_pixel(cells[i].end, width)));
        const std::string text = gantt_cell_label(cells[i], i == 0);
        if (text.empty() || x1 <= x0 || m.backend.width(text, m.px) > x1 - x0 - m.gap) {
            continue;
        }
        out.push_back(chart_text_run(text, m.px, 0.5f * (x0 + x1), baseline,
                                     ChartTextAnchor::Middle, palette.muted));
    }
}

} // namespace

std::string gantt_cell_label(const GanttTimelineCell& cell, bool first_cell) {
    const std::string month(chart_month_name(cell.date.month()));
    const std::string year = std::to_string(cell.date.year());
    switch (cell.unit) {
    case GanttScale::Day:
        return std::to_string(cell.date.day());
    case GanttScale::Week:
        return month + " " + std::to_string(cell.date.day());
    case GanttScale::Month:
        return first_cell || cell.date.month() == 1 ? month + " " + year : month;
    case GanttScale::Quarter:
        return "Q" + std::to_string((cell.date.month() - 1) / 3 + 1) + " " + year;
    case GanttScale::Year:
        return year;
    }
    return {};
}

std::vector<ChartTextRun> gantt_text_runs(const GanttLayout& layout,
                                          std::span<const GanttTask> tasks,
                                          const GanttTextOptions& options, const GanttStyle& style,
                                          const ChartTextContext& context,
                                          const ChartTextPalette& palette) {
    std::vector<ChartTextRun> runs;
    if (context.backend == nullptr) {
        return runs;
    }
    const float scale = context.scale > 0.0f ? context.scale : 1.0f;
    const float px = options.font_size * scale;
    const Metrics m{
        *context.backend, px,          context.backend->ascent(px), context.backend->descent(px),
        4.0f * scale,     2.0f * scale};
    header(layout, options, m, palette, runs);
    if (!options.show_names) {
        return runs;
    }
    for (const GanttRow& row : layout.rows) {
        const float mid_y = row.y + 0.5f * row.height;
        if (row.kind == GanttRowKind::Task && row.task < tasks.size() &&
            row.task < layout.bars.size()) {
            const GanttBar& bar = layout.bars[row.task];
            if (bar.visible) {
                place_name(m, tasks[row.task].label, bar.rect, mid_y, layout.width, palette.text,
                           bar.critical ? style.critical : style.bar, runs);
            }
        }
    }
    for (const GanttGroupBar& group : layout.group_bars) {
        if (group.group < layout.groups.size() && group.row < layout.rows.size()) {
            const GanttRow& row = layout.rows[group.row];
            place_name(m, layout.groups[group.group], group.rect, row.y + 0.5f * row.height,
                       layout.width, palette.text, style.group, runs);
        }
    }
    return runs;
}

std::vector<std::string> gantt_task_lines(const GanttTask& task,
                                          const tessera::time::TimeZone& zone, bool critical) {
    std::vector<std::string> lines;
    lines.push_back(task.label.empty() ? task.id : task.label);
    if (task.milestone) {
        lines.push_back("Milestone " + chart_date_text(task.start, zone));
    } else {
        lines.push_back(chart_date_text(task.start, zone) + " to " +
                        chart_date_text(task.end, zone));
        lines.push_back("Progress " +
                        std::to_string(static_cast<int>(std::lround(task.progress * 100.0f))) +
                        "%");
    }
    if (critical) {
        lines.push_back("Critical path");
    }
    return lines;
}

} // namespace tessera::ui::chart
