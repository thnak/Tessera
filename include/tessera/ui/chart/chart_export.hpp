// SPDX-License-Identifier: MIT
//
// Export and the accessible data table of an options chart (docs/design/chart-export.md), the
// ApexCharts "download as SVG / PNG / CSV" menu as pure functions of the record:
//
//   chart_to_csv         the data as CSV (RFC 4180 quoting, one row per category, or one per point
//                        for scatter and bubble), text cells guarded against spreadsheet formula
//                        injection;
//   chart_to_svg         the chart as a standalone SVG document: the scene's shapes as <path>, the
//                        text runs as <text> (only with a text backend, as for the raster), the
//                        title and description for accessibility. Deterministic text, no clock;
//   chart_data_table     the same data as a table of strings, the accessibility fallback for a
//                        picture of a chart: a screen reader (or the "view as table" affordance)
//                        reads rows and columns instead of a description;
//   chart_export_png     (chart_export_png.hpp, library tessera_chart_export_png) the retained
//                        raster encoded as PNG, the "capture" of the chart.
//
// The SVG and the CSV describe the final data, never an animation frame.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct ChartCsvOptions {
    char separator = ',';
    bool header = true;
};

// Lines end in "\n". A non-finite value is an empty cell. Series without a name are "Series N".
[[nodiscard]] std::string chart_to_csv(const ChartSpec& spec, const ChartCsvOptions& options = {});

struct ChartSvgOptions {
    // Painted under the chart when its alpha is above 0; a transparent background leaves the SVG
    // transparent.
    rendering::path::Rgba8 background{0, 0, 0, 0};
    // The accessible name; empty uses the chart title, or "<type> chart".
    std::string label;
};

// A standalone SVG of `spec` at width x height (a chart that cannot be drawn gives an SVG with
// only its title and description). `text` is the text engine of the raster, null draws no text.
[[nodiscard]] std::string chart_to_svg(const ChartSpec& spec, std::uint32_t width,
                                       std::uint32_t height, const ChartTextContext* text = nullptr,
                                       const ChartSvgOptions& options = {});

struct ChartDataTable {
    std::string caption;
    std::vector<std::string> columns;
    std::vector<std::vector<std::string>> rows;
    bool truncated = false; // more rows than max_rows
};

// The data as strings (numbers with at most six significant digits, a gap is "no data"). At most
// `max_rows` rows are listed.
[[nodiscard]] ChartDataTable chart_data_table(const ChartSpec& spec, std::size_t max_rows = 200);

// One line per row, cells separated by a tab, the caption and the column names first: what a
// screen reader reads as the data table fallback.
[[nodiscard]] std::string chart_data_table_text(const ChartDataTable& table);

} // namespace tessera::ui::chart
