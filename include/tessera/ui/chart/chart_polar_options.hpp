// SPDX-License-Identifier: MIT
//
// Options of the polar chart group (docs/design/chart-polar.md): radialBar, gauge, polarArea,
// radar, funnel and pyramid. Plain data like the rest of ChartOptions; the group is read only by
// those types, every other type ignores it. Validation codes are TESSERA_CHART_POLAR_* (see
// chart_polar.hpp, validate_polar_options).

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace tessera::ui::chart {

// A gauge zone: the value range from the previous zone's `upto` (or the domain minimum) up to this
// `upto`, drawn faintly on the track in `color`; the value arc takes the colour of the zone that
// holds the value (thresholds sorted by `upto`, the value above the last one keeps the last
// colour).
struct ChartThresholdZone {
    double upto = 0.0;
    rendering::path::Rgba8 color;
};

// Funnel segments: Bars are centred bars whose width follows the value; Trapezoids join each
// segment to the next one's width, so the stack reads as one funnel.
enum class ChartFunnelStyle : std::uint8_t { Bars, Trapezoids };

struct ChartPolarOptions {
    // Angles in degrees, clockwise from 12 o'clock. Unset: a full circle for radialBar and a
    // 240 degree dial (-120 to 120) for gauge. radialBar and gauge only.
    std::optional<float> start_angle;
    std::optional<float> end_angle;
    // radialBar: the empty hole as a share of the outer radius, and the share of each ring's
    // pitch left empty between rings.
    float hollow_ratio = 0.3f;
    float ring_gap = 0.25f;
    // radialBar and gauge: the faint track behind the value arc (opacity of the axis colour; 0
    // draws none), the gauge arc thickness as a share of its radius, and round caps on the arc.
    float track_opacity = 0.22f;
    float gauge_thickness = 0.2f;
    bool rounded_caps = false;
    // Value domain of radialBar and gauge (default 0 to 100) and polarArea (default: nice scale
    // of the data). radar uses yaxis.min and yaxis.max.
    std::optional<double> min;
    std::optional<double> max;
    std::vector<ChartThresholdZone> thresholds; // gauge
    // radar: the number of grid rings, a circular grid instead of a polygon, and whether the
    // series polygons are filled (otherwise lines only).
    int rings = 5;
    bool circular_grid = false;
    bool filled = true;
    // funnel and pyramid: the empty band between segments in pixels, the funnel style, and the
    // width of the last trapezoid's bottom as a share of its top.
    float segment_gap = 3.0f;
    ChartFunnelStyle funnel_style = ChartFunnelStyle::Bars;
    float neck_ratio = 0.6f;
    // gauge: the min and max values at the arc ends, drawn with data labels on.
    bool show_range_labels = true;
    // Right-to-left layout: dials, wedge order and radar spokes turn counter-clockwise (the mirror
    // image), the legend and title swap their left and right edges. Funnel and pyramid are
    // symmetric and keep their shape.
    bool rtl = false;
};

} // namespace tessera::ui::chart
