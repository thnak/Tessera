// SPDX-License-Identifier: MIT
//
// Min/max-per-pixel-column decimation of a ChartSeriesRing (issue #184, closing the policy question
// of docs/specs/chart-series-v1.md section 8). Normative contract: docs/specs/chart-line-v1.md.
//
// A path polyline costs far more than its point count suggests (chart-node-v1.md section 11: 285 ms
// for 10,000 points at 800x300), so a chart reduces the series to at most two points per device
// pixel column before it builds a PathShape. Per column the lowest and the highest value survive,
// emitted in time order, which keeps every spike a raw polyline would show.
//
// The column of a timestamp is absolute: floor((t - origin) * pixels_per_second). A column's points
// depend only on the samples inside that column, so appending a sample can change the newest column
// and nothing older. That is the property the raster cache relies on to re-rasterize only a band.
//
// Every function here is allocation-free and noexcept; the caller supplies the output storage.

#pragma once

#include "tessera/ui/chart/chart_series.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace tessera::ui::chart {

// Time to pixel-column mapping shared by decimation and the raster cache.
struct ChartColumnMap {
    double origin = 0.0;
    double pixels_per_second = 1.0;

    // Continuous x in pixels from the origin.
    [[nodiscard]] double x(double timestamp) const noexcept {
        return (timestamp - origin) * pixels_per_second;
    }
    [[nodiscard]] std::int64_t column(double timestamp) const noexcept {
        return static_cast<std::int64_t>(std::floor(x(timestamp)));
    }
};

// One decimated vertex: x in pixels from the map origin (not clamped), the unchanged sample value.
struct DecimatedPoint {
    double x = 0.0;
    float value = 0.0f;
};

// A half-open range of logical ring indices.
struct SampleRange {
    std::size_t begin = 0;
    std::size_t end = 0;

    [[nodiscard]] bool empty() const noexcept {
        return begin >= end;
    }
};

// Output capacity that always suffices for `columns` pixel columns: two points per column plus
// the two whole boundary columns sample_range_for_columns() adds.
[[nodiscard]] constexpr std::size_t decimated_capacity(std::size_t columns) noexcept {
    return 2 * (columns + 2);
}

// First logical index whose column is >= `column` (size() when there is none). Binary search over
// the ring, so a band update does not walk the whole series.
[[nodiscard]] std::size_t lower_bound_column(const ChartSeriesRing& ring, const ChartColumnMap& map,
                                             std::int64_t column) noexcept;

// The samples that determine pixel columns [first_column, last_column]: those columns plus the
// whole column of the sample just before and just after, so the polyline segments that enter and
// leave the range are the ones a full draw would have.
[[nodiscard]] SampleRange sample_range_for_columns(const ChartSeriesRing& ring,
                                                   const ChartColumnMap& map,
                                                   std::int64_t first_column,
                                                   std::int64_t last_column) noexcept;

// Writes the min/max points of `range` to `out` in time order and returns how many. Non-finite
// values are skipped. Stops at out.size(); decimated_capacity() sizes a buffer that cannot
// overflow.
[[nodiscard]] std::size_t decimate_min_max(const ChartSeriesRing& ring, const ChartColumnMap& map,
                                           SampleRange range,
                                           std::span<DecimatedPoint> out) noexcept;

} // namespace tessera::ui::chart
