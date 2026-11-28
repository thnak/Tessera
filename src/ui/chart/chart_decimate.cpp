// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_decimate.hpp"

#include <algorithm>

namespace tessera::ui::chart {

std::size_t lower_bound_column(const ChartSeriesRing& ring, const ChartColumnMap& map,
                               std::int64_t column) noexcept {
    std::size_t low = 0;
    std::size_t high = ring.size();
    while (low < high) {
        const std::size_t mid = low + (high - low) / 2;
        if (map.column(ring[mid].timestamp) < column) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return low;
}

SampleRange sample_range_for_columns(const ChartSeriesRing& ring, const ChartColumnMap& map,
                                     std::int64_t first_column, std::int64_t last_column) noexcept {
    if (ring.empty() || last_column < first_column) {
        return {};
    }
    std::size_t begin = lower_bound_column(ring, map, first_column);
    if (begin > 0) {
        begin = lower_bound_column(ring, map, map.column(ring[begin - 1].timestamp));
    }
    std::size_t end = lower_bound_column(ring, map, last_column + 1);
    if (end < ring.size()) {
        end = lower_bound_column(ring, map, map.column(ring[end].timestamp) + 1);
    }
    return SampleRange{begin, end};
}

namespace {

// The running extremes of one pixel column. Indices (not times) order the two emitted points.
struct ColumnExtremes {
    std::int64_t column = 0;
    std::size_t min_index = 0;
    std::size_t max_index = 0;
    float min_value = 0.0f;
    float max_value = 0.0f;
};

[[nodiscard]] std::size_t flush(const ChartSeriesRing& ring, const ChartColumnMap& map,
                                const ColumnExtremes& column, std::span<DecimatedPoint> out,
                                std::size_t written) noexcept {
    const auto emit = [&](std::size_t index) {
        if (written < out.size()) {
            out[written++] = DecimatedPoint{map.x(ring[index].timestamp), ring[index].value};
        }
    };
    if (column.min_index == column.max_index) {
        emit(column.min_index);
    } else if (column.min_index < column.max_index) {
        emit(column.min_index);
        emit(column.max_index);
    } else {
        emit(column.max_index);
        emit(column.min_index);
    }
    return written;
}

} // namespace

std::size_t decimate_min_max(const ChartSeriesRing& ring, const ChartColumnMap& map,
                             SampleRange range, std::span<DecimatedPoint> out) noexcept {
    range.end = std::min(range.end, ring.size());
    std::size_t written = 0;
    bool open = false;
    ColumnExtremes current;
    for (std::size_t index = range.begin; index < range.end; ++index) {
        const ChartSample& sample = ring[index];
        if (!std::isfinite(sample.value)) {
            continue;
        }
        const std::int64_t column = map.column(sample.timestamp);
        if (open && column != current.column) {
            written = flush(ring, map, current, out, written);
            open = false;
        }
        if (!open) {
            current = ColumnExtremes{column, index, index, sample.value, sample.value};
            open = true;
            continue;
        }
        if (sample.value < current.min_value) {
            current.min_value = sample.value;
            current.min_index = index;
        }
        if (sample.value > current.max_value) {
            current.max_value = sample.value;
            current.max_index = index;
        }
    }
    if (open) {
        written = flush(ring, map, current, out, written);
    }
    return written;
}

} // namespace tessera::ui::chart
