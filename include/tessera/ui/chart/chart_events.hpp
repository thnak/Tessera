// SPDX-License-Identifier: MIT
//
// Chart events (docs/design/chart-interaction.md section 5): click, mouseMove, legendClick,
// dataPointSelection, zoomed and selection. The payloads are records of scalars only (integers,
// doubles, bools: no strings, no pointers, no nested records), the shape
// docs/specs/jsx-subset-v1.md section 9.4 allows for a callback prop's payload record, so a TSX
// `onClick` handler can read every member. A series or point that does not exist is -1. Indices
// refer to the developer's full spec, not the drawn one: a hidden series or a zoomed-out category
// keeps its original index. The options record stays plain data; the handlers live here, on the
// interaction controller.

#pragma once

#include <cstdint>
#include <functional>

namespace tessera::ui::chart {

struct ChartPointEvent {
    std::int32_t series_index = -1;
    std::int32_t data_point_index = -1;
    double value = 0.0; // the y value, 0 on a miss
    float x = 0.0f;     // pointer, raster pixels
    float y = 0.0f;
};

struct ChartLegendEvent {
    std::int32_t series_index = -1;
    bool hidden = false; // the state after the click
};

struct ChartDataPointSelectionEvent {
    std::int32_t series_index = -1;
    std::int32_t data_point_index = -1;
    bool selected = false; // the state after the change
};

// The x and y windows after a zoom, pan or reset, in data units (category index range for a
// category chart). `reset` is true when the windows are the full domain.
struct ChartZoomEvent {
    double x_min = 0.0;
    double x_max = 1.0;
    double y_min = 0.0;
    double y_max = 1.0;
    bool reset = true;
};

struct ChartSelectionEvent {
    double x_min = 0.0;
    double x_max = 1.0;
};

struct ChartEvents {
    std::function<void(const ChartPointEvent&)> on_click;
    std::function<void(const ChartPointEvent&)> on_mouse_move;
    std::function<void(const ChartLegendEvent&)> on_legend_click;
    std::function<void(const ChartDataPointSelectionEvent&)> on_data_point_selection;
    std::function<void(const ChartZoomEvent&)> on_zoomed;
    std::function<void(const ChartSelectionEvent&)> on_selection;
};

} // namespace tessera::ui::chart
