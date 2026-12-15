// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/window.hpp"

#include <cmath>
#include <cstdint>
#include <limits>

namespace tessera::hal {

enum class WaitOutcome : std::uint8_t {
    Event,
    Deadline,
};

// Idles until `window` has at least one event queued or `deadline_seconds` is reached.
//
// The clock is `steady_now_seconds()`. A finite deadline is reached in slices bounded by the
// remaining time (and kMaxWaitSliceSeconds), so a wakeup cannot overshoot the deadline and an
// early non-event wakeup is re-checked. A non-finite deadline (`kNoDeadline`, i.e. infinity -
// the settled state with no pacer deadline, no timer, no caret flip and no prompt work) parks
// indefinitely: one unbounded platform wait instead of waking every slice, so a settled app
// costs zero wakes until a real event arrives. Event is returned as soon as the window reports
// one. A deadline in the past returns Deadline without waiting. Must be called on the window's
// owning thread.
//
// Platforms that cannot express an unbounded event wait (test stubs, Android's
// condition-variable wait without a joined wake) must translate infinity to their bounded
// fallback themselves - the callers keep the same no-deadline budget, which stays finite on
// those backends.
[[nodiscard]] inline WaitOutcome wait_for_events_until(Window& window, double deadline_seconds) {
    constexpr double kMaxWaitSliceSeconds = 0.05;
    if (!std::isfinite(deadline_seconds)) {
        return window.wait_for_events(std::numeric_limits<double>::infinity())
                   ? WaitOutcome::Event
                   : WaitOutcome::Deadline;
    }
    for (;;) {
        const double now = steady_now_seconds();
        if (!(deadline_seconds > now)) {
            return WaitOutcome::Deadline;
        }
        const double remaining = deadline_seconds - now;
        const double slice = remaining < kMaxWaitSliceSeconds ? remaining : kMaxWaitSliceSeconds;
        if (window.wait_for_events(slice)) {
            return WaitOutcome::Event;
        }
    }
}

} // namespace tessera::hal
