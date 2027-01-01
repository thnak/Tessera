// SPDX-License-Identifier: MIT
//
// Per-run driver state for `WindowHost::Impl` (ADR-142 landing 2). The group's platform loop calls
// one window's run tick once per pump while its run is active; the wait happens in the platform
// between ticks, so this state replaces the old per-window park and keep the run-specific fields
// out of the already-budgeted `window_impl.hpp`.

#pragma once

#include "tessera/app/frame_guard.hpp"
#include "tessera/app/recovery_policy.hpp"

#include <cstdint>
#include <limits>

namespace tessera::app {

struct WindowRunState {
    bool active = false;
    bool finished = false;
    // The first pump iteration of a run has happened (or was past the recovery guards). The
    // startup repaint cause keys off this rather than `stats.frames`, because a window whose only
    // activity is OS-compositor layers presents no UI frames and must not force one every pump.
    bool started = false;
    bool force_frames = false;
    std::uint32_t max_frames = 0;
    double wait_seconds = std::numeric_limits<double>::infinity();
    double service_retry_wait = 0.0;
    // Non-zero when the last iteration ran a host frame that drew nothing and asked for another:
    // the next one waits this long (idle_policy.hpp, unpresented_wait_seconds).
    double unpresented_wait = 0.0;
    RecoveryPolicy recovery;
    FrameFailureGuard failures;
    BusyRetryBudget busy;
};

} // namespace tessera::app
