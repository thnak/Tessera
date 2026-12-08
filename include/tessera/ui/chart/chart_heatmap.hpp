// SPDX-License-Identifier: MIT
//
// Heatmap layout unit (docs/design/chart-matrix-types.md section 2). Pure geometry: a rows x
// columns matrix of values in, one cell per (row, column) out, each with its rectangle and its
// colour. No rendering, no text, no clock.
//
// Colour scales: Sequential interpolates from `low` to `high` over [min, max] (the data extent
// unless forced); Ranges pick the colour of the first range that holds the value ("low", "medium",
// "high" bands), the ApexCharts colorScale ranges idea in Tessera's own record. A missing,
// non-finite or ragged-row value is a no-data cell drawn in `no_data`.
//
// Row 0 is the top row. A cell is the grid area divided evenly, then inset by `gap` / 2 on every
// side so neighbours are `gap` apart.

#pragma once

#include "tessera/ui/chart/chart_matrix_common.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct HeatmapData {
    std::vector<std::string> rows;           // row names, top to bottom; missing read "Row N"
    std::vector<std::string> columns;        // column names; missing read "Column N"
    std::vector<std::vector<double>> values; // values[row][column]; non-finite is no data
};

struct HeatmapRange {
    double from = 0.0; // inclusive
    double to = 0.0;   // inclusive; the first matching range wins
    rendering::path::Rgba8 color;
    std::string name; // legend text; empty reads "from - to"
};

struct HeatmapScale {
    bool use_ranges = false;
    rendering::path::Rgba8 low{225, 236, 252, 255};
    rendering::path::Rgba8 high{12, 74, 158, 255};
    std::optional<double> min; // forced extent of the sequential scale
    std::optional<double> max;
    bool reverse = false; // swap low and high
    std::vector<HeatmapRange> ranges;
    rendering::path::Rgba8 no_data{128, 134, 146, 60};
};

struct HeatmapCell {
    std::size_t row = 0;
    std::size_t column = 0;
    double value = 0.0;
    bool has_value = false;
    float t = 0.0f;                  // position on the sequential scale, 0..1
    std::size_t range = kMatrixNone; // index in HeatmapScale::ranges, when use_ranges
    rendering::rhi::Rect rect;
    rendering::path::Rgba8 color;
};

struct HeatmapLayout {
    std::vector<HeatmapCell> cells; // row-major, rows * columns
    std::size_t rows = 0;
    std::size_t columns = 0;
    double min = 0.0; // the scale extent actually used
    double max = 1.0;
    rendering::rhi::Rect grid;
    std::vector<MatrixDiagnostic> diagnostics;
};

inline constexpr std::size_t kMaxHeatmapCells = 250000;

// Layout over `grid` (pixels). Rows and columns are the larger of the names and the data; beyond
// kMaxHeatmapCells cells the layout is empty with a diagnostic.
[[nodiscard]] HeatmapLayout layout_heatmap(const HeatmapData& data, const HeatmapScale& scale,
                                           const rendering::rhi::Rect& grid, float gap = 2.0f);

// The colour of `value` on `scale` over [min, max]; `range_out` (optional) receives the matching
// range or kMatrixNone. A non-finite value gives scale.no_data.
[[nodiscard]] rendering::path::Rgba8 heatmap_color(const HeatmapScale& scale, double value,
                                                   double min, double max,
                                                   std::size_t* range_out = nullptr) noexcept;

// The cell under a point (layout pixels), or kMatrixNone.
[[nodiscard]] std::size_t heatmap_cell_at(const HeatmapLayout& layout,
                                          rendering::path::PointF point) noexcept;

// Cells whose value falls in ranges[range], row-major; the legend toggle uses it to dim a band.
[[nodiscard]] std::vector<std::size_t> heatmap_cells_in_range(const HeatmapLayout& layout,
                                                              std::size_t range);

} // namespace tessera::ui::chart
