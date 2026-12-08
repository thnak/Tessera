// SPDX-License-Identifier: MIT
//
// Hit-test and tooltip probes for the bar and scatter layouts (docs/design/chart-options-api.md).
// Same conventions as chart_probe.hpp: the pointer is in plot pixels (the same space the layout
// returned), `max_distance <= 0` means unbounded, a miss is nullopt, and the result carries the
// drawn anchor the tooltip attaches to. Pure functions, no allocation.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_bar_layout.hpp"
#include "tessera/ui/chart/chart_scatter_layout.hpp"

#include <cstddef>
#include <optional>
#include <span>

namespace tessera::ui::chart {

struct ChartLayoutHit {
    std::size_t index = 0;          // into the layout list that was probed
    std::size_t series = 0;         // bars only; scatter hits report 0
    std::size_t category = 0;       // bars: the category; scatter: the source point index
    rendering::path::PointF anchor; // bar value-end edge centre, or the circle centre
};

// The bar under the pointer (edges inclusive). When bars touch the first one in list order wins.
[[nodiscard]] std::optional<ChartLayoutHit> probe_bar(std::span<const ChartBarRect> bars,
                                                      rendering::path::PointF pointer) noexcept;

// The category band under the pointer along the category axis, for a shared tooltip. Nothing when
// the pointer is outside the plot rectangle.
[[nodiscard]] std::optional<std::size_t>
probe_bar_category(const ChartBarLayoutInput& input, rendering::path::PointF pointer) noexcept;

// The mark whose centre is nearest the pointer, among marks the pointer is within `radius +
// slack` of; ties go to the smaller radius (the bubble on top), then the lower index.
// `max_distance` additionally bounds the distance to the centre.
[[nodiscard]] std::optional<ChartLayoutHit> probe_scatter(std::span<const ChartScatterMark> marks,
                                                          rendering::path::PointF pointer,
                                                          float slack = 4.0f,
                                                          float max_distance = 0.0f) noexcept;

} // namespace tessera::ui::chart
