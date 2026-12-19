// SPDX-License-Identifier: MIT
//
// The data of the chart interaction overlay (chart_overlay.hpp): the model the controller produces
// and the drawable the builder returns. Plain data with no dependency on the raster header, so
// OptionsChartRaster can hold a model.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/chart_text.hpp"
#include "tessera/ui/chart/chart_tooltip_types.hpp"

#include <optional>
#include <utility>
#include <vector>

namespace tessera::ui::chart {

// A hover marker: a ring of the tooltip background around a dot of the series colour.
struct ChartOverlayMarker {
    rendering::path::PointF center;
    float radius = 4.0f; // dot radius in raster pixels
    rendering::path::Rgba8 color;
};

struct ChartOverlayModel {
    ChartTooltip tooltip; // visible false: no crosshair, no tooltip
    std::vector<ChartOverlayMarker> markers;
    // The brush window along the category axis of the plot, raster pixels (x for a vertical
    // chart, y for a horizontal one); nullopt without a selection.
    std::optional<std::pair<float, float>> selection;
    bool zoomed = false;    // shows the reset button
    bool reset_hot = false; // the pointer is over it
};

// Same content: what decides whether the raster must redraw.
[[nodiscard]] bool same_chart_overlay(const ChartOverlayModel& a,
                                      const ChartOverlayModel& b) noexcept;

struct ChartOverlayDraw {
    std::vector<rendering::path::PathShape> shapes; // draw order, under the runs
    std::vector<ChartTextRun> runs;
    rendering::rhi::Rect tooltip_box;  // zero size when there is no tooltip
    rendering::rhi::Rect reset_button; // zero size when there is none
    [[nodiscard]] bool empty() const noexcept {
        return shapes.empty() && runs.empty();
    }
};

} // namespace tessera::ui::chart
