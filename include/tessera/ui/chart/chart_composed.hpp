// SPDX-License-Identifier: MIT
//
// Composed (mixed) charts of the options record (docs/design/chart-axes-composition.md): columns,
// lines and areas in one plot, each series on the value axis it names, with logarithmic, reversed
// and opposite axes, per-point colours and stacked variants. A spec is composed when it uses any of
// those options; a plain bar, line or area spec keeps the original scene builders and is unchanged.
//
// This header is the vocabulary the scene, the tooltip and the interaction overlay share; the scene
// builder itself is private to the options chart.

#pragma once

#include "tessera/ui/chart/chart_options.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui::chart {

enum class ChartSeriesKind : std::uint8_t { Bar, Line, Area };

// A tick label run that follows its tick when the axis rescales: the index of the run in
// ChartTextLayout::runs, the axis and the tick value.
struct ChartTickLabelRef {
    std::size_t run = 0;
    std::size_t axis = 0;
    double value = 0.0;
};

// True when `spec` (a bar, line or area spec) uses a series type, a further value axis, a log,
// reversed or opposite axis, tick placement On, a reversed or opposite x axis, per-point or
// distributed colours, fill colours or opacities, or stacked areas.
[[nodiscard]] bool chart_is_composed(const ChartSpec& spec) noexcept;

// The kind series `series` is drawn as: its own type when that is a bar, line or area, else the
// spec's type (a line for any other spec type).
[[nodiscard]] ChartSeriesKind chart_series_kind(const ChartSpec& spec, std::size_t series) noexcept;
[[nodiscard]] bool chart_has_kind(const ChartSpec& spec, ChartSeriesKind kind) noexcept;

// 1 plus options.extra_yaxes; the axis a series reads, clamped to a valid index; and the options of
// axis `axis` (0 is options.yaxis).
[[nodiscard]] std::size_t chart_axis_count(const ChartSpec& spec) noexcept;
[[nodiscard]] std::size_t chart_series_axis(const ChartSpec& spec, std::size_t series) noexcept;
[[nodiscard]] const ChartYAxisOptions& chart_y_axis_options(const ChartSpec& spec,
                                                            std::size_t axis) noexcept;

// Appends the diagnostics of the composition options. Codes:
//   TESSERA_CHART_SERIES_TYPE      a series type that is not bar, line or area (error), or a series
//                                  type on a spec type that cannot be composed (warning)
//   TESSERA_CHART_Y_AXIS_INDEX     a series names a value axis that does not exist
//   TESSERA_CHART_AXIS_LOG         a log base outside (1, 1e6], or a forced log bound at or below 0
//   TESSERA_CHART_LOG_NON_POSITIVE a log axis series holds values at or below 0, drawn as gaps
//                                  (warning)
//   TESSERA_CHART_AXIS_IGNORED     an axis option the chart cannot honour: a log axis under a 100%
//                                  stack, opposite or extra axes under horizontal bars, tick
//                                  placement On with bars, axis options on a scatter, pie or donut
//                                  chart (warning)
//   TESSERA_CHART_MONOCHROME       steps outside 2..24 or an intensity outside 0..1
//   TESSERA_CHART_POINT_COLORS     more point colours than categories (warning)
void validate_chart_composition(const ChartSpec& spec, std::vector<ChartDiagnostic>& out);

} // namespace tessera::ui::chart
