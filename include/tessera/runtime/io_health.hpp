// SPDX-License-Identifier: MIT
//
// I/O health: how much work one I/O lane is holding and how long its oldest task has waited
// (issue #1859, ADR-147 decision 5). The values are a *snapshot*: a caller reads them to decide
// whether to keep submitting (a continuous writer) or to report a saturated lane.
//
// The state is derived from two measurements the executor already owns: the number of admitted
// operations (its in-flight bound never lets that exceed the lane capacity) and the post time of
// the oldest one still pending. Congestion is a pure classification of those, so every transition
// is testable without a thread or a wall clock: drive a `ManualClock` and call `health()`.
//
// Thresholds are intentionally coarse: they tell a continuous writer to back off, not how many
// microseconds remain. `elevated_pending_fraction` is relative to the lane's in-flight bound, so a
// lane configured with four slots is Elevated at two and Saturated at four whatever the absolute
// numbers.

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::runtime {

// How loaded a lane is. Ordered: Normal < Elevated < Saturated.
enum class IoCongestion : std::uint8_t {
    Normal = 0,
    Elevated = 1,
    Saturated = 2,
};

[[nodiscard]] constexpr std::string_view io_congestion_name(IoCongestion state) noexcept {
    switch (state) {
    case IoCongestion::Normal:
        return "normal";
    case IoCongestion::Elevated:
        return "elevated";
    case IoCongestion::Saturated:
        return "saturated";
    }
    return "unknown";
}

// The cut-offs that turn a measurement into a state. A non-positive or non-finite threshold
// disables that rung; a positive default is what an executor gets when its config names none.
struct IoCongestionThresholds {
    // Oldest pending task at or past this age makes the lane Elevated.
    double elevated_age_seconds = 1.0;
    // Oldest pending task at or past this age makes the lane Saturated.
    double saturated_age_seconds = 5.0;
    // Fraction of the lane's in-flight bound at or past which the lane is Elevated (0.5 = half).
    double elevated_pending_fraction = 0.5;
};

// One lane's health at a point in time. `pending` counts queued *and* running operations; an
// empty lane reports age 0 and Normal so a caller can use the values without a null check.
struct IoLaneHealth {
    std::size_t pending = 0;
    double oldest_age_seconds = 0.0;
    IoCongestion congestion = IoCongestion::Normal;
};

struct IoHealth {
    IoLaneHealth interactive;
    IoLaneHealth background;
};

// Derives a lane's congestion from its pending count, its configured bound and the age of the
// oldest pending task. Pure, so the transitions are tested directly as well as through an
// executor.
[[nodiscard]] inline IoCongestion
classify_io_congestion(std::size_t pending, std::size_t capacity, double oldest_age_seconds,
                       const IoCongestionThresholds& thresholds = {}) noexcept {
    if (pending == 0 || capacity == 0) {
        return IoCongestion::Normal;
    }
    const bool age_known = std::isfinite(oldest_age_seconds) && oldest_age_seconds >= 0.0;
    const double fraction = static_cast<double>(pending) / static_cast<double>(capacity);
    const bool at_bound = fraction >= 1.0;
    const bool saturated_by_age = age_known && std::isfinite(thresholds.saturated_age_seconds) &&
                                  thresholds.saturated_age_seconds > 0.0 &&
                                  oldest_age_seconds >= thresholds.saturated_age_seconds;
    if (at_bound || saturated_by_age) {
        return IoCongestion::Saturated;
    }
    const bool elevated_by_count = std::isfinite(thresholds.elevated_pending_fraction) &&
                                   thresholds.elevated_pending_fraction > 0.0 &&
                                   fraction >= thresholds.elevated_pending_fraction;
    const bool elevated_by_age = age_known && std::isfinite(thresholds.elevated_age_seconds) &&
                                 thresholds.elevated_age_seconds > 0.0 &&
                                 oldest_age_seconds >= thresholds.elevated_age_seconds;
    return (elevated_by_count || elevated_by_age) ? IoCongestion::Elevated : IoCongestion::Normal;
}

} // namespace tessera::runtime
