// SPDX-License-Identifier: MIT
//
// Private helpers shared by chart_text_layout.cpp (margins, title, legend) and chart_text_axis.cpp
// (axis labels: trimming, rotation, skipping). Not installed, not public API.

#pragma once

#include "tessera/ui/chart/chart_text_layout.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace tessera::ui::chart::detail {

struct TextMetrics {
    float ascent = 0.0f;
    float descent = 0.0f;
    float line = 0.0f; // ascent + descent
};
[[nodiscard]] TextMetrics text_metrics(const ChartTextBackend& backend, float px);

// `text` cut to max_length characters (when above 0) and then, when `trim` is set, to what fits
// `max_width` pixels, each time ending in an ellipsis.
[[nodiscard]] std::string fit_label(const ChartTextBackend& backend, const std::string& text,
                                    float px, bool trim, int max_length, float max_width);

struct PreparedLabel {
    std::string text;
    float width = 0.0f;
    float position = 0.0f; // fraction along the axis
};

// The labels of one axis after formatting limits, with the numbers the margins need.
struct AxisPlan {
    std::vector<PreparedLabel> labels;
    float px = 0.0f;
    float max_width = 0.0f;
    float rotation = 0.0f; // bottom axis only
    TextMetrics metrics;
    bool shown = false;
};

// `extent` is the axis length in pixels the band trim is measured against (the plot width, or an
// estimate of it), `bottom` the bottom axis (the only one that rotates).
[[nodiscard]] AxisPlan prepare_axis(const ChartTextBackend& backend, const ChartAxisLabels& labels,
                                    const ChartAxisLabelOptions& options, bool axis_show,
                                    float scale, float extent, bool bottom);

// The height the bottom labels take below the plot, gap included; the width the left labels take
// left of it, gap included. Zero when the axis shows nothing.
[[nodiscard]] float bottom_labels_height(const AxisPlan& plan, float gap);
[[nodiscard]] float left_labels_width(const AxisPlan& plan, float gap);

// The indices to draw: all of them, or every k-th (k the smallest stride at which the drawn labels
// keep `gap` pixels apart) when hide_overlapping is set. `axis_start` and `axis_extent` place the
// fractions in pixels.
[[nodiscard]] std::vector<std::size_t> visible_labels(const AxisPlan& plan, bool bottom,
                                                      bool hide_overlapping, float axis_start,
                                                      float axis_extent, float gap);

} // namespace tessera::ui::chart::detail
