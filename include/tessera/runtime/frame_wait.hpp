// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/runtime/frame_pacer.hpp"

#include <cmath>

namespace tessera::runtime {

struct FrameWaitResult {
    bool event = false;
    bool deadline = false;
};

// Idles between ticks until the pacer's next deadline. (Window event waiting moved to the
// platform layer, ADR-142.) This helper never spins and never blocks past the deadline.
[[nodiscard]] inline FrameWaitResult wait_for_next_frame(FramePacer& pacer) {
    const double now = hal::steady_now_seconds();
    const PaceDecision decision = pacer.ready(now);
    if (decision.render_now || decision.wait_seconds <= 0.0) {
        return FrameWaitResult{false, true};
    }
    hal::wait_until_seconds(now + decision.wait_seconds);
    return FrameWaitResult{false, true};
}

} // namespace tessera::runtime