// SPDX-License-Identifier: MIT
//
// Chart probing, written once for every chart (issue #1128, docs/specs/chart-node-v1.md section
// 11): the nearest sample under a pointer for Line/Area (the crosshair and tooltip anchor), the
// label anchor of a Pie/Donut slice, and the auto-fit y domain. Pure functions over the series ring
// and the same maps the raster uses, so a probe lands on the pixel the raster drew. No allocation.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_decimate.hpp"
#include "tessera/ui/chart/chart_pie.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_series.hpp"

#include <cstddef>
#include <optional>

namespace tessera::ui::chart {

struct ChartProbeHit {
    std::size_t index = 0; // logical ring index (0 = oldest)
    ChartSample sample;    // the series sample
    path::PointF position; // where the raster drew it, in plot pixels (y from ChartYMap)
};

// The sample whose x is nearest the pointer. `pointer` is in plot pixels; `left_column` is the
// raster's absolute column at the plot's left edge (LineChartRaster::left_column()). Samples with a
// non-finite value are skipped. `max_distance` bounds the euclidean pixel distance from the pointer
// to the sample's drawn position; zero or less means unbounded. Nothing for an empty ring or a
// miss.
[[nodiscard]] std::optional<ChartProbeHit>
probe_nearest_sample(const ChartSeriesRing& ring, const ChartColumnMap& columns,
                     const ChartYMap& y_map, std::int64_t left_column, path::PointF pointer,
                     float max_distance = 0.0f) noexcept;

// Where a slice's label sits: the slice's drawn mid-angle at `radial` of the way from the inner to
// the outer radius (0.5 is mid-ring; a pie uses its zero inner radius). `radial` is clamped to [0,
// 1].
[[nodiscard]] path::PointF pie_label_anchor(const PieGeometry& geometry, const PieSlice& slice,
                                            float radial = 0.5f) noexcept;

struct ChartValueRange {
    float min = 0.0f;
    float max = 1.0f;
};

// The y domain that fits the finite samples with timestamps in [from, to]: the data extent grown by
// `padding` (a fraction of the span) on each side and never narrower than `min_span`, so a flat
// series still has a domain (ChartYMap would otherwise collapse it). Nothing when no sample is in
// the window. Feed the result to LineChartRaster::set_value_range, which redraws.
[[nodiscard]] std::optional<ChartValueRange> fit_value_range(const ChartSeriesRing& ring,
                                                             double from, double to,
                                                             float padding = 0.1f,
                                                             float min_span = 1.0f) noexcept;

} // namespace tessera::ui::chart
