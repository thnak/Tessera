// SPDX-License-Identifier: MIT
//
// Box plot layout unit (docs/design/chart-matrix-types.md section 4). Pure geometry: per group, the
// five-number summary (minimum whisker, first quartile, median, third quartile, maximum whisker)
// and the outliers, from either raw samples or a given summary, then the pixel positions of every
// glyph part on a nice value axis. No rendering, no text, no clock.
//
// Quartiles use linear interpolation between order statistics (the common "type 7" rule, so 5
// samples 1..5 give 2, 3, 4). Whiskers reach the furthest sample inside [q1 - k * IQR, q3 + k *
// IQR] (k defaults to 1.5); samples beyond are outliers.

#pragma once

#include "tessera/ui/chart/chart_matrix_common.hpp"
#include "tessera/ui/chart/chart_scale.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct BoxPlotSummary {
    double min = 0.0; // lower whisker end
    double q1 = 0.0;
    double median = 0.0;
    double q3 = 0.0;
    double max = 0.0;             // upper whisker end
    std::vector<double> outliers; // ascending
    std::size_t count = 0;        // samples behind it (0 for a given summary)
};

// The summary of raw samples; non-finite samples are ignored. nullopt when none remain.
[[nodiscard]] std::optional<BoxPlotSummary> summarize_boxplot(std::span<const double> samples,
                                                              double whisker_k = 1.5);

// True when min <= q1 <= median <= q3 <= max and all are finite.
[[nodiscard]] bool boxplot_summary_valid(const BoxPlotSummary& s) noexcept;

struct BoxPlotGroup {
    std::string name;
    std::vector<double> samples;           // raw samples, or
    std::optional<BoxPlotSummary> summary; // a given summary (wins over samples)
    std::optional<rendering::path::Rgba8> color;
};

struct BoxPlotOptions {
    rendering::rhi::Rect area;
    bool horizontal = false; // values along x, groups down y
    float box_width = 0.5f;  // fraction of a group's band the box fills, 0.05..1
    double whisker_k = 1.5;
    std::optional<double> min; // forced value-axis bounds
    std::optional<double> max;
    int tick_amount = 6;
};

struct BoxPlotGlyph {
    std::size_t group = 0; // index in the input groups
    BoxPlotSummary summary;
    float center = 0.0f; // cross-axis coordinate of the box centre (x, or y when horizontal)
    float width = 0.0f;  // the box thickness across the value axis direction
    // Pixel positions along the value axis (y, or x when horizontal).
    float p_min = 0.0f;
    float p_q1 = 0.0f;
    float p_median = 0.0f;
    float p_q3 = 0.0f;
    float p_max = 0.0f;
    std::vector<float> p_outliers;
    rendering::rhi::Rect box;  // q1..q3 by width
    rendering::rhi::Rect band; // the group's whole slot, for hit testing
};

struct BoxPlotLayout {
    std::vector<BoxPlotGlyph> glyphs; // valid groups in input order
    ChartNiceScale scale;
    std::vector<double> ticks;
    bool horizontal = false;
    rendering::rhi::Rect area;
    std::size_t group_count = 0; // slots, valid or not
    std::vector<MatrixDiagnostic> diagnostics;
};

[[nodiscard]] BoxPlotLayout layout_boxplot(const std::vector<BoxPlotGroup>& groups,
                                           const BoxPlotOptions& options);

// The pixel position of `value` on the layout's value axis.
[[nodiscard]] float boxplot_value_to_pixel(const BoxPlotLayout& layout, double value) noexcept;

// The glyph whose slot holds a point (layout pixels), or kMatrixNone.
[[nodiscard]] std::size_t boxplot_glyph_at(const BoxPlotLayout& layout,
                                           rendering::path::PointF point) noexcept;

} // namespace tessera::ui::chart
