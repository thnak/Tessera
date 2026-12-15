// SPDX-License-Identifier: MIT
//
// Issue #1721 slice 3: the pure `view()` phase algebra (docs/design/animation-runtime/
// section 18) — cover/entry/exit/contain/entry-crossing/exit-crossing boundaries at ±1px, the
// oversized-subject collapse, degenerate extents, bit-identical agreement between the pure
// reference (`view_phase_progress`) and the stored `ViewTimeline` setters, epoch discipline,
// and backwards scrubbing. Deterministic floats only; no clock, no scene.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"
#include "tessera/ui/animation/view_timeline.hpp"

#include <cmath>
#include <cstdint>
#include <limits>

namespace {

using tessera::ui::animation::ScrollAxis;
using tessera::ui::animation::view_phase_progress;
using tessera::ui::animation::view_phase_start;
using tessera::ui::animation::view_phase_travel;
using tessera::ui::animation::ViewPhase;
using tessera::ui::animation::ViewTimeline;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_timeline: " << message << "\n";
    }
    return condition;
}

bool near(double lhs, double rhs, double tolerance = 1e-9) {
    return std::abs(lhs - rhs) <= tolerance;
}

// Reference geometry used throughout: scrollport [s, s+100], subject extent 40 at start `a`.
// Travelled distance from A is (s+100) - a. Events: A at travelled 0, B at 40, C at 100,
// D at 140.
constexpr float kV = 100.0F;
constexpr float kT = 40.0F;

bool cover_boundaries() {
    bool ok = true;
    // A: subject start meets scrollport end (s=0, a=100) -> 0; 1px earlier still 0 (clamp).
    ok = expect(near(view_phase_progress(ViewPhase::Cover, 101.0F, kT, 0.0F, kV), 0.0),
                "cover before A clamps to 0") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Cover, 100.0F, kT, 0.0F, kV), 0.0),
                "cover at A is 0") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Cover, 99.0F, kT, 0.0F, kV), 1.0 / 140.0),
                "cover 1px past A") &&
         ok;
    // Midpoint of travel (70 of 140) is 0.5.
    ok = expect(near(view_phase_progress(ViewPhase::Cover, 30.0F, kT, 0.0F, kV), 0.5),
                "cover midpoint") &&
         ok;
    // D: subject end meets scrollport start (a=-40) -> 1; past it clamps to 1.
    ok = expect(near(view_phase_progress(ViewPhase::Cover, -40.0F, kT, 0.0F, kV), 1.0),
                "cover at D is 1") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Cover, -41.0F, kT, 0.0F, kV), 1.0),
                "cover past D clamps to 1") &&
         ok;
    // Scrolled equivalently: shifting both by the offset changes nothing.
    ok = expect(near(view_phase_progress(ViewPhase::Cover, 330.0F, kT, 300.0F, kV), 0.5),
                "cover is offset-invariant") &&
         ok;
    return ok;
}

bool entry_exit_contain_boundaries() {
    bool ok = true;
    // Entry: A (a=100) -> B (a=60): travel 40.
    ok = expect(near(view_phase_progress(ViewPhase::Entry, 100.0F, kT, 0.0F, kV), 0.0),
                "entry at A") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Entry, 80.0F, kT, 0.0F, kV), 0.5),
                "entry midpoint") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Entry, 60.0F, kT, 0.0F, kV), 1.0),
                "entry at B") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Entry, 59.0F, kT, 0.0F, kV), 1.0),
                "entry past B clamps") &&
         ok;
    // Contain: B (a=60) -> C (a=0): travel 60.
    ok = expect(near(view_phase_progress(ViewPhase::Contain, 61.0F, kT, 0.0F, kV), 0.0),
                "contain before B clamps to 0") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Contain, 60.0F, kT, 0.0F, kV), 0.0),
                "contain at B") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Contain, 30.0F, kT, 0.0F, kV), 0.5),
                "contain midpoint") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Contain, 0.0F, kT, 0.0F, kV), 1.0),
                "contain at C") &&
         ok;
    // Exit: C (a=0) -> D (a=-40): travel 40.
    ok = expect(near(view_phase_progress(ViewPhase::Exit, 1.0F, kT, 0.0F, kV), 0.0),
                "exit before C clamps to 0") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Exit, 0.0F, kT, 0.0F, kV), 0.0), "exit at C") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Exit, -20.0F, kT, 0.0F, kV), 0.5),
                "exit midpoint") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Exit, -40.0F, kT, 0.0F, kV), 1.0),
                "exit at D") &&
         ok;
    // Crossing phases: entry-crossing A->C (travel v=100), exit-crossing B->D (travel v=100).
    ok = expect(near(view_phase_progress(ViewPhase::EntryCrossing, 50.0F, kT, 0.0F, kV), 0.5),
                "entry-crossing midpoint") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::EntryCrossing, 0.0F, kT, 0.0F, kV), 1.0),
                "entry-crossing at C") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::ExitCrossing, 10.0F, kT, 0.0F, kV), 0.5),
                "exit-crossing midpoint") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::ExitCrossing, -40.0F, kT, 0.0F, kV), 1.0),
                "exit-crossing at D") &&
         ok;
    // Travel/start tables agree with the geometry above.
    ok = expect(near(view_phase_travel(ViewPhase::Cover, kT, kV), 140.0) &&
                    near(view_phase_travel(ViewPhase::Entry, kT, kV), 40.0) &&
                    near(view_phase_travel(ViewPhase::Contain, kT, kV), 60.0) &&
                    near(view_phase_travel(ViewPhase::Exit, kT, kV), 40.0) &&
                    near(view_phase_travel(ViewPhase::EntryCrossing, kT, kV), 100.0) &&
                    near(view_phase_start(ViewPhase::Contain, kT, kV), 40.0) &&
                    near(view_phase_start(ViewPhase::Exit, kT, kV), 100.0),
                "phase travel/start table") &&
         ok;
    return ok;
}

bool oversized_subject() {
    bool ok = true;
    // Subject 160 tall in a 100 scrollport: contain travel is -60 (collapsed). Cover travel 260.
    // Cover still sweeps 0..1 monotonically; entry ends at travelled 160, exit starts at 100
    // (they overlap — the subject covers the whole scrollport between them).
    ok = expect(near(view_phase_travel(ViewPhase::Contain, 160.0, 100.0), -60.0),
                "oversized contain travel is negative") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Cover, 100.0F, 160.0F, 0.0F, kV), 0.0),
                "oversized cover at A") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Cover, -30.0F, 160.0F, 0.0F, kV), 0.5),
                "oversized cover midpoint") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Cover, -160.0F, 160.0F, 0.0F, kV), 1.0),
                "oversized cover at D") &&
         ok;
    // Entry: A->B, B is at travelled 160 (a=-60).
    ok = expect(near(view_phase_progress(ViewPhase::Entry, -60.0F, 160.0F, 0.0F, kV), 1.0),
                "oversized entry completes at B") &&
         ok;
    // Exit: C->D, C is at travelled 100 (a=0); already 0.6 at the same midpoint geometry.
    ok = expect(near(view_phase_progress(ViewPhase::Exit, 0.0F, 160.0F, 0.0F, kV), 0.0),
                "oversized exit starts at C") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Exit, -80.0F, 160.0F, 0.0F, kV), 0.5),
                "oversized exit midpoint") &&
         ok;
    // Collapsed contain steps at its crossing (travelled == t == 160): 0 before, 1 at/after.
    // Never NaN, never negative-progress garbage.
    ok = expect(near(view_phase_progress(ViewPhase::Contain, 0.0F, 160.0F, 0.0F, kV), 0.0),
                "oversized contain before crossing is 0") &&
         ok;
    ok = expect(near(view_phase_progress(ViewPhase::Contain, -60.0F, 160.0F, 0.0F, kV), 1.0),
                "oversized contain at crossing is 1") &&
         ok;
    ok = expect(std::isfinite(view_phase_progress(ViewPhase::Contain, -30.0F, 160.0F, 0.0F, kV)),
                "oversized contain midpoint is finite") &&
         ok;
    // Equal sizes: contain travel 0, steps at B==C (a=0).
    ok = expect(near(view_phase_progress(ViewPhase::Contain, 1.0F, 100.0F, 0.0F, kV), 0.0) &&
                    near(view_phase_progress(ViewPhase::Contain, 0.0F, 100.0F, 0.0F, kV), 1.0),
                "equal-size contain steps at B==C") &&
         ok;
    return ok;
}

bool degenerate_extents() {
    bool ok = true;
    // Zero-extent subject is a point: enters at A, leaves at D (cover travel == v).
    ok = expect(near(view_phase_progress(ViewPhase::Cover, kV, 0.0F, 0.0F, kV), 0.0) &&
                    near(view_phase_progress(ViewPhase::Cover, 50.0F, 0.0F, 0.0F, kV), 0.5) &&
                    near(view_phase_progress(ViewPhase::Cover, 0.0F, 0.0F, 0.0F, kV), 1.0),
                "zero subject sweeps the scrollport") &&
         ok;
    // Zero-extent entry/exit collapse to a step at their event (travel 0): A==B is the
    // scrollport end (a == e == 100), so a=101 is before it (0) and a=100 is at/after (1).
    ok = expect(near(view_phase_progress(ViewPhase::Entry, 101.0F, 0.0F, 0.0F, kV), 0.0) &&
                    near(view_phase_progress(ViewPhase::Entry, 100.0F, 0.0F, 0.0F, kV), 1.0),
                "zero subject entry steps at A==B") &&
         ok;
    // Zero-extent scrollport: cover travel == t; the subject sweeps past the point.
    // A is subject start == scrollport end (0): a=0 -> 0; midpoint a=-20 -> 0.5; D a=-40 -> 1.
    ok = expect(near(view_phase_progress(ViewPhase::Cover, 0.0F, kT, 0.0F, 0.0F), 0.0) &&
                    near(view_phase_progress(ViewPhase::Cover, -20.0F, kT, 0.0F, 0.0F), 0.5) &&
                    near(view_phase_progress(ViewPhase::Cover, -40.0F, kT, 0.0F, 0.0F), 1.0),
                "zero scrollport cover sweeps the subject") &&
         ok;
    // Both zero: cover travel 0, steps at travelled >= 0 (point at/after the point).
    ok = expect(std::isfinite(view_phase_progress(ViewPhase::Cover, 5.0F, 0.0F, 0.0F, 0.0F)) &&
                    near(view_phase_progress(ViewPhase::Cover, 5.0F, 0.0F, 0.0F, 0.0F), 0.0) &&
                    near(view_phase_progress(ViewPhase::Cover, 0.0F, 0.0F, 0.0F, 0.0F), 1.0),
                "both-zero cover steps at coincidence") &&
         ok;
    // Negative and non-finite extents sanitize to 0 per field — never NaN out.
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = INFINITY;
    ok = expect(std::isfinite(view_phase_progress(ViewPhase::Cover, 10.0F, -5.0F, 0.0F, kV)) &&
                    std::isfinite(view_phase_progress(ViewPhase::Cover, nan, kT, 0.0F, kV)) &&
                    std::isfinite(view_phase_progress(ViewPhase::Entry, 10.0F, inf, 0.0F, kV)) &&
                    std::isfinite(view_phase_progress(ViewPhase::Contain, 10.0F, kT, inf, kV)),
                "poisoned inputs never yield NaN") &&
         ok;
    return ok;
}

// The stored `ViewTimeline` must reproduce the pure reference bit-for-bit on every phase, and
// epoch must bump only on an actual progress change (including scrub-back).
bool setter_matches_reference() {
    bool ok = true;
    const ViewPhase phases[] = {ViewPhase::Cover,         ViewPhase::Entry,
                                ViewPhase::Exit,          ViewPhase::Contain,
                                ViewPhase::EntryCrossing, ViewPhase::ExitCrossing};
    for (const ViewPhase phase : phases) {
        for (float a = 130.0F; a >= -180.0F; a -= 7.5F) {
            for (const float extent : {40.0F, 100.0F, 160.0F, 0.0F}) {
                ViewTimeline timeline;
                timeline.set_axis(ScrollAxis::Y);
                timeline.set_phase(phase, a, extent, 25.0F, kV);
                const double want = view_phase_progress(phase, a, extent, 25.0F, kV);
                if (!expect(timeline.progress() == want,
                            "setter reproduces reference bit-exactly")) {
                    return false;
                }
            }
        }
    }
    // Epoch discipline + backwards scrub.
    ViewTimeline timeline;
    timeline.set_axis(ScrollAxis::Y);
    timeline.set_cover(30.0F, kT, 0.0F, kV); // 0.5
    const std::uint64_t settled = timeline.epoch();
    timeline.set_cover(30.0F, kT, 0.0F, kV); // identical inputs
    ok = expect(timeline.epoch() == settled, "identical cover inputs never bump epoch") && ok;
    timeline.set_cover(65.0F, kT, 0.0F, kV); // scrub back to 0.25
    ok = expect(timeline.epoch() != settled && near(timeline.progress(), 0.25),
                "scrub back moves progress and bumps epoch once") &&
         ok;
    const std::uint64_t back = timeline.epoch();
    timeline.set_cover(65.0F, kT, 0.0F, kV);
    ok = expect(timeline.epoch() == back, "settled back-scrub holds epoch") && ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = cover_boundaries() && ok;
    ok = entry_exit_contain_boundaries() && ok;
    ok = oversized_subject() && ok;
    ok = degenerate_extents() && ok;
    ok = setter_matches_reference() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "view_timeline: ok\n";
    return 0;
}
