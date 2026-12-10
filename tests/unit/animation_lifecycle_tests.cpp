// SPDX-License-Identifier: MIT

// The life-cycle events of the animation runtime (docs/specs/jsx-intrinsics-v1/common-and-events.md
// section 5): run, start, iteration, end and cancel, their elapsed times and order, the bounded
// queue, and the reduced-motion clamp. Time is the dt the test passes to tick(): no wall clock.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui::animation;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "animation_lifecycle: " << message << "\n";
        ++failures;
    }
}

KeyframeBlock block(std::string name) {
    KeyframeBlock result;
    result.name = std::move(name);
    result.steps.push_back(KeyframeStep{0.0, {Declaration{"transform", "0", false, 0}}});
    result.steps.push_back(KeyframeStep{100.0, {Declaration{"transform", "1", false, 0}}});
    return result;
}

AnimationId start(AnimationRuntime& runtime, std::uint64_t target, const std::string& name,
                  double duration, double iterations = 1.0, double delay = 0.0) {
    AnimationInput input;
    input.target = target;
    input.keyframes = block(name);
    input.timing.duration = duration;
    input.timing.iterations = iterations;
    input.timing.delay = delay;
    return runtime.start(std::move(input));
}

struct Recorder {
    explicit Recorder(AnimationRuntime& runtime) {
        runtime.add_event_listener([this](const AnimationEvent& e) { events.push_back(e); });
    }
    // "start:spin@0.5 iter:spin@1 end:spin@3" style summary of what was delivered since last call.
    std::string drain() {
        std::string out;
        for (const AnimationEvent& e : events) {
            static const char* const kNames[] = {"run", "start", "iter", "end", "cancel"};
            out += std::string(out.empty() ? "" : " ") + kNames[static_cast<int>(e.phase)] + ":" +
                   std::string(e.name) + "@" + std::to_string(e.elapsed).substr(0, 4);
        }
        events.clear();
        return out;
    }
    std::vector<AnimationEvent> events;
};

void tick_and_dispatch(AnimationRuntime& runtime, double dt) {
    (void)runtime.tick(dt);
    (void)runtime.dispatch_events();
}

void test_start_iteration_end() {
    AnimationRuntime runtime;
    Recorder seen(runtime);
    (void)start(runtime, 1, "spin", 1.0, 3.0);
    tick_and_dispatch(runtime, 0.5);
    expect(seen.drain() == "start:spin@0.00", "start fires on the first tick, elapsed 0");
    tick_and_dispatch(runtime, 1.0); // t = 1.5: iteration 2 begins
    expect(seen.drain() == "iter:spin@1.00", "an iteration event at the boundary");
    tick_and_dispatch(runtime, 1.0); // t = 2.5
    expect(seen.drain() == "iter:spin@2.00", "the next iteration");
    tick_and_dispatch(runtime, 1.0); // t = 3.5: past the end
    expect(seen.drain() == "end:spin@3.00", "the last boundary is the end, never an iteration");
}

void test_delay_and_negative_delay() {
    AnimationRuntime runtime;
    Recorder seen(runtime);
    (void)start(runtime, 1, "late", 1.0, 1.0, 1.0);
    tick_and_dispatch(runtime, 0.5);
    expect(seen.drain().empty(), "no start inside the delay");
    tick_and_dispatch(runtime, 1.0);
    expect(seen.drain() == "start:late@0.00", "start when the delay has elapsed");
    tick_and_dispatch(runtime, 1.0);
    expect(seen.drain() == "end:late@1.00", "end after the active duration");

    AnimationRuntime early;
    Recorder offset(early);
    (void)start(early, 1, "ahead", 2.0, 1.0, -0.5);
    tick_and_dispatch(early, 0.1);
    expect(offset.drain() == "start:ahead@0.50", "a negative delay starts part-way in");
}

void test_zero_duration_fires_start_then_end() {
    AnimationRuntime runtime;
    Recorder seen(runtime);
    (void)start(runtime, 1, "jump", 0.0);
    tick_and_dispatch(runtime, 0.0);
    expect(seen.drain() == "start:jump@0.00 end:jump@0.00", "start then end in one tick");
}

void test_events_of_one_tick_are_ordered_by_time() {
    AnimationRuntime runtime;
    Recorder seen(runtime);
    (void)start(runtime, 1, "a", 1.5);
    (void)start(runtime, 2, "b", 1.0, 3.0);
    tick_and_dispatch(runtime, 5.0);
    expect(seen.drain() ==
               "start:a@0.00 start:b@0.00 iter:b@1.00 end:a@1.50 iter:b@2.00 end:b@3.00",
           "one big step still reports in the order the events happened");
}

void test_transition_run_start_end() {
    AnimationRuntime runtime;
    Recorder seen(runtime);
    TransitionSpec spec;
    spec.property = "opacity";
    spec.duration = 1.0f;
    (void)start_transition(runtime, 3, spec, "opacity", 0.0, 1.0);
    expect(runtime.dispatch_events() == 1 && seen.drain() == "run:opacity@0.00",
           "a transition reports run when it is created");
    tick_and_dispatch(runtime, 0.5);
    expect(seen.drain() == "start:opacity@0.00", "then start");
    tick_and_dispatch(runtime, 0.6);
    expect(seen.drain() == "end:opacity@1.00", "then end");
    expect(seen.events.empty(), "nothing else");
}

void test_cancel_cases() {
    AnimationRuntime runtime;
    Recorder seen(runtime);
    (void)start(runtime, 1, "a", 2.0);
    tick_and_dispatch(runtime, 0.5);
    seen.drain();
    (void)runtime.stop_target_name(1, "a");
    (void)runtime.dispatch_events();
    expect(seen.drain() == "cancel:a@0.50", "stopping an unfinished animation cancels it");
    tick_and_dispatch(runtime, 5.0);
    expect(seen.drain().empty(), "a cancelled animation never also ends");

    // A finished fill-forwards animation removed later fires nothing.
    AnimationInput filled;
    filled.target = 2;
    filled.keyframes = block("held");
    filled.timing.duration = 1.0;
    filled.timing.fill = FillMode::Forwards;
    (void)runtime.start(std::move(filled));
    tick_and_dispatch(runtime, 2.0);
    seen.drain();
    (void)runtime.stop_target_name(2, "held");
    (void)runtime.dispatch_events();
    expect(seen.drain().empty(), "removing a finished fill is silent");

    // clear() is a reset, not a cancel.
    (void)start(runtime, 3, "gone", 5.0);
    tick_and_dispatch(runtime, 0.1);
    seen.drain();
    runtime.clear();
    (void)runtime.dispatch_events();
    expect(seen.drain().empty(), "clear() is silent");

    // Supersession of a transition on the same property: cancel the old one, run the new one.
    TransitionSpec spec;
    spec.property = "opacity";
    spec.duration = 1.0f;
    (void)start_transition(runtime, 4, spec, "opacity", 0.0, 1.0);
    tick_and_dispatch(runtime, 0.25);
    seen.drain();
    (void)start_transition(runtime, 4, spec, "opacity", 0.5, 0.0);
    (void)runtime.dispatch_events();
    expect(seen.drain() == "cancel:opacity@0.25 run:opacity@0.00",
           "a superseded transition cancels, the replacement runs");

    // restart() of a running animation cancels it and starts it over.
    runtime.clear();
    const AnimationId id = start(runtime, 5, "again", 2.0);
    tick_and_dispatch(runtime, 0.5);
    seen.drain();
    (void)runtime.restart(id);
    tick_and_dispatch(runtime, 0.1);
    expect(seen.drain() == "cancel:again@0.50 start:again@0.00", "restart cancels then starts");
}

void test_paused_entries_report_nothing() {
    AnimationRuntime runtime;
    Recorder seen(runtime);
    const AnimationId id = start(runtime, 1, "p", 1.0);
    (void)runtime.pause(id);
    tick_and_dispatch(runtime, 2.0);
    expect(seen.drain().empty(), "a paused animation is silent");
    (void)runtime.resume(id);
    tick_and_dispatch(runtime, 0.0);
    expect(seen.drain() == "start:p@0.00", "and starts when resumed");
}

void test_queue_never_drops_a_lifecycle_event() {
    AnimationRuntime runtime;
    Recorder seen(runtime);
    for (std::uint64_t target = 1; target <= 300; ++target) {
        (void)start(runtime, target, "n", 1.0);
    }
    (void)runtime.tick(0.5);
    expect(runtime.pending_events() == 300, "every start is queued past the 256 reserve");
    expect(runtime.dropped_events() == 0, "no lifecycle event is dropped");
    expect(runtime.grown_events() == 44, "the growth is counted");
    expect(runtime.dispatch_events() == 300, "and all of them are delivered");
}

void test_only_iteration_events_are_dropped() {
    AnimationRuntime runtime;
    Recorder seen(runtime);
    for (std::uint64_t target = 1; target <= 300; ++target) {
        (void)start(runtime, target, "n", 1.0, 3.0);
    }
    (void)runtime.tick(1.5);
    expect(runtime.pending_events() >= 300, "all 300 starts are queued");
    expect(runtime.dropped_events() > 0, "iterations that do not fit are dropped and counted");
}

void test_reduced_motion_still_starts_and_ends() {
    AnimationRuntime runtime;
    runtime.set_reduced_motion(true);
    Recorder seen(runtime);
    (void)start(runtime, 1, "slide", 2.0, 4.0, 1.0);
    tick_and_dispatch(runtime, 0.0);
    expect(seen.drain() == "start:slide@0.00 end:slide@0.00",
           "a clamped animation fires start and end, no iterations");
}

void test_listener_may_start_and_stop_without_reentering() {
    AnimationRuntime runtime;
    int ends = 0;
    runtime.add_event_listener([&](const AnimationEvent& e) {
        if (e.phase == AnimationPhase::Start) {
            (void)runtime.stop_target_name(e.target, e.name); // queues a cancel for next time
            (void)runtime.dispatch_events();                  // a nested dispatch is a no-op
        }
        if (e.phase == AnimationPhase::End) {
            ++ends;
        }
    });
    (void)start(runtime, 1, "x", 1.0);
    (void)runtime.tick(0.5);
    expect(runtime.dispatch_events() == 1, "the start is delivered");
    expect(runtime.pending_events() == 1, "the cancel the listener caused waits for the next one");
    expect(runtime.dispatch_events() == 1 && ends == 0, "and arrives, with no end");
}

} // namespace

int main() {
    test_start_iteration_end();
    test_delay_and_negative_delay();
    test_zero_duration_fires_start_then_end();
    test_events_of_one_tick_are_ordered_by_time();
    test_transition_run_start_end();
    test_cancel_cases();
    test_paused_entries_report_nothing();
    test_queue_never_drops_a_lifecycle_event();
    test_only_iteration_events_are_dropped();
    test_reduced_motion_still_starts_and_ends();
    test_listener_may_start_and_stop_without_reentering();
    if (failures == 0) {
        tessera::testing::out() << "animation_lifecycle: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
