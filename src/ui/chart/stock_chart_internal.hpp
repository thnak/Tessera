// SPDX-License-Identifier: MIT
//
// Private helpers of the StockChart translation units (stock_chart_scene.cpp: panes, axes and
// the scene; stock_chart_shapes.cpp: glyph, volume, band and line shapes). Not installed, not
// public API.

#pragma once

#include "tessera/ui/chart/stock_chart.hpp"

#include <span>
#include <vector>

namespace tessera::ui::chart::stock_detail {

using rendering::rhi::Rect;

[[nodiscard]] path::PathShape fill_shape(path::Rgba8 color);
[[nodiscard]] path::PathShape stroke_shape(path::Rgba8 color, float width);
[[nodiscard]] path::Rgba8 with_alpha(path::Rgba8 color, std::uint8_t alpha) noexcept;

void add_rect(path::Path& out, const Rect& rect);

// A one-pixel rule across `pane` at `at` (a y when horizontal, an x otherwise), snapped to the
// pixel grid; dashed along its length when `pattern` is not empty.
void add_rule(path::Path& out, const Rect& pane, float at, bool horizontal,
              std::span<const float> pattern);

// Open polyline runs through (xs[i], ys[i]); a NaN y ends the run, and a run of one point draws
// nothing.
void add_runs(path::Path& out, std::span<const float> xs, std::span<const float> ys);

// Closed polygons between an upper and a lower edge for each run where both are finite.
void add_bands(path::Path& out, std::span<const float> xs, std::span<const float> upper,
               std::span<const float> lower);

// Candle or OHLC shapes in draw order: wicks or stems, then bodies or ticks, down before up.
[[nodiscard]] std::vector<path::PathShape> candle_shapes(std::span<const StockCandle> candles,
                                                         const StockChartPalette& palette);

// Translucent volume bars, down then up.
[[nodiscard]] std::vector<path::PathShape> volume_shapes(std::span<const StockVolumeBar> bars,
                                                         const StockChartPalette& palette);

} // namespace tessera::ui::chart::stock_detail
