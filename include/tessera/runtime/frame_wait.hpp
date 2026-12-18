// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/runtime/frame_pacer.hpp"

#include <cmath>

namespace tessera::runtime {

struct FrameWaitResult {
    bool event = false;
    bool deadline = false;
};

// Idles between ticks until the pacer's next deadline. The wait itself is the platform's (ADR-142):
// this helper only asks it to pump up to the pacer's budget and reports whether a registered source
// ended the wait early. A ready or already-due pacer does not pump at all.
[[nodiscard]] inline FrameWaitResult wait_for_next_frame(hal::Platform& platform,
                                                         FramePacer& pacer) {
    const double now = hal::steady_now_seconds();
    const PaceDecision decision = pacer.ready(now);
    if (decision.render_now || decision.wait_seconds <= 0.0) {
        return FrameWaitResult{false, true};
    }
    const hal::PumpResult pumped = platform.pump(decision.wait_seconds);
    if (pumped.events_dispatched > 0) {
        return FrameWaitResult{true, false};
    }
    return FrameWaitResult{false, true};
}

} // namespace tessera::runtime
