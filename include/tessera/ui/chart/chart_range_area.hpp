// SPDX-License-Identifier: MIT
//
// Range area layout unit (docs/design/chart-matrix-types.md section 6). Pure geometry: per series
// and per category a low and a high value in, the pixel points of the band between them out, and
// the band outline as polygons (one per run of consecutive valid points). A point whose low or high
// is not finite is a gap and splits the band. No rendering, no text, no clock.
//
// The category x positions run from the left edge of the area to its right edge (a single category
// sits in the middle), like a line chart. Values map on a nice scale over every low and high.

#pragma once

#include "tessera/ui/chart/chart_curve.hpp"
#include "tessera/ui/chart/chart_matrix_common.hpp"
#include "tessera/ui/chart/chart_scale.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct RangeAreaSeries {
    std::string name;
    std::vector<double> low; // per category
    std::vector<double> high;
    std::optional<rendering::path::Rgba8> color;
};

struct RangeAreaData {
    std::vector<std::string> categories;
    std::vector<RangeAreaSeries> series;
};

struct RangeAreaOptions {
    rendering::rhi::Rect area;
    ChartCurve curve = ChartCurve::Straight;
    std::optional<double> min;
    std::optional<double> max;
    int tick_amount = 6;
};

struct RangeAreaPoint {
    std::size_t series = 0;
    std::size_t index = 0; // category index
    double low = 0.0;
    double high = 0.0;
    float x = 0.0f;
    float y_low = 0.0f;  // pixel y of the low value (the larger y)
    float y_high = 0.0f; // pixel y of the high value
};

struct RangeAreaLayout {
    std::vector<RangeAreaPoint> points; // valid points, by series then category
    std::size_t categories = 0;
    std::size_t series = 0;
    ChartNiceScale scale;
    std::vector<double> ticks;
    rendering::rhi::Rect area;
    std::vector<float> x; // the x of each category
    std::vector<MatrixDiagnostic> diagnostics;
};

[[nodiscard]] RangeAreaLayout layout_range_area(const RangeAreaData& data,
                                                const RangeAreaOptions& options);

[[nodiscard]] float range_area_value_to_pixel(const RangeAreaLayout& layout, double value) noexcept;

// The closed polygons of one series' band: for each run of consecutive categories, the high edge
// left to right then the low edge right to left, curved by `curve` and flattened. `points` must be
// one series' points in category order (a hole in the index sequence splits a run).
[[nodiscard]] std::vector<std::vector<rendering::path::PointF>>
range_area_polygons(const std::vector<RangeAreaPoint>& points, ChartCurve curve, int steps = 10);

// The centre line (low + high) / 2 of one series as runs of polylines.
[[nodiscard]] std::vector<std::vector<rendering::path::PointF>>
range_area_midlines(const std::vector<RangeAreaPoint>& points, ChartCurve curve, int steps = 10);

// The category slot whose x is nearest a pixel x, or kMatrixNone for an empty layout.
[[nodiscard]] std::size_t range_area_category_at(const RangeAreaLayout& layout, float x) noexcept;

} // namespace tessera::ui::chart
