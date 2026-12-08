// SPDX-License-Identifier: MIT
//
// Crosshair and tooltip model of an options chart (docs/design/chart-interaction.md section 3).
// A pure function of the spec, the scene geometry and the pointer: it yields the tooltip content
// as data (title, one record per series with name, formatted value and colour) and the crosshair
// lines, never pixels or glyphs. The host draws the tooltip as an overlay (the Tooltip layer of
// include/tessera/ui/overlay/overlay.hpp, docs/specs/overlays-and-layers-v1.md; #1128) and the
// crosshair as two lines over the plot; the text drawing is another unit's job.
//
// Hit testing reuses the layout probes (chart_layout_probe.hpp) and the same nearest-sample rule as
// probe_nearest_sample, over the scene the raster drew, so the tooltip lands on what is on screen.
// Pointer and every output coordinate are raster pixels (the space of OptionsChartScene).
//
//   shared      every series at the pointed category (bar, line, area); the crosshair is a vertical
//               line at the category centre.
//   non-shared  the one datum nearest the pointer: the bar under it, the line point nearest in x
//               then y, the scatter mark nearest; the crosshair crosses at that datum.
//   scatter and bubble have no shared tooltip (their x values differ per series), shared is
//               treated as non-shared there.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct ChartTooltipEntry {
    std::size_t series = 0; // index in the probed spec
    std::size_t index = 0;  // category index (bar, line, area) or source point index (scatter)
    std::string series_name;
    std::string
        value_text; // "12.5", or "(3, 4.5)" for a scatter point, "(3, 4.5, 10)" for a bubble
    rendering::path::Rgba8 color;
    double value = 0.0; // the y value
};

struct ChartCrosshair {
    bool vertical = false; // a line at `x` from the plot top to its bottom
    bool horizontal = false;
    float x = 0.0f;
    float y = 0.0f;
};

struct ChartTooltip {
    bool visible = false;
    std::string title; // category name, or the x value of a scatter point
    std::vector<ChartTooltipEntry> entries;
    ChartCrosshair crosshair;
    // Where the tooltip attaches, raster pixels: the data anchor, the pointer (follow_cursor), or
    // the fixed position (tooltip.fixed, offset by the plot origin).
    rendering::path::PointF position;
};

// Formats a value the way a tooltip shows it: shortest round-trip text with at most 6 significant
// digits ("12.5", "1e+06"), locale free, so tests and hosts agree.
[[nodiscard]] std::string format_chart_value(double value);

// The tooltip for `pointer`. Not visible when tooltip.enabled is false, the pointer is outside the
// plot, or nothing is near (a non-shared bar tooltip needs the pointer over a bar; a scatter
// tooltip needs it within the mark plus 4 px). `spec` and `scene` must belong together (the scene
// built from that spec).
[[nodiscard]] ChartTooltip build_chart_tooltip(const ChartSpec& spec,
                                               const OptionsChartScene& scene,
                                               rendering::path::PointF pointer);

// The single datum under the pointer (the non-shared rule, whatever tooltip.enabled and shared
// say): what a click or a hover event reports. Nothing for a miss.
[[nodiscard]] std::optional<ChartTooltipEntry> chart_datum_at(const ChartSpec& spec,
                                                              const OptionsChartScene& scene,
                                                              rendering::path::PointF pointer);

} // namespace tessera::ui::chart
