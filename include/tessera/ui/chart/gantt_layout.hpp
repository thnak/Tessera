// SPDX-License-Identifier: MIT
//
// Row and bar layout of a Gantt chart in plot pixels (y down): rows (group headers and tasks), one
// bar per task with its progress part, diamonds for milestones, group summary bars, dependency
// routes, non-working shading, timeline grid lines and the today marker. Text is not part of this
// unit: the task table and header labels are ordinary Tessera rows laid over the raster.
//
// Rows keep the task order; tasks of one group are gathered under the group's header row, groups in
// order of first appearance, ungrouped tasks (empty group) first-appearance ordered without a
// header. Everything is a pure function of the tasks and the options.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/time_zone.hpp"
#include "tessera/ui/chart/chart_time_view.hpp"
#include "tessera/ui/chart/gantt_calendar.hpp"
#include "tessera/ui/chart/gantt_graph.hpp"
#include "tessera/ui/chart/gantt_model.hpp"
#include "tessera/ui/chart/gantt_route.hpp"
#include "tessera/ui/chart/gantt_timeline.hpp"

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

inline constexpr std::uint32_t kGanttNoTask = std::numeric_limits<std::uint32_t>::max();

struct GanttLayoutOptions {
    ChartTimeView view;                        // the visible range, mapped across width
    tessera::time::TimeZone zone;              // civil days for shading and the grid
    const GanttCalendar* calendar = nullptr;   // null: no non-working shading
    GanttScale scale = GanttScale::Day;        // grid line unit
    std::optional<tessera::time::Instant> now; // today marker; no clock is read
    float width = 800.0f;
    float top = 0.0f; // y of the first row (room for a header above)
    float row_height = 28.0f;
    float bar_height = 16.0f;
    float summary_height = 6.0f;
    float min_bar_width = 2.0f; // a zero-length task stays visible
    float route_gap = 8.0f;
    float min_shading_day_px = 3.0f; // narrower days get no shading
    bool show_dependencies = true;
    bool mark_critical = true;
};

enum class GanttRowKind : std::uint8_t { Group, Task };

struct GanttRow {
    GanttRowKind kind = GanttRowKind::Task;
    std::uint32_t task = kGanttNoTask; // task index for a Task row
    std::uint32_t group = 0;           // index into GanttLayout::groups
    float y = 0.0f;
    float height = 0.0f;
};

struct GanttBar {
    std::uint32_t task = 0;
    std::uint32_t row = 0;
    tessera::rendering::rhi::Rect rect;     // the bar, or the diamond's bounding box
    tessera::rendering::rhi::Rect progress; // the done part of the bar; width 0 for none
    bool milestone = false;
    bool critical = false;
    bool visible = false; // overlaps 0..width
};

struct GanttGroupBar {
    std::uint32_t group = 0;
    std::uint32_t row = 0;
    tessera::rendering::rhi::Rect rect; // from the earliest start to the latest end of its tasks
};

struct GanttLayout {
    std::vector<GanttRow> rows;
    std::vector<std::string> groups; // by index; "" is the ungrouped set
    std::vector<GanttBar> bars;      // indexed by task
    std::vector<GanttGroupBar> group_bars;
    std::vector<GanttRoute> routes;
    std::vector<tessera::rendering::rhi::Rect> shading; // non-working spans
    std::vector<float> grid_x;                          // timeline cell boundaries inside the plot
    std::optional<float> today_x;
    float width = 0.0f;
    float content_height = 0.0f; // rows * row_height, at least one row
    bool acyclic = true;
    std::vector<GanttDiagnostic> diagnostics;
    GanttCriticalPath critical_path;
};

[[nodiscard]] GanttLayout layout_gantt(std::span<const GanttTask> tasks,
                                       const GanttLayoutOptions& options);

} // namespace tessera::ui::chart
