// SPDX-License-Identifier: MIT

// Scene delivery of the animation life-cycle events (docs/specs/jsx-intrinsics-v1/
// common-and-events.md section 5): the frame pipeline hands the runtime's queue to the scene at the
// tick boundary, target first and then each ancestor (they bubble), with the name and the elapsed
// time in seconds. ManualClock-driven: no wall clock.

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/event_payloads.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace {

using tessera::rendering::DamageAccumulator;
using tessera::rendering::DamageConfig;
using tessera::rendering::rhi::Extent2D;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::DirtyPass;
using tessera::ui::Event;
using tessera::ui::EventType;
using tessera::ui::Node;
using tessera::ui::animation::AnimationInput;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::frame::FramePipeline;
using tessera::ui::layout::DamageTracker;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

constexpr double kDt = 1.0 / 60.0;
int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "animation_scene_events: " << message << "\n";
        ++failures;
    }
}

struct Log {
    std::string text;
    void note(const std::string& entry) {
        text += (text.empty() ? "" : " ") + entry;
    }
};

struct Bound {
    Log* log;
    const char* who;
};

void on_event(void* context, const Event& event) {
    auto* bound = static_cast<Bound*>(context);
    const std::string name(tessera::ui::animation_event_info(event).name);
    bound->log->note(std::string(bound->who) + ":" + name + ":" +
                     std::to_string(static_cast<int>(event.type)));
}

KeyframeBlock block(const std::string& name) {
    KeyframeBlock result;
    result.name = name;
    result.steps.push_back(KeyframeStep{0.0, {Declaration{"opacity", "0", false, 0}}});
    result.steps.push_back(KeyframeStep{100.0, {Declaration{"opacity", "1", false, 0}}});
    return result;
}

struct Fixture {
    Fixture()
        : root(1),
          loop(clock),
          damage(DamageConfig{Extent2D{200, 200}, 8}),
          pipeline(animations, loop, tracker, damage, dirty) {
        root.set_bounds({0, 0, 200, 200});
        Node& parent = root.add_child(std::make_unique<Node>(2));
        parent.set_bounds({0, 0, 100, 100});
        parent.add_child(std::make_unique<Node>(3)).set_bounds({10, 10, 20, 20});
    }

    void start(std::uint64_t target, const std::string& name, double duration,
               double iterations = 1.0) {
        AnimationInput input;
        input.target = target;
        input.keyframes = block(name);
        input.timing.duration = duration;
        input.timing.iterations = iterations;
        (void)animations.start(std::move(input));
    }

    Node root;
    ManualClock clock;
    RuntimeLoop loop;
    AnimationRuntime animations;
    DamageAccumulator damage;
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline;
};

void test_bubbles_target_then_ancestors_with_payload() {
    Fixture fx;
    Log log;
    Bound child{&log, "child"};
    Bound parent{&log, "parent"};
    Bound unrelated{&log, "root"};
    Node* const parent_node = fx.root.children().front().get();
    Node* const child_node = parent_node->children().front().get();
    expect(child_node->bind_event(EventType::AnimationEnd, &on_event, &child), "bind child");
    expect(parent_node->bind_event(EventType::AnimationEnd, &on_event, &parent), "bind parent");
    expect(fx.root.bind_event(EventType::AnimationStart, &on_event, &unrelated), "bind root");
    fx.start(3, "fade", 0.1);

    (void)fx.pipeline.tick(fx.root, kDt);
    const int start_type = static_cast<int>(EventType::AnimationStart);
    const int end_type = static_cast<int>(EventType::AnimationEnd);
    expect(log.text == "root:fade:" + std::to_string(start_type),
           "start bubbles to the root binding only: " + log.text);
    log.text.clear();
    (void)fx.pipeline.tick(fx.root, 0.2);
    expect(log.text == "child:fade:" + std::to_string(end_type) +
                           " parent:fade:" + std::to_string(end_type),
           "end reaches the target, then its ancestor: " + log.text);
}

void test_payload_carries_seconds() {
    Fixture fx;
    static double seen_elapsed = -1.0;
    Node* const child_node = fx.root.children().front()->children().front().get();
    expect(child_node->bind_event(
               EventType::AnimationEnd,
               [](void*, const Event& event) {
                   seen_elapsed = tessera::ui::animation_event_info(event).elapsed_time;
               },
               nullptr),
           "bind");
    fx.start(3, "fade", 0.25);
    (void)fx.pipeline.tick(fx.root, 1.0);
    expect(seen_elapsed == 0.25, "elapsedTime is the active duration in seconds");
}

void test_removed_node_is_skipped_and_cancel_is_delivered() {
    Fixture fx;
    Log log;
    Bound child{&log, "child"};
    Node* const child_node = fx.root.children().front()->children().front().get();
    (void)child_node->bind_event(EventType::AnimationCancel, &on_event, &child);
    fx.start(3, "fade", 5.0);
    fx.start(99, "ghost", 0.1); // no node 99: nothing to deliver to, and no crash
    (void)fx.pipeline.tick(fx.root, kDt);
    (void)fx.animations.stop_target_name(3, "fade");
    (void)fx.pipeline.tick(fx.root, kDt);
    expect(log.text == "child:fade:" + std::to_string(static_cast<int>(EventType::AnimationCancel)),
           "a stop is delivered as animationcancel: " + log.text);
}

void test_handler_can_start_without_reentering_and_drops_are_counted() {
    Fixture fx;
    static AnimationRuntime* runtime = nullptr;
    runtime = &fx.animations;
    Node* const child_node = fx.root.children().front()->children().front().get();
    (void)child_node->bind_event(
        EventType::AnimationEnd,
        [](void*, const Event&) {
            AnimationInput next;
            next.target = 3;
            next.keyframes = block("second");
            next.timing.duration = 1.0;
            (void)runtime->start(std::move(next));
        },
        nullptr);
    fx.start(3, "first", 0.1);
    (void)fx.pipeline.tick(fx.root, 0.2);
    expect(fx.animations.active() == 1, "the handler started the next step");
    expect(fx.loop.should_render(), "and the loop is awake for its first tick");

    const auto before = tessera::ui::perf::snapshot();
    for (std::uint64_t i = 0; i < 300; ++i) {
        fx.start(3, "n" + std::to_string(i), 0.1, 3.0);
    }
    // Only iteration events are droppable (ADR-120): the starts grow the queue, the iterations
    // that would not fit are counted.
    (void)fx.pipeline.tick(fx.root, 0.15);
    const auto moved = tessera::ui::perf::delta(before, tessera::ui::perf::snapshot());
    expect(moved[static_cast<std::size_t>(tessera::ui::perf::Counter::AnimationEventsDropped)] > 0,
           "overflow reaches the diagnostics counter");
}

} // namespace

int main() {
    test_bubbles_target_then_ancestors_with_payload();
    test_payload_carries_seconds();
    test_removed_node_is_skipped_and_cancel_is_delivered();
    test_handler_can_start_without_reentering_and_drops_are_counted();
    if (failures == 0) {
        tessera::testing::out() << "animation_scene_events: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
