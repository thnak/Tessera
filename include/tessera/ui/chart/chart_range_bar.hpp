// SPDX-License-Identifier: MIT
//
// Range bar and timeline layout unit (docs/design/chart-matrix-types.md section 5). Pure geometry:
// items {category, start, end} in, one rectangle per item out on a numeric or a time axis. No
// rendering, no text, no clock.
//
//  - Grouped: the series of a category sit side by side (rangeBar).
//  - Overlap: the series share the category's slot, later ones over earlier ones.
//  - Lanes: the timeline form (Gantt-like, simple): every item of a category goes into the first
//    sub-lane where it does not overlap the previous item, so a row holds many bars.
//
// The time axis reads values as epoch microseconds, takes its ticks from the zone-aware tick
// generator and its labels from the companion label formatter, and repairs a bad domain through
// chart_time_view_from_micros (empty, inverted or non-finite domains never throw).

#pragma once

#include "tessera/time/time_zone.hpp"
#include "tessera/ui/chart/chart_matrix_common.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct RangeBarItem {
    std::size_t category = 0;
    double start = 0.0; // axis units; epoch microseconds on a time axis
    double end = 0.0;
    std::string label;
    std::optional<rendering::path::Rgba8> color;
};

struct RangeBarSeries {
    std::string name;
    std::vector<RangeBarItem> items;
};

struct RangeBarData {
    std::vector<std::string> categories;
    std::vector<RangeBarSeries> series;
};

enum class RangeBarMode : std::uint8_t { Grouped, Overlap, Lanes };

struct RangeAxis {
    bool time = false;
    std::optional<double> min; // forced domain
    std::optional<double> max;
    int tick_amount = 6;
    tessera::time::TimeZone zone; // UTC unless set
};

struct RangeBarOptions {
    rendering::rhi::Rect area;
    bool horizontal = true; // values along x, categories down y
    RangeBarMode mode = RangeBarMode::Grouped;
    float bar_size = 0.7f; // fraction of a slot (or sub-lane) the bar fills, 0.05..1
    RangeAxis axis;
    float min_length = 2.0f; // a zero-length item still draws this long
};

struct RangeBarGlyph {
    std::size_t series = 0;
    std::size_t item = 0; // index in the series' items
    std::size_t category = 0;
    std::size_t lane = 0;
    double start = 0.0; // after swapping and clipping to the domain
    double end = 0.0;
    bool clipped_start = false; // the item began before the domain
    bool clipped_end = false;
    rendering::rhi::Rect rect;
};

struct RangeAxisTicks {
    std::vector<double> values;
    std::vector<std::string> labels;
};

struct RangeBarLayout {
    std::vector<RangeBarGlyph> bars;         // kept items in series, then item, order
    std::vector<rendering::rhi::Rect> bands; // one slot per category
    std::vector<std::size_t> lanes;          // lane count per category
    double min = 0.0;                        // the domain used
    double max = 1.0;
    RangeAxisTicks ticks;
    bool horizontal = true;
    bool time = false;
    rendering::rhi::Rect area;
    std::vector<MatrixDiagnostic> diagnostics;
};

[[nodiscard]] RangeBarLayout layout_range_bars(const RangeBarData& data,
                                               const RangeBarOptions& options);

// The pixel position of a value on the layout's axis (x when horizontal, else y growing upward).
[[nodiscard]] float range_value_to_pixel(const RangeBarLayout& layout, double value) noexcept;

// Axis ticks and labels for [min, max]: nice numeric ticks, or zone-aware time ticks.
[[nodiscard]] RangeAxisTicks range_axis_ticks(const RangeAxis& axis, double min, double max);

// The bar under a point (layout pixels), later bars on top, or kMatrixNone.
[[nodiscard]] std::size_t range_bar_at(const RangeBarLayout& layout,
                                       rendering::path::PointF point) noexcept;

} // namespace tessera::ui::chart
