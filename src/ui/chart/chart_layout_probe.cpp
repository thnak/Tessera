// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_layout_probe.hpp"

#include <cmath>

namespace tessera::ui::chart {

std::optional<ChartLayoutHit> probe_bar(std::span<const ChartBarRect> bars,
                                        rendering::path::PointF pointer) noexcept {
    for (std::size_t i = 0; i < bars.size(); ++i) {
        const auto& r = bars[i].rect;
        if (pointer.x >= r.x && pointer.x <= r.right() && pointer.y >= r.y &&
            pointer.y <= r.bottom()) {
            return ChartLayoutHit{i, bars[i].series, bars[i].category, bars[i].anchor};
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> probe_bar_category(const ChartBarLayoutInput& input,
                                              rendering::path::PointF pointer) noexcept {
    const auto& p = input.plot;
    if (input.categories == 0 || pointer.x < p.x || pointer.x > p.right() || pointer.y < p.y ||
        pointer.y > p.bottom()) {
        return std::nullopt;
    }
    const bool vertical = input.orientation == ChartBarOrientation::Vertical;
    const float offset = vertical ? pointer.x - p.x : pointer.y - p.y;
    const float extent = vertical ? p.width : p.height;
    const auto index = static_cast<std::size_t>(
        std::floor(offset / extent * static_cast<float>(input.categories)));
    return index < input.categories ? index : input.categories - 1; // the far edge is the last band
}

std::optional<ChartLayoutHit> probe_scatter(std::span<const ChartScatterMark> marks,
                                            rendering::path::PointF pointer, float slack,
                                            float max_distance) noexcept {
    std::optional<ChartLayoutHit> best;
    float best_distance = 0.0f;
    float best_radius = 0.0f;
    for (std::size_t i = 0; i < marks.size(); ++i) {
        const ChartScatterMark& m = marks[i];
        const float distance = std::hypot(pointer.x - m.center.x, pointer.y - m.center.y);
        if (distance > m.radius + slack || (max_distance > 0.0f && distance > max_distance)) {
            continue;
        }
        const bool better = !best || distance < best_distance ||
                            (distance == best_distance && m.radius < best_radius);
        if (better) {
            best = ChartLayoutHit{i, 0, m.index, m.center};
            best_distance = distance;
            best_radius = m.radius;
        }
    }
    return best;
}

} // namespace tessera::ui::chart
