// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/scroll_timeline.hpp"

#include <cstdint>

namespace tessera::ui::animation {

// The phase of a CSS `view()` timeline (CSS Scroll-Driven Animations Level 1, section "view()
// timelines") a progress is read within. The default animation range is `cover 0% cover 100%`;
// `animation-range` itself is a later slice, so production binding always reads `Cover` and the
// other phases exist as the pure algebra below (unit-tested, ready for that slice).
enum class ViewPhase : std::uint8_t { Cover, Entry, Exit, Contain, EntryCrossing, ExitCrossing };

// The travel (in the same units as the extents) from a phase's 0% event to its 100% event, and
// the distance already travelled from cover start (A) to that phase's 0% event. Pure functions
// of the two extents; non-finite extents sanitize to 0 and negative extents clamp to 0, mirroring
// `ScrollTimeline`'s per-field sanitization. `view_phase_travel(Contain, t, v)` is `v - t`:
// negative (empty) when the subject is larger than the scrollport. `view_phase_start` for a
// collapsed phase is its boundary-crossing distance from A (contain: where B and C cross, i.e.
// the cover midpoint an oversized subject covers the whole scrollport from).
// Declared before `ViewTimeline` because `set_phase` reads them (complete-class restriction).
[[nodiscard]] double view_phase_travel(ViewPhase phase, double subject_extent,
                                       double scrollport_extent) noexcept;
[[nodiscard]] double view_phase_start(ViewPhase phase, double subject_extent,
                                      double scrollport_extent) noexcept;

// The per-element view-timeline source of issue #1721 slice 3: one element's progress through its
// nearest scrollport, expressed with the same stored-floats + cached-progress + epoch surface as
// `ScrollTimeline` so the runtime's scrub machinery (progress -> elapsed mapping, epoch wake,
// held settle) is reused unchanged. Unlike `scroll()` the progress is PER SUBJECT, so the frame
// pipeline owns one of these per animated node and syncs it before the tick.
//
// Phase algebra (one axis, CSS px; subject start `a`, subject end `b = a + t`, scrollport start
// `s`, scrollport end `e = s + v`, subject extent `t`, scrollport extent `v`). Four edge events
// in travel order A < B < C < D when `t <= v`:
//   A: subject start meets scrollport end   (a == e) — first pixel visible
//   B: subject end meets scrollport end     (b == e) — subject fully entered
//   C: subject start meets scrollport start (a == s) — subject starts to leave
//   D: subject end meets scrollport start   (b == s) — last pixel visible
// Phases: cover = A..D, entry = A..B, contain = B..C, exit = C..D,
// entry-crossing = A..C, exit-crossing = B..D.
//
// Cover falls out of the `ScrollTimeline` rule through synthetic metrics: with
// `offset = s - a + v` (how far the scrollport's end has travelled past the subject's start),
// `viewport = v` and `content = 2v + t` (extent `content - viewport` == travel `v + t`), so
// progress is `clamp(offset / (v + t), 0, 1)` — exactly
// `(e - a) / (v + t)`, 0 at A and 1 at D. `set_cover` stores those metrics on the wrapped axis;
// `set_phase` stores the same offset against a per-phase (viewport, content) pair whose extent is
// the phase's travel, so every phase reads through the identical clamp. A phase whose nominal
// travel is not positive (contain of an oversized subject, where C precedes B) is DEFINED as
// progress 1 once the travel would have closed and 0 before — never NaN, never negative. The
// collapsed point is the crossing of its two boundary events (the midpoint of the cover range
// the pair spans); see `view_phase_progress`.
class ViewTimeline {
public:
    ViewTimeline() = default;

    void set_axis(ScrollAxis axis) noexcept {
        if (axis_ != axis) {
            axis_ = axis;
            timeline_.set_axis(axis);
        }
    }
    [[nodiscard]] ScrollAxis axis() const noexcept {
        return axis_;
    }
    [[nodiscard]] ViewPhase phase() const noexcept {
        return phase_;
    }

    // Syncs the cover progress for one axis from the subject/scrollport geometry in SCROLLPORT
    // coordinates: `scrollport_start`/`subject_start` are positions along the axis in the
    // scrollport's content space (subject start = its layout position inside the scroller's
    // content, scrollport start = the scroller's current offset), extents in the same units.
    // The viewport-relative form (no scrollable ancestor) passes scrollport start 0 and the
    // subject's world position. Bit-identical progress for identical inputs; the epoch bumps
    // only when the computed progress actually changes.
    void set_cover(float subject_start, float subject_extent, float scrollport_start,
                   float scrollport_extent) noexcept {
        phase_ = ViewPhase::Cover;
        apply(subject_start, subject_extent, scrollport_start, scrollport_extent);
    }

    // The same sync read within `phase` (see the class comment). Production binding uses cover;
    // this is the algebra the deferred `animation-range` slice will select.
    void set_phase(ViewPhase phase, float subject_start, float subject_extent,
                   float scrollport_start, float scrollport_extent) noexcept {
        phase_ = phase;
        if (phase == ViewPhase::Cover) {
            apply(subject_start, subject_extent, scrollport_start, scrollport_extent);
            return;
        }
        // Per-phase synthetic metrics on the same offset numerator `e - a`: extent is the
        // phase's travel, so progress is clamp((e - a - start_travel) / travel). A collapsed
        // (non-positive travel) phase pins at the synthetic 0 extent, which the wrapped
        // `ScrollTimeline` reads as progress 0; the collapsed-phase rule (1 past its crossing)
        // is applied after, by overwriting the progress through `force_progress`.
        double offset = 0.0;
        double viewport = 0.0;
        double content = 0.0;
        const double travel = view_phase_travel(phase, subject_extent, scrollport_extent);
        if (travel > 0.0) {
            const double start_travel = view_phase_start(phase, subject_extent, scrollport_extent);
            offset = static_cast<double>(scrollport_start) +
                     static_cast<double>(scrollport_extent) - static_cast<double>(subject_start) -
                     start_travel;
            viewport = 0.0;
            content = travel;
            // A negative travelled distance must read 0, not clamp through a negative offset;
            // the wrapped clamp already floors at 0, so this is exact.
            timeline_.set_axis_metrics(static_cast<float>(offset), static_cast<float>(viewport),
                                       static_cast<float>(content));
            return;
        }
        timeline_.set_axis_metrics(0.0F, 0.0F, 0.0F);
        // Collapsed phase: progress is 0 before the boundary crossing and 1 at/after it (and 0
        // before A, matching `view_phase_progress`).
        const double crossing = view_phase_start(phase, subject_extent, scrollport_extent);
        const double progressed = static_cast<double>(scrollport_start) +
                                  static_cast<double>(scrollport_extent) -
                                  static_cast<double>(subject_start);
        force_progress(progressed >= 0.0 && progressed >= crossing ? 1.0 : 0.0);
    }

    [[nodiscard]] double progress() const noexcept {
        return timeline_.progress();
    }
    [[nodiscard]] std::uint64_t epoch() const noexcept {
        return timeline_.epoch();
    }
    [[nodiscard]] bool changed_since(std::uint64_t last_epoch) const noexcept {
        return timeline_.changed_since(last_epoch);
    }
    // The wrapped timeline the runtime borrows (same pointer for the entry's life).
    [[nodiscard]] const ScrollTimeline* timeline() const noexcept {
        return &timeline_;
    }

private:
    void apply(float subject_start, float subject_extent, float scrollport_start,
               float scrollport_extent) noexcept {
        // ScrollTimeline progress is offset / (content - viewport): the cover travel is
        // `scrollport + subject`, so content must exceed the viewport by exactly that travel.
        const float offset = scrollport_start + scrollport_extent - subject_start;
        timeline_.set_axis_metrics(offset, scrollport_extent,
                                   scrollport_extent + scrollport_extent + subject_extent);
    }
    // Overwrites the wrapped progress (collapsed phases only; see `set_phase`). Epoch discipline
    // is preserved: identical forced values never bump it.
    void force_progress(double value) noexcept {
        if (value != timeline_.progress()) {
            // Re-derive through the metrics rule with a synthetic extent of 1: offset = value.
            timeline_.set_axis_metrics(static_cast<float>(value), 0.0F, 1.0F);
        }
    }

    ScrollAxis axis_ = ScrollAxis::Y;
    ViewPhase phase_ = ViewPhase::Cover;
    ScrollTimeline timeline_;
};

// The borrowed per-axis view-timeline pair one subject resolves through (issue #1721 slice 3):
// `view(x)` binds `x`, `view(y)`/`view()` binds `y` — the exact mirror of `ScrollTimelinePair`
// for the root scroller, so a node with both axes scrubbed binds per axis in one frame.
struct ViewTimelinePair {
    const ViewTimeline* x = nullptr;
    const ViewTimeline* y = nullptr;
};

[[nodiscard]] inline const ViewTimeline* view_for_axis(const ViewTimelinePair& pair,
                                                       ScrollAxis axis) noexcept {
    return axis == ScrollAxis::X ? pair.x : pair.y;
}

// The phase progress for one axis in scrollport coordinates — the pure reference the
// `ViewTimeline` setters must reproduce bit-for-bit: subject start `a` and extent `t`,
// scrollport start `s` and extent `v` (all one axis, same units). Always in [0, 1], never NaN:
// degenerate (zero/negative/non-finite) extents collapse per the phase rules above — a
// zero-extent scrollport still sweeps the subject through cover, and a zero-extent subject is a
// point that enters at A and leaves at D.
[[nodiscard]] double view_phase_progress(ViewPhase phase, float subject_start, float subject_extent,
                                         float scrollport_start, float scrollport_extent) noexcept;

} // namespace tessera::ui::animation
