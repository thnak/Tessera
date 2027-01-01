// SPDX-License-Identifier: MIT

// The scroll-timeline time source of the animation runtime (issue #1721, docs/design/
// animation-runtime/ section 18): how a bound `ScrollTimeline`'s progress becomes the entry's
// elapsed time. Split out of runtime_tick.cpp, which sits at its line limit, the same split
// runtime_events.cpp took for the event half. The tick half (advance, finish, wake) lives in
// runtime_tick.cpp and calls `derive_scroll_elapsed` once per bound entry per tick.

#include "runtime_scroll.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::animation {

double scroll_elapsed(const KeyframeTiming& timing, double progress) noexcept {
    if (!std::isfinite(progress) || !std::isfinite(timing.delay) ||
        !std::isfinite(timing.duration) || timing.duration < 0.0 || std::isnan(timing.iterations) ||
        timing.iterations < 0.0) {
        return 0.0;
    }
    const double clamped = std::clamp(progress, 0.0, 1.0);
    double elapsed = 0.0;
    if (std::isfinite(timing.iterations)) {
        // The whole effect, delay included: progress 0 is the effect's start (the delay window,
        // filled backwards when the fill mode asks for it) and progress 1 is its end. A negative
        // delay shrinks the total; while the total is still <= 0 nothing has started yet.
        elapsed = clamped * (timing.delay + timing.duration * timing.iterations);
    } else {
        // Infinite iterations under a finite progress: scrub the first iteration only, after the
        // same delay offset a time-driven entry would sit in.
        elapsed = timing.delay + clamped * timing.duration;
    }
    return std::isfinite(elapsed) ? std::max(elapsed, 0.0) : 0.0;
}

void derive_scroll_elapsed(AnimationEntry& entry) noexcept {
    if (entry.timeline == nullptr) {
        return;
    }
    const double progress = range_progress(*entry.timeline, entry.view_range, entry.range);
    entry.timeline_moved = progress != entry.timeline_progress;
    entry.timeline_progress = progress;
    entry.elapsed = scroll_elapsed(entry.timing, entry.timeline_progress);
    entry.timeline_epoch = entry.timeline->epoch();
}

} // namespace tessera::ui::animation
