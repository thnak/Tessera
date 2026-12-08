// SPDX-License-Identifier: MIT
//
// The no-data and loading states of an options chart (options.no_data, options.loading,
// docs/design/chart-states.md). Plain options plus the pure helpers the raster uses.
//
// no_data: when no series holds a finite value and `enabled` is set, the chart draws `text`
// centred in the chart instead of failing validation (the NO_SERIES and SERIES_DATA errors become
// warnings). Off by default so an empty spec stays a developer error unless the author asks for
// the empty state (the TSX lowering sets it).
//
// loading: while `enabled`, the chart draws a skeleton of its kind (placeholder bars, a
// placeholder line) pulsing between two opacities, with `text` centred over it, whatever data the
// spec holds. The pulse is the only animation: a triangle wave over `period_ms`, advanced by the
// host's advance(dt) like every chart tween, and a still frame under reduced motion.

#pragma once

#include <cstddef>
#include <string>

namespace tessera::ui::chart {

struct ChartNoDataOptions {
    bool enabled = false;
    std::string text = "No data";
    float font_size = 14.0f;
};

struct ChartLoadingOptions {
    bool enabled = false;
    std::string text = "Loading";
    float font_size = 14.0f;
    double period_ms = 1200.0; // one full pulse; validation bounds it to 200..10000
};

// The skeleton pulse factor at `phase_ms` of a `period_ms` cycle: a triangle wave between 0.35
// and 0.75 starting and ending at the low value. Reduced motion holds the middle, 0.55.
[[nodiscard]] float chart_loading_pulse(double phase_ms, double period_ms,
                                        bool reduced_motion) noexcept;

} // namespace tessera::ui::chart
