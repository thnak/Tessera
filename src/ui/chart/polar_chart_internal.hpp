// SPDX-License-Identifier: MIT
//
// The text half of PolarChartRaster (polar_chart_text.cpp): the plot the title and legend leave,
// the legend swatch shapes and the label runs. Private: not installed, not public API.

#pragma once

#include "tessera/ui/chart/chart_polar.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"

#include <span>
#include <vector>

namespace tessera::ui::chart::detail {

// The title, subtitle and legend layout. `hidden` marks hidden legend items (struck through). A
// raster too small for any text, or a context without a backend, gives an empty layout and the
// inset plot.
[[nodiscard]] ChartTextLayout polar_text_layout(const ChartSpec& spec,
                                                const OptionsChartPalette& pal,
                                                const ChartTextContext& context,
                                                std::uint32_t width, std::uint32_t height,
                                                std::span<const bool> hidden);

// Room outside the radar ring for the spoke labels, and below a gauge arc for its range labels.
struct PolarPads {
    float x = 0.0f;
    float y = 0.0f;
};
[[nodiscard]] PolarPads polar_pads(const ChartSpec& spec, const ChartTextContext& context);

// Legend swatches and strike-through lines as filled shapes.
[[nodiscard]] std::vector<rendering::path::PathShape>
polar_legend_shapes(const ChartTextLayout& layout, const rendering::path::Rgba8& muted,
                    float scale);

// Data labels, the radar spoke and ring labels and the gauge value and range, for the final
// geometry of `layout`.
[[nodiscard]] std::vector<ChartTextRun> polar_label_runs(const ChartSpec& spec,
                                                         const OptionsChartPalette& pal,
                                                         const ChartTextContext& context,
                                                         const PolarLayout& layout);

} // namespace tessera::ui::chart::detail
