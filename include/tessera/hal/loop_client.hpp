// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>

namespace tessera::hal {

// What one `Platform::pump` reports (ADR-142 section 1). The deadline is what a host loop uses to
// sleep correctly.
struct PumpResult {
    // Registered-source callbacks that ran in this pump. System events are not counted: the app
    // drains them with `Platform::poll_system_events` at the tick boundary.
    std::size_t events_dispatched = 0;
    // Seconds until the client next needs a tick; infinity when it is settled.
    double next_deadline_seconds = 0.0;
};

// What the loop asks of the app each iteration. Implemented once, by the group loop
// (`WindowDevice`). Called on the platform's thread only.
class LoopClient {
public:
    virtual ~LoopClient() = default;

    // Runs one app iteration: input, timers, completions, frames. Returns true when the client
    // wants another iteration at once (a frame is due), false when it is settled.
    virtual bool tick() = 0;

    // Seconds until the client next needs a tick; infinity (`runtime::kNoDeadline`) when settled.
    [[nodiscard]] virtual double next_deadline_seconds() = 0;
};

} // namespace tessera::hal
