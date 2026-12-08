// SPDX-License-Identifier: MIT
//
// The axis and composition options of the options record (docs/design/chart-axes-composition.md):
// logarithmic, reversed and opposite axes, tick placement, the axis crosshair and the monochrome
// theme. Plain data like the rest of ChartOptions; the fields that use these types are on
// ChartXAxisOptions, ChartYAxisOptions, ChartSeriesSpec and ChartThemeOptions in chart_options.hpp.

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace tessera::ui::chart {

// yaxis.logarithmic: a log axis spaces values by their logarithm in `log_base`; values at or below
// zero cannot be drawn there (a bar or point with such a value is a gap).
enum class ChartAxisScale : std::uint8_t { Linear, Log };

// xaxis.tickPlacement: Between puts a category in the middle of its band (the default, and the only
// placement bars use); On puts the first category on the left edge of the plot and the last on the
// right edge, so a line or area spans the whole plot width.
enum class ChartTickPlacement : std::uint8_t { Between, On };

// xaxis.crosshairs / yaxis.crosshair: a guide line at the pointer and, with `show_label`, a value
// tag on the axis (drawn by the interaction overlay, so it needs a text backend).
struct ChartAxisCrosshairOptions {
    bool enabled = false;
    bool show_label = true;
};

// theme.monochrome: every series is a shade of one colour. Series i takes the base colour mixed
// towards white (`shade_to_light`) or black by intensity * i / (steps - 1); a series beyond `steps`
// wraps. `color` unset uses the accent of the theme mode.
struct ChartMonochromeOptions {
    bool enabled = false;
    std::optional<rendering::path::Rgba8> color;
    bool shade_to_light = true;
    float intensity = 0.7f; // how far the last shade is mixed towards the target, 0..1
    int steps = 8;          // shades before the ramp wraps, 2..24
};

inline constexpr int kMaxMonochromeSteps = 24;

// The ramp `options` describes, `steps` colours; `fallback` stands in for an unset colour.
[[nodiscard]] std::vector<rendering::path::Rgba8>
chart_monochrome_ramp(const ChartMonochromeOptions& options, rendering::path::Rgba8 fallback);

} // namespace tessera::ui::chart
