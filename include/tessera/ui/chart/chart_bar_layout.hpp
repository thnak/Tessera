// SPDX-License-Identifier: MIT
//
// Bar layout for the options-object chart API (docs/design/chart-options-api.md): grouped, stacked
// and 100%-stacked bars, vertical or horizontal, with negative values. Pure geometry: values in,
// a rect list out, in plot pixels (origin at the plot's top-left, y down). No rendering, no
// allocation beyond the returned vector.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::chart {

enum class ChartBarMode : std::uint8_t { Grouped, Stacked, Stacked100 };
enum class ChartBarOrientation : std::uint8_t { Vertical, Horizontal };

struct ChartBarLayoutInput {
    rendering::rhi::Rect plot;
    std::size_t categories = 0;
    std::size_t series = 0;
    // Series-major: values[s * categories + c]. A non-finite value is a gap: no bar, and it
    // contributes nothing to a stack. Shorter than series * categories reads as gaps.
    std::span<const double> values;
    ChartBarMode mode = ChartBarMode::Grouped;
    ChartBarOrientation orientation = ChartBarOrientation::Vertical;
    // The value axis. For Stacked100 the domain is in percent of the category total, normally [0,
    // 1] (or [-1, 1] with negatives).
    double value_min = 0.0;
    double value_max = 1.0;
    double baseline = 0.0;         // where bars start; clamped into the domain
    float category_padding = 0.2f; // fraction of a category band left empty, split on both sides
    float group_gap = 0.0f;        // fraction of a grouped slot left empty between bars
};

struct ChartBarRect {
    rendering::rhi::Rect rect; // clipped to the plot, never negative size
    std::size_t series = 0;
    std::size_t category = 0;
    double value = 0.0;             // the source value
    double from = 0.0;              // value-axis start of the segment (stack offset)
    double to = 0.0;                // value-axis end of the segment
    rendering::path::PointF anchor; // centre of the value-end edge: tooltip and data-label anchor
};

// One pass over (category, series) order. Stacked positives grow away from the baseline upward in
// value, negatives downward, each in its own run, so a mixed-sign category never overlaps itself.
// Empty for a zero count, an empty plot or a domain with max <= min.
[[nodiscard]] std::vector<ChartBarRect> layout_bars(const ChartBarLayoutInput& input);

// The category band [start, start + size) along the category axis, in plot pixels.
struct ChartBand {
    float start = 0.0f;
    float size = 0.0f;
};
[[nodiscard]] ChartBand chart_category_band(const ChartBarLayoutInput& input,
                                            std::size_t category) noexcept;

} // namespace tessera::ui::chart
