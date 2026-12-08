// SPDX-License-Identifier: MIT
//
// Text of the StockChart (docs/design/chart-companion-types.md section 2): the labels a raster
// draws over its panes, built from a StockChartScene and measured with a ChartTextBackend. Pure:
// the same scene, context and palette give the same runs on every host.
//
// - price labels: left of the price pane, at the price ticks, thinned so they do not touch.
// - volume label: the largest volume (compact, "1.2K") at the top of the volume pane.
// - RSI labels: 70 and 30 left of the RSI pane, plus the pane name.
// - pane names: "RSI 14" and "MACD 12 26 9" at the top left of their panes.
// - legend: the overlay indicators ("SMA 20") in their line colours, top left of the price pane.
// - time labels: below the lowest pane at the time ticks (chart_time_label), thinned and kept
//   inside the image.
//
// Margins: the raster first builds the scene with no inset, asks stock_chart_text_inset how much
// room the labels need, then builds the scene again with that inset.

#pragma once

#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/stock_chart.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tessera::ui::chart {

// The left margin for the widest price label and the bottom margin for the time labels. Zero when
// the context has no backend.
[[nodiscard]] StockTextInset stock_chart_text_inset(const StockChartSpec& spec,
                                                    const StockChartScene& probe,
                                                    const ChartTextContext& context);

// The text palette of a chart: companion_text_palette for the spec's theme, with the indicator
// colours as the series.
[[nodiscard]] ChartTextPalette stock_chart_text_palette(const StockChartSpec& spec);

// Runs in draw order for a scene built with the inset above, in raster pixels of a raster `width`
// wide (time labels are kept inside it). Empty for an empty scene or a context with no backend.
[[nodiscard]] std::vector<ChartTextRun> stock_chart_text_runs(const StockChartSpec& spec,
                                                              const StockChartScene& scene,
                                                              const ChartTextContext& context,
                                                              const ChartTextPalette& palette,
                                                              std::uint32_t width);

// "SMA 20", "EMA 12", "Bollinger 20 2", "RSI 14", "MACD 12 26 9", "VWAP".
[[nodiscard]] std::string stock_indicator_name(const StockIndicatorSpec& spec);

// The crosshair readout as tooltip lines: the bar time, open and high, low and close, volume and
// change. Prices use format_chart_value, so tests and hosts agree.
[[nodiscard]] std::vector<std::string> stock_readout_lines(const StockReadout& readout,
                                                           const StockChartSpec& spec);

} // namespace tessera::ui::chart
