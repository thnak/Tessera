// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_probe.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace {

// First logical index whose timestamp is >= ts (size() when none).
std::size_t lower_bound_time(const ChartSeriesRing& ring, double ts) noexcept {
    std::size_t lo = 0;
    std::size_t hi = ring.size();
    while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (ring[mid].timestamp < ts) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

} // namespace

std::optional<ChartProbeHit> probe_nearest_sample(const ChartSeriesRing& ring,
                                                  const ChartColumnMap& columns,
                                                  const ChartYMap& y_map, std::int64_t left_column,
                                                  path::PointF pointer,
                                                  float max_distance) noexcept {
    if (ring.empty() || !(columns.pixels_per_second > 0.0)) {
        return std::nullopt;
    }
    const double abs_x = static_cast<double>(pointer.x) + static_cast<double>(left_column);
    const double ts = columns.origin + abs_x / columns.pixels_per_second;
    const std::size_t split = lower_bound_time(ring, ts);

    // Walk outward from the split to the nearest finite sample on each side.
    std::optional<std::size_t> after;
    for (std::size_t i = split; i < ring.size(); ++i) {
        if (std::isfinite(ring[i].value)) {
            after = i;
            break;
        }
    }
    std::optional<std::size_t> before;
    for (std::size_t i = split; i > 0; --i) {
        if (std::isfinite(ring[i - 1].value)) {
            before = i - 1;
            break;
        }
    }
    if (!after && !before) {
        return std::nullopt;
    }
    std::size_t best = after ? *after : *before;
    if (after && before) {
        const double d_after = columns.x(ring[*after].timestamp) - abs_x;
        const double d_before = abs_x - columns.x(ring[*before].timestamp);
        best = d_before <= d_after ? *before : *after; // ties go to the older sample
    }

    ChartProbeHit hit;
    hit.index = best;
    hit.sample = ring[best];
    hit.position = {
        static_cast<float>(columns.x(hit.sample.timestamp) - static_cast<double>(left_column)),
        y_map.y(hit.sample.value)};
    if (max_distance > 0.0f) {
        const float dx = hit.position.x - pointer.x;
        const float dy = hit.position.y - pointer.y;
        if (dx * dx + dy * dy > max_distance * max_distance) {
            return std::nullopt;
        }
    }
    return hit;
}

path::PointF pie_label_anchor(const PieGeometry& geometry, const PieSlice& slice,
                              float radial) noexcept {
    const float outer = std::max(geometry.outer_radius, 0.0f);
    const float inner = std::clamp(geometry.inner_radius, 0.0f, outer);
    const float r = inner + (outer - inner) * std::clamp(radial, 0.0f, 1.0f);
    const float mid = 0.5f * (slice.start + slice.end);
    return {geometry.center.x + r * std::cos(mid), geometry.center.y + r * std::sin(mid)};
}

std::optional<ChartValueRange> fit_value_range(const ChartSeriesRing& ring, double from, double to,
                                               float padding, float min_span) noexcept {
    bool any = false;
    float lo = 0.0f;
    float hi = 0.0f;
    for (std::size_t i = lower_bound_time(ring, from); i < ring.size(); ++i) {
        const ChartSample& s = ring[i];
        if (s.timestamp > to) {
            break;
        }
        if (!std::isfinite(s.value)) {
            continue;
        }
        lo = any ? std::min(lo, s.value) : s.value;
        hi = any ? std::max(hi, s.value) : s.value;
        any = true;
    }
    if (!any) {
        return std::nullopt;
    }
    const float pad = std::max(padding, 0.0f) * (hi - lo);
    lo -= pad;
    hi += pad;
    const float span = std::max(min_span, 1e-6f);
    if (hi - lo < span) {
        const float mid = 0.5f * (lo + hi);
        lo = mid - 0.5f * span;
        hi = mid + 0.5f * span;
    }
    return ChartValueRange{lo, hi};
}

} // namespace tessera::ui::chart
