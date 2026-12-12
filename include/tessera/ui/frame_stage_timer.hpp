// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/runtime/clock.hpp"

namespace tessera::ui::frame {

// One observational duration bracket around a frame stage (the Phase 1 production timers,
// docs/design/perf-diagnostics-wiring.md). The pipeline brackets its own damage stage and the
// scopes compose with the host's style/layout bracket, so every nest is non-negative and every
// stage's sum is at most the frame total on a real clock. A null clock (the default for a directly
// constructed pipeline) or a ManualClock that never advances makes every duration exactly 0: the
// bracket never reads a wall clock itself, so deterministic tests see a field that was written
// with 0, never a flaky wall time.
class FrameStageTimer {
public:
    explicit FrameStageTimer(const runtime::Clock* clock) noexcept
        : clock_(clock) {
        if (clock_ != nullptr) {
            begin_ = clock_->now_seconds();
        }
    }

    // Milliseconds since construction, clamped to [0, ...): a clock that moved backwards or
    // disagreed with itself reports 0 instead of poisoning a diagnostics sum.
    [[nodiscard]] double elapsed_ms() const noexcept {
        if (clock_ == nullptr) {
            return 0.0;
        }
        const double elapsed = (clock_->now_seconds() - begin_) * 1000.0;
        return elapsed > 0.0 ? elapsed : 0.0;
    }

private:
    const runtime::Clock* clock_ = nullptr;
    double begin_ = 0.0;
};

} // namespace tessera::ui::frame
