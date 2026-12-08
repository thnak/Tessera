// SPDX-License-Identifier: MIT
//
// Axis scales for the options-object chart API (docs/design/chart-options-api.md): "nice" linear
// ticks and calendar-aware time ticks over integer epoch seconds (UTC). Pure and deterministic: no
// clock, no locale, no random state. The same inputs give the same ticks on every host.

#pragma once

#include <cstdint>
#include <vector>

namespace tessera::ui::chart {

// A linear axis whose ends and step are round numbers. min <= data lo and max >= data hi, so every
// sample is inside [min, max]. tick(i) is min + i * step computed as (first + i) * step so the
// values do not drift.
struct ChartNiceScale {
    double min = 0.0;
    double max = 1.0;
    double step = 0.25;
    std::int64_t first_index = 0; // min == first_index * step
    int count = 0;                // number of ticks, min and max included

    [[nodiscard]] double tick(int index) const noexcept {
        return static_cast<double>(first_index + index) * step;
    }
};

// The nice scale for the data extent [lo, hi]. `target_ticks` (clamped to >= 2) is a goal, not a
// promise: the result has between target-2 and target+2 ticks in practice. Negative and non-zero
// origin extents are supported. `include_zero` grows the extent to contain 0 (bars, areas). A
// degenerate extent (lo == hi) is widened so the scale is never empty; a non-finite input yields
// the unit scale [0, 1].
[[nodiscard]] ChartNiceScale chart_nice_scale(double lo, double hi, int target_ticks = 6,
                                              bool include_zero = false) noexcept;

[[nodiscard]] std::vector<double> chart_nice_ticks(const ChartNiceScale& scale);

// Time ticks over [from, to] in epoch seconds, UTC. Sub-month steps are fixed lengths aligned to
// the epoch (1 s .. 7 d); longer spans step by whole months or years aligned to January 1 /
// month starts. Every tick lies inside [from, to]. step_seconds is set for fixed steps and
// step_months for calendar steps (the other is 0): the label formatter reads them to pick a format.
struct ChartTimeTicks {
    std::vector<std::int64_t> ticks;
    std::int64_t step_seconds = 0;
    int step_months = 0;
};

[[nodiscard]] ChartTimeTicks chart_time_ticks(std::int64_t from, std::int64_t to,
                                              int target_ticks = 6);

} // namespace tessera::ui::chart
