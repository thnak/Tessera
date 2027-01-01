// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/animation_range.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::animation {
namespace {

double finite_or_zero(double value) noexcept {
    return std::isfinite(value) ? value : 0.0;
}

} // namespace

double range_progress(const ScrollTimeline& timeline, bool view,
                      const AnimationRange& range) noexcept {
    if (range == AnimationRange{}) {
        return timeline.progress();
    }
    const double offset = finite_or_zero(timeline.offset());
    const double viewport = std::max(finite_or_zero(timeline.viewport()), 0.0);
    const double content = std::max(finite_or_zero(timeline.content()), 0.0);
    // A view timeline stores `content = 2 * viewport + subject` and an offset measured from the
    // moment the subject first appears (see ViewTimeline).
    const double subject = std::max(content - 2.0 * viewport, 0.0);
    const double whole = view ? viewport + subject : std::max(content - viewport, 0.0);
    const auto distance = [&](const RangeEdge& edge) {
        double start = 0.0;
        double length = whole;
        if (view && edge.phase.has_value()) {
            start = view_phase_start(*edge.phase, subject, viewport);
            length = view_phase_travel(*edge.phase, subject, viewport);
        }
        return start + edge.fraction * length + edge.px;
    };
    const double from = distance(range.start);
    const double to = distance(range.end);
    if (to <= from) {
        // An empty range steps at its start, never before the timeline has begun.
        return offset >= from && whole > 0.0 ? 1.0 : 0.0;
    }
    return std::clamp((offset - from) / (to - from), 0.0, 1.0);
}

} // namespace tessera::ui::animation
