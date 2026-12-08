// SPDX-License-Identifier: MIT
//
// The animation half of the options chart (docs/design/chart-apexcharts-parity.md section 3): the
// scene to ChartTween record mapping and the shapes drawn from tweened records. Pure functions:
// no rasterizer, no clock. OptionsChartRaster composes them with a ChartTween.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_tween.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace tessera::ui::chart {

// A tween key is the source index of an item: series * kOptionsChartKeyStride + the category (bar)
// or point (scatter, bubble) index, so an item keeps its key when other items come and go. A
// series holds at most kOptionsChartKeyStride items.
inline constexpr std::size_t kOptionsChartKeyStride = std::size_t{1} << 20;

[[nodiscard]] constexpr std::size_t options_chart_key(std::size_t series,
                                                      std::size_t index) noexcept {
    return series * kOptionsChartKeyStride + index;
}

// The tween identity of the series drawn in slot `slot` (its ChartSeriesSpec::key, else the slot),
// and the slot drawing identity `id` (nullopt when that series is not drawn, e.g. hidden).
[[nodiscard]] std::size_t options_chart_series_id(const ChartSpec& spec, std::size_t slot) noexcept;
[[nodiscard]] std::optional<std::size_t> options_chart_series_slot(const ChartSpec& spec,
                                                                   std::size_t id) noexcept;

// One record per drawn bar or mark of the final scene (rect in raster pixels for bars, centre and
// radius for marks), in scene order.
[[nodiscard]] std::vector<ChartTweenRecord> options_chart_records(const OptionsChartScene& scene);

// Where bars grow from; marks grow from radius 0 and ignore it.
[[nodiscard]] ChartTweenBaseline options_chart_baseline(const OptionsChartScene& scene);

// The shapes of one animation frame: the scene's grid and axes, then the marks of 'records' (a
// tween's output, Leaving records included) with their opacity. Fully opaque records of a series
// share one shape, exactly as the static scene builds it, so records equal to the final scene give
// shapes equal to scene.shapes.
[[nodiscard]] std::vector<path::PathShape>
options_chart_animated_shapes(const ChartSpec& spec, const OptionsChartScene& scene,
                              std::span<const ChartTweenRecord> records);

// The same frame with the held states applied (docs/design/chart-states.md): the hover filter and
// the dim of the other items by each record's emphasis, the selected items under the active
// filter, and the dimmed series of a legend highlight. Line and area records are one per point
// (center.x, y): the frame draws the series through them, cut at `reveal` (0..1, the tween's
// line_progress) and with a marker on every emphasised or selected point.
//
// A composed chart (scene.composed) draws its own grid and content (states are not applied to it);
// `axes`, when not empty, are the in-between value axes of a rescale tween (chart_axis_tween.hpp)
// the grid is drawn with.
[[nodiscard]] std::vector<path::PathShape>
options_chart_animated_shapes(const ChartSpec& spec, const OptionsChartScene& scene,
                              std::span<const ChartTweenRecord> records,
                              const OptionsChartStateView& view,
                              std::span<const ChartAxis> axes = {});

// A line or area frame at `reveal` of the initial draw (1 once it ends).
[[nodiscard]] std::vector<path::PathShape>
options_chart_line_shapes(const ChartSpec& spec, const OptionsChartScene& scene,
                          std::span<const ChartTweenRecord> records, float reveal,
                          const OptionsChartStateView& view);

} // namespace tessera::ui::chart
