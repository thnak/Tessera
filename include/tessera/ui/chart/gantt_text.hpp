// SPDX-License-Identifier: MIT
//
// Text of the GanttChart (docs/design/chart-companion-types.md section 4): the timeline header
// labels, the task and group names and the milestone labels, as positioned runs over the raster of
// gantt_raster.hpp, plus the task readout lines. Pure: the same layout and tasks give the same
// runs.
//
//   header      one label per timeline cell of the options' scale ("5" for a day, "Sep 5" for a
//               week, "Sep" for a month, "Q3 2026", "2026"), centred in the cell, kept only when it
//               fits the cell
//   task names  to the right of the bar; when the bar's right side has no room, to its left; when
//               neither has, inside the bar, cut to fit
//   groups      the group name beside the summary bar, in the text colour
//
// The layout must come from layout_gantt with the same view and width, and `header_height` is its
// `top` option: the header labels sit in the band above the first row.

#pragma once

#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/chart_time_view.hpp"
#include "tessera/ui/chart/gantt_draw.hpp"
#include "tessera/ui/chart/gantt_layout.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct GanttTextOptions {
    ChartTimeView view;           // the layout's visible range
    tessera::time::TimeZone zone; // civil calendar of the header labels
    GanttScale scale = GanttScale::Day;
    float header_height = 0.0f; // GanttLayoutOptions::top; 0 draws no header labels
    float font_size = 11.0f;
    bool show_names = true;
};

// `style` supplies the bar colours the inside-the-bar fallback contrasts against. `tasks` must be
// the span the layout was made from.
[[nodiscard]] std::vector<ChartTextRun>
gantt_text_runs(const GanttLayout& layout, std::span<const GanttTask> tasks,
                const GanttTextOptions& options, const GanttStyle& style,
                const ChartTextContext& context, const ChartTextPalette& palette);

// "5", "Sep 5", "Sep" (and "Sep 2026" for the first month cell and a January), "Q3 2026" or "2026".
[[nodiscard]] std::string gantt_cell_label(const GanttTimelineCell& cell, bool first_cell);

// The readout of a task: its name, the dates (a milestone shows one), the progress, and the
// critical path mark.
[[nodiscard]] std::vector<std::string>
gantt_task_lines(const GanttTask& task, const tessera::time::TimeZone& zone, bool critical);

} // namespace tessera::ui::chart
