// SPDX-License-Identifier: MIT
//
// The value axis of the composed chart (docs/design/chart-axes-composition.md): a linear or
// logarithmic scale over [min, max], optionally reversed, with its major ticks. Pure and
// deterministic: no clock, no locale. `fraction` is snapped to a 2^-20 grid so a position that is
// mathematically a whole pixel does not depend on the last bit of the host's log().
//
// A fraction runs along the axis from its start edge (the bottom of a vertical axis, the left of a
// horizontal one) to its end; a reversed axis flips it, so the minimum sits at the far edge.
// ChartAxisTween (chart_axis_tween.hpp) interpolates two axes for the rescale animation.

#pragma once

#include "tessera/ui/chart/chart_axis_options.hpp"

#include <optional>
#include <vector>

namespace tessera::ui::chart {

struct ChartAxis {
    ChartAxisScale scale = ChartAxisScale::Linear;
    double base = 10.0; // logarithm base, used when scale is Log
    double min = 0.0;
    double max = 1.0;
    bool reversed = false;
    std::vector<double> ticks; // major ticks inside [min, max], ascending

    // The coordinate the axis is uniform in: the value, or its logarithm in `base`.
    [[nodiscard]] double space(double v) const noexcept;
    [[nodiscard]] double from_space(double s) const noexcept;
    // True for a value the axis can place: finite, and above zero on a log axis.
    [[nodiscard]] bool plottable(double v) const noexcept;
    [[nodiscard]] bool contains(double v) const noexcept;
    // 0..1 along the axis from its start edge; a value outside [min, max] clamps, and a
    // non-positive value on a log axis reads as the minimum.
    [[nodiscard]] double fraction(double v) const noexcept;
    // The inverse of fraction().
    [[nodiscard]] double value_at(double fraction) const noexcept;
    // Where bars start: 0 clamped into the domain, the minimum on a log axis.
    [[nodiscard]] double baseline() const noexcept;
};

struct ChartAxisInput {
    ChartAxisScale scale = ChartAxisScale::Linear;
    double log_base = 10.0;
    bool reversed = false;
    std::optional<double> min; // forced bounds; an inverted or (log) non-positive pair is ignored
    std::optional<double> max;
    int tick_amount = 6;
    bool include_zero = false; // linear only: bars and areas grow from zero
};

// The axis for the data extent [lo, hi] (lo > hi, or a non-finite end, means no data: the unit
// axis, [1, base] on a log axis). A linear axis uses the nice scale; a log axis rounds out to
// whole powers of the base unless a bound is forced.
[[nodiscard]] ChartAxis make_chart_axis(double lo, double hi, const ChartAxisInput& input);

// Major ticks of a log axis: every power of the base inside [min, max] (every k-th when there are
// more than `target`), plus the 2 and 5 multiples on a base-10 axis that spans two decades or
// fewer. Never empty for min < max: falls back to the end points.
[[nodiscard]] std::vector<double> chart_log_ticks(double min, double max, double base, int target);

} // namespace tessera::ui::chart
