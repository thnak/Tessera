// SPDX-License-Identifier: MIT
//
// Issue #1721, slice 1: the scroll-timeline time source of the animation runtime
// (docs/design/animation-runtime.md section 18). `ScrollTimeline` progress math, a bound entry
// scrubbing forwards and backwards with no fill trap, no progress events for scrubbed
// entries, and the mapping across delay/iterations/direction. The wake, pause and
// retained-allocation behaviour lives in scroll_timeline_wake_tests.cpp.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using tessera::ui::animation::AnimationEvent;
using tessera::ui::animation::AnimationId;
using tessera::ui::animation::AnimationInput;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::AnimationTickResult;
using tessera::ui::animation::Direction;
using tessera::ui::animation::FillMode;
using tessera::ui::animation::KeyframeTiming;
using tessera::ui::animation::sample_keyframes;
using tessera::ui::animation::ScrollAxis;
using tessera::ui::animation::ScrollTimeline;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_timeline: " << message << "\n";
    }
    return condition;
}

bool near(double lhs, double rhs, double tolerance = 0.001) {
    return std::abs(lhs - rhs) <= tolerance;
}

Declaration declaration(std::string property, std::string value) {
    return Declaration{std::move(property), std::move(value), false, 0};
}

KeyframeStep step(double offset, std::string property, std::string value) {
    return KeyframeStep{offset, {declaration(std::move(property), std::move(value))}};
}

KeyframeBlock rise_block() {
    KeyframeBlock block;
    block.name = "scrub";
    block.steps.push_back(step(0.0, "opacity", "0"));
    block.steps.push_back(step(100.0, "opacity", "1"));
    return block;
}

const std::string* value_of(const std::vector<Declaration>& declarations,
                            std::string_view property) {
    for (const Declaration& declaration : declarations) {
        if (declaration.property == property) {
            return &declaration.value;
        }
    }
    return nullptr;
}

// The numeric value of `property` in a tick's first sample; -1 when absent.
double sampled(const AnimationTickResult& result, std::string_view property) {
    if (result.samples.empty()) {
        return -1.0;
    }
    const std::string* found = value_of(result.samples[0].declarations, property);
    return found == nullptr ? -1.0 : std::stod(*found);
}

// Sample equality between a runtime tick and `sample_keyframes` at the same elapsed time.
bool matches_direct(const AnimationTickResult& result, const KeyframeBlock& block,
                    const KeyframeTiming& timing, double elapsed) {
    const std::vector<Declaration> direct = sample_keyframes(block, timing, elapsed);
    if (result.samples.empty() || direct.size() != result.samples[0].declarations.size()) {
        return false;
    }
    for (std::size_t i = 0; i < direct.size(); ++i) {
        if (direct[i].property != result.samples[0].declarations[i].property ||
            direct[i].value != result.samples[0].declarations[i].value) {
            return false;
        }
    }
    return true;
}

// Progress math: clamping, the nothing-scrollable extent, non-finite sanitization, axis choice,
// and the epoch discipline (bumps only on a real progress change).
bool progress_math_tests() {
    bool ok = true;
    ScrollTimeline timeline;
    ok = expect(near(timeline.progress(), 0.0), "fresh timeline progress 0") && ok;
    ok = expect(timeline.axis() == ScrollAxis::Y, "default axis Y") && ok;
    timeline.set_axis_metrics(250.0F, 100.0F, 600.0F);
    ok = expect(near(timeline.progress(), 0.5), "half-scrolled progress") && ok;
    timeline.set_axis_metrics(500.0F, 100.0F, 600.0F);
    ok = expect(near(timeline.progress(), 1.0), "far edge progress 1") && ok;
    timeline.set_axis_metrics(10'000.0F, 100.0F, 600.0F);
    ok = expect(near(timeline.progress(), 1.0), "past the end clamps to 1") && ok;
    timeline.set_axis_metrics(-50.0F, 100.0F, 600.0F);
    ok = expect(near(timeline.progress(), 0.0), "before the start clamps to 0") && ok;
    timeline.set_axis_metrics(250.0F, 600.0F, 600.0F);
    ok = expect(near(timeline.progress(), 0.0), "nothing scrollable pins progress 0") && ok;
    timeline.set_axis_metrics(250.0F, 700.0F, 600.0F);
    ok = expect(near(timeline.progress(), 0.0), "inverted extent pins progress 0") && ok;
    timeline.set_axis_metrics(std::numeric_limits<float>::quiet_NaN(), 100.0F, 600.0F);
    ok = expect(near(timeline.progress(), 0.0), "non-finite offset sanitizes to 0") && ok;
    timeline.set_axis_metrics(250.0F, std::numeric_limits<float>::infinity(), 600.0F);
    ok = expect(near(timeline.progress(), 250.0 / 600.0),
                "non-finite viewport sanitizes to 0 (extent = content)") &&
         ok;

    // The two-axis form and the axis switch read the matching axis only.
    ScrollTimeline both;
    both.set_metrics(100.0F, 250.0F, 100.0F, 100.0F, 600.0F, 600.0F);
    ok = expect(near(both.progress(), 0.5), "Y axis reads Y metrics") && ok;
    both.set_axis(ScrollAxis::X);
    ok = expect(near(both.progress(), 0.2), "X axis reads X metrics") && ok;
    ok = expect(near(both.offset(), 100.0), "offset() follows the axis") && ok;

    // Epoch: bumps only when the computed progress actually changes.
    ScrollTimeline epoch_timeline;
    epoch_timeline.set_axis_metrics(250.0F, 100.0F, 600.0F);
    const std::uint64_t epoch = epoch_timeline.epoch();
    ok = expect(epoch > 0, "first progress change bumps the epoch") && ok;
    epoch_timeline.set_axis_metrics(250.0F, 100.0F, 600.0F);
    ok = expect(epoch_timeline.epoch() == epoch, "identical metrics keep the epoch") && ok;
    ok = expect(!epoch_timeline.changed_since(epoch), "unchanged epoch reports no change") && ok;
    epoch_timeline.set_axis_metrics(0.0F, 100.0F, 600.0F);
    ok = expect(epoch_timeline.changed_since(epoch), "moved progress reports the change") && ok;
    return ok;
}

// The crux: a bound entry derives elapsed from progress (never `dt`), scrubs backwards out of
// its own end state (no fill trap), stays active at p == 1, and emits no events.
bool scrub_runtime_tests() {
    bool ok = true;
    ScrollTimeline timeline;
    timeline.set_axis_metrics(0.0F, 100.0F, 600.0F); // progress 0
    AnimationRuntime runtime;
    KeyframeTiming timing;
    timing.duration = 1.0;
    timing.fill = FillMode::Forwards;
    AnimationInput input;
    input.target = 42;
    input.keyframes = rise_block();
    input.timing = timing;
    input.timeline = &timeline;
    const AnimationId id = runtime.start(input);

    const AnimationTickResult at_start = runtime.tick(0.016);
    ok = expect(at_start.samples.size() == 1, "scroll entry samples at progress 0") && ok;
    ok = expect(near(sampled(at_start, "opacity"), 0.0), "progress 0 is the from value") && ok;
    ok = expect(runtime.active() == 1, "scroll entry stays active") && ok;
    ok = expect(at_start.finished.empty(), "scroll entry never finishes by clock") && ok;
    ok = expect(!at_start.keep_awake, "entry starts stamped at the sampled epoch: no wake") && ok;

    // A tick with unchanged progress does not wake (the pacer may idle).
    const AnimationTickResult settled_tick = runtime.tick(0.016);
    ok = expect(!settled_tick.keep_awake, "settled progress does not keep awake") && ok;
    ok = expect(near(sampled(settled_tick, "opacity"), 0.0), "settled progress re-samples 0") && ok;

    timeline.set_axis_metrics(250.0F, 100.0F, 600.0F); // progress 0.5
    const AnimationTickResult half = runtime.tick(0.016);
    ok = expect(half.keep_awake, "moved progress wakes") && ok;
    ok = expect(near(sampled(half, "opacity"), 0.5), "progress 0.5 is the midpoint") && ok;
    ok = expect(matches_direct(half, input.keyframes, timing, 0.5),
                "midpoint equals sample_keyframes(elapsed = p * total)") &&
         ok;

    timeline.set_axis_metrics(500.0F, 100.0F, 600.0F); // progress 1
    const AnimationTickResult end = runtime.tick(0.016);
    ok = expect(near(sampled(end, "opacity"), 1.0), "progress 1 is the end value") && ok;
    ok = expect(runtime.active() == 1 && runtime.settled() == 0,
                "end state stays active while bound, never a fill") &&
         ok;
    ok = expect(end.finished.empty(), "progress 1 does not finish the entry") && ok;

    // Scrubbing back must re-sample earlier values: no fill trap.
    timeline.set_axis_metrics(125.0F, 100.0F, 600.0F); // progress 0.25
    const AnimationTickResult back = runtime.tick(0.016);
    ok = expect(back.keep_awake, "back-scrub wakes") && ok;
    ok = expect(near(sampled(back, "opacity"), 0.25), "back-scrub re-samples the earlier value") &&
         ok;
    ok = expect(matches_direct(back, input.keyframes, timing, 0.25),
                "back-scrub equals sample_keyframes(elapsed = 0.25)") &&
         ok;

    // dt never advances a scrubbed entry: a huge step at a settled offset changes nothing.
    const AnimationTickResult huge = runtime.tick(100.0);
    ok = expect(near(sampled(huge, "opacity"), 0.25), "dt does not advance a scrubbed entry") && ok;
    ok = expect(!huge.keep_awake, "huge dt at a settled offset still idles") && ok;

    // No progress events from scrubbing across the whole range (the pinned subset caveat).
    ok = expect(runtime.pending_events() == 0, "scrubbing queues no progress events") && ok;
    ok = expect(runtime.dispatch_events() == 0, "no events to deliver for a scrubbed entry") && ok;

    // Stop unbinds with existing stop semantics (a cancel is reported, as for any entry).
    ok = expect(runtime.stop(id), "stop removes a scroll entry") && ok;
    ok = expect(runtime.empty(), "runtime empty after stop") && ok;
    return ok;
}

// Delay is inside the progress span (elapsed = p * (delay + duration * iterations)); a negative
// delay shrinks the span and, while the total is not yet positive, pins progress at the start.
bool delay_mapping_tests() {
    bool ok = true;
    {
        ScrollTimeline timeline;
        timeline.set_axis_metrics(250.0F, 100.0F, 600.0F); // progress 0.5
        AnimationRuntime runtime;
        KeyframeTiming timing;
        timing.duration = 1.0;
        timing.delay = 0.5;
        timing.fill = FillMode::Both;
        AnimationInput input;
        input.target = 3;
        input.keyframes = rise_block();
        input.timing = timing;
        input.timeline = &timeline;
        runtime.start(input);
        // elapsed = 0.5 * (0.5 + 1) = 0.75, i.e. active 0.25 after the delay.
        const AnimationTickResult tick = runtime.tick(0.016);
        ok = expect(matches_direct(tick, input.keyframes, timing, 0.75),
                    "delay included: elapsed = p * (delay + duration * iterations)") &&
             ok;
        ok = expect(near(sampled(tick, "opacity"), 0.25), "delay shifts the midpoint") && ok;
    }
    {
        ScrollTimeline timeline;
        timeline.set_axis_metrics(250.0F, 100.0F, 600.0F); // progress 0.5
        AnimationRuntime runtime;
        KeyframeTiming timing;
        timing.duration = 1.0;
        timing.delay = -0.5;
        AnimationInput input;
        input.target = 4;
        input.keyframes = rise_block();
        input.timing = timing;
        input.timeline = &timeline;
        runtime.start(input);
        // elapsed = 0.5 * (-0.5 + 1) = 0.25: a negative delay starts part-way through.
        const AnimationTickResult tick = runtime.tick(0.016);
        ok = expect(matches_direct(tick, input.keyframes, timing, 0.25),
                    "negative delay: elapsed = p * (delay + total)") &&
             ok;
        ok = expect(near(sampled(tick, "opacity"), 0.75),
                    "negative delay starts part-way in (active 0.75)") &&
             ok;
    }
    {
        // A negative delay at least as large as the active span leaves a non-positive total:
        // progress is pinned at the effect start (elapsed 0) until the raw total turns positive.
        ScrollTimeline timeline;
        timeline.set_axis_metrics(250.0F, 100.0F, 600.0F); // progress 0.5
        AnimationRuntime runtime;
        KeyframeTiming timing;
        timing.duration = 1.0;
        timing.delay = -2.0;
        timing.fill = FillMode::Both;
        AnimationInput input;
        input.target = 5;
        input.keyframes = rise_block();
        input.timing = timing;
        input.timeline = &timeline;
        runtime.start(input);
        const AnimationTickResult tick = runtime.tick(0.016);
        ok = expect(matches_direct(tick, input.keyframes, timing, 0.0),
                    "non-positive effect total pins elapsed at 0") &&
             ok;
    }
    return ok;
}

// Infinite iterations scrub the first iteration only; zero duration keeps the sample path's
// fill behavior at every progress; restart keeps the binding and re-derives next tick.
bool infinite_zero_restart_tests() {
    bool ok = true;
    {
        ScrollTimeline timeline;
        timeline.set_axis_metrics(250.0F, 100.0F, 600.0F); // progress 0.5
        AnimationRuntime runtime;
        KeyframeTiming timing;
        timing.duration = 1.0;
        timing.iterations = std::numeric_limits<double>::infinity();
        AnimationInput input;
        input.target = 6;
        input.keyframes = rise_block();
        input.timing = timing;
        input.timeline = &timeline;
        runtime.start(input);
        const AnimationTickResult tick = runtime.tick(0.016);
        ok = expect(matches_direct(tick, input.keyframes, timing, 0.5),
                    "infinite iterations scrub the first iteration (delay + p * duration)") &&
             ok;
        ok = expect(runtime.active() == 1, "infinite scroll entry stays active") && ok;
    }
    {
        ScrollTimeline timeline;
        timeline.set_axis_metrics(500.0F, 100.0F, 600.0F); // progress 1
        AnimationRuntime runtime;
        KeyframeTiming timing;
        timing.duration = 0.0;
        timing.fill = FillMode::Forwards;
        AnimationInput input;
        input.target = 8;
        input.keyframes = rise_block();
        input.timing = timing;
        input.timeline = &timeline;
        runtime.start(input);
        const AnimationTickResult tick = runtime.tick(0.016);
        ok = expect(matches_direct(tick, input.keyframes, timing, 0.0),
                    "zero duration keeps the sample path's fill behavior") &&
             ok;
        ok = expect(runtime.active() == 1, "zero-duration scroll entry stays bound") && ok;
    }
    {
        ScrollTimeline timeline;
        timeline.set_axis_metrics(250.0F, 100.0F, 600.0F); // progress 0.5
        AnimationRuntime runtime;
        KeyframeTiming timing;
        timing.duration = 1.0;
        AnimationInput input;
        input.target = 9;
        input.keyframes = rise_block();
        input.timing = timing;
        input.timeline = &timeline;
        const AnimationId id = runtime.start(input);
        (void)runtime.tick(0.016);
        timeline.set_axis_metrics(125.0F, 100.0F, 600.0F); // progress 0.25
        ok = expect(runtime.restart(id), "restart a scroll entry") && ok;
        const AnimationTickResult tick = runtime.tick(0.016);
        ok = expect(near(sampled(tick, "opacity"), 0.25),
                    "restart keeps the binding; next tick re-derives from progress") &&
             ok;
        ok = expect(runtime.active() == 1, "restarted scroll entry stays bound") && ok;
    }
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = progress_math_tests() && ok;
    ok = scrub_runtime_tests() && ok;
    ok = delay_mapping_tests() && ok;
    ok = infinite_zero_restart_tests() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "scroll_timeline: ok\n";
    return 0;
}
