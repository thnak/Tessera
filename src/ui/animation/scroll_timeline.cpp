// SPDX-License-Identifier: MIT

// The scene-free scroll source of issue #1721 (docs/design/animation-runtime.md section 18). The
// header carries the contract; this file carries only the progress rule, so the metric setters
// stay inline in the header.

#include "tessera/ui/animation/scroll_timeline.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::animation {

float ScrollTimeline::sanitize(float value) noexcept {
    return std::isfinite(value) ? value : 0.0F;
}

double ScrollTimeline::compute_progress() const noexcept {
    const double scroll_offset = static_cast<double>(sanitize(offset()));
    const double viewport_size = static_cast<double>(sanitize(viewport()));
    const double content_size = static_cast<double>(sanitize(content()));
    const double extent = content_size - viewport_size;
    if (!(extent > 0.0)) {
        return 0.0; // nothing scrollable (or a poisoned extent): pinned at the start edge
    }
    return std::clamp(scroll_offset / extent, 0.0, 1.0);
}

void ScrollTimeline::refresh() noexcept {
    const double next = compute_progress();
    // Bitwise inequality, not an epsilon: the epoch is the wake signal, and an epsilon would
    // swallow a real (if tiny) scrub step. Identical stored floats recompute the identical
    // double, so a settled offset never bumps the epoch.
    if (next != progress_) {
        progress_ = next;
        ++epoch_;
    }
}

} // namespace tessera::ui::animation
