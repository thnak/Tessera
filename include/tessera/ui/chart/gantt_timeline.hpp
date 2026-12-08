// SPDX-License-Identifier: MIT
//
// Timeline header of a Gantt chart: day, week (Monday), month, quarter and year cells placed in the
// zone's civil calendar over a ChartTimeView, so a day is 23, 24 or 25 hours across a DST change
// and cells start at local midnight. Also the today marker position from an explicit `now` (no
// clock).

#pragma once

#include "tessera/time/date_only.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/time_zone.hpp"
#include "tessera/ui/chart/chart_time_view.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace tessera::ui::chart {

enum class GanttScale : std::uint8_t { Day, Week, Month, Quarter, Year };

struct GanttTimelineCell {
    tessera::time::Instant start;
    tessera::time::Instant end;
    tessera::time::DateOnly date; // the first civil day of the cell
    GanttScale unit = GanttScale::Day;
};

// Cells that overlap the view, in order; the first may start before the view. Stops after
// kMaxGanttCells (gantt_calendar.hpp). Empty when the zone cannot resolve the view's origin.
[[nodiscard]] std::vector<GanttTimelineCell>
gantt_timeline_cells(const ChartTimeView& view, GanttScale unit,
                     const tessera::time::TimeZone& zone);

// The finest scale whose cells are at least `min_cell_px` wide across `width_px` (nominal cell
// lengths of 1, 7, 30, 91 and 365 days); Year when none is.
[[nodiscard]] GanttScale gantt_scale_for_pixels(const ChartTimeView& view, double width_px,
                                                double min_cell_px) noexcept;

// The x of `now` in [0, width_px]; nullopt when it lies outside the view.
[[nodiscard]] std::optional<double>
gantt_today_x(const ChartTimeView& view, tessera::time::Instant now, double width_px) noexcept;

} // namespace tessera::ui::chart
