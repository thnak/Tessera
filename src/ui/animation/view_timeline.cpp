// SPDX-License-Identifier: MIT

// The view-timeline phase algebra of issue #1721 slice 3 (docs/design/animation-runtime.md
// section 18). The header carries the contract and the event table; this file carries only the
// pure functions, so `ViewTimeline`'s setters stay a thin synthetic-metrics adapter over
// `ScrollTimeline` and the two MUST agree bit-for-bit (the unit suite pins both against this
// reference).

#include "tessera/ui/animation/view_timeline.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::animation {
namespace {

double sane(double value) noexcept {
    return std::isfinite(value) && value > 0.0 ? value : 0.0;
}

} // namespace

double view_phase_travel(ViewPhase phase, double subject_extent,
                         double scrollport_extent) noexcept {
    const double t = sane(subject_extent);
    const double v = sane(scrollport_extent);
    switch (phase) {
    case ViewPhase::Cover:
        return v + t;
    case ViewPhase::Entry:
    case ViewPhase::Exit:
        return t;
    case ViewPhase::Contain:
        return v - t;
    case ViewPhase::EntryCrossing:
    case ViewPhase::ExitCrossing:
        return v;
    }
    return v + t; // unreachable for a well-formed enum; cover is the safe default
}

double view_phase_start(ViewPhase phase, double subject_extent, double scrollport_extent) noexcept {
    const double t = sane(subject_extent);
    const double v = sane(scrollport_extent);
    switch (phase) {
    case ViewPhase::Cover:
    case ViewPhase::Entry:
    case ViewPhase::EntryCrossing:
        return 0.0; // A
    case ViewPhase::Contain:
        return t; // B: subject end reaches the scrollport end
    case ViewPhase::Exit:
        return v; // C: subject start reaches the scrollport start
    case ViewPhase::ExitCrossing:
        return t; // B
    }
    return 0.0;
}

double view_phase_progress(ViewPhase phase, float subject_start, float subject_extent,
                           float scrollport_start, float scrollport_extent) noexcept {
    const double a = std::isfinite(subject_start) ? static_cast<double>(subject_start) : 0.0;
    const double t = sane(subject_extent);
    const double s = std::isfinite(scrollport_start) ? static_cast<double>(scrollport_start) : 0.0;
    const double v = sane(scrollport_extent);
    // Distance travelled from A (subject start meets scrollport end): e - a.
    const double travelled = (s + v) - a;
    const double travel = view_phase_travel(phase, t, v);
    const double start = view_phase_start(phase, t, v);
    if (travel > 0.0) {
        return std::clamp((travelled - start) / travel, 0.0, 1.0);
    }
    // Collapsed phase (contain of an oversized subject, or a zero-travel entry/exit of a
    // zero-extent subject): the phase has no interval, so progress steps at its crossing —
    // `start` is exactly where its two boundary events meet (for contain, B and C coincide at
    // travelled == t == v when t == v; when t > v they have crossed and the step sits at the
    // nominal B distance, the point from which the subject covers the whole scrollport).
    // Before A (travelled < 0, subject start has not reached the scrollport end) the phase has
    // not begun: 0 — a zero-travel entry steps AT A, not before it.
    if (travelled < 0.0) {
        return 0.0;
    }
    return travelled >= start ? 1.0 : 0.0;
}

} // namespace tessera::ui::animation
