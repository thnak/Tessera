// SPDX-License-Identifier: MIT

#pragma once

namespace tessera::ui::frame {

// Borrowed per-frame content host, advanced by FramePipeline::tick.
// The pipeline never owns it; unregister before destruction.
class TickHost {
public:
    virtual ~TickHost() = default;
    // Idempotent; implementations forward to their players only when the value changed.
    virtual void set_reduced_motion(bool enabled) = 0;
    // Advance one frame by the same dt seconds the animation runtime receives.
    // Returns true while the host still owes a later frame.
    [[nodiscard]] virtual bool advance(double dt_seconds) = 0;
};

} // namespace tessera::ui::frame
