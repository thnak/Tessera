// SPDX-License-Identifier: MIT

// End-to-end proof of generated `onAnimation*` / `onTransition*` handlers (issue #1318): the
// compiled Fader component receives scene animation events that bubble up from a child node, with
// the animation name and elapsed seconds, and its handlers set state from the payload. A second
// case runs the real frame pipeline and animation runtime, so the event path is the production one
// from a stylesheet-style animation to the generated handler. No GPU, no wall clock.

#include "tessera/testing/err_stream.hpp"
#include "Fader.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string_view>
#include <utility>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void test_bubbled_events_reach_the_handlers() {
    ui::Node root(1000);
    fader::Fader component;
    component.build(root);
    check(!root.children().empty() && !root.children().front()->children().empty(),
          "the component built its tree");
    if (root.children().empty() || root.children().front()->children().empty()) {
        return;
    }
    ui::Node& label = *root.children().front()->children().front();

    ui::Event end;
    end.type = ui::EventType::AnimationEnd;
    end.set_text("fade");
    end.timestamp_s = 0.75;
    check(ui::dispatch_event_to(label, end), "the event is dispatched");
    check(component.elapsed() == 0.75f,
          "onAnimationEnd bubbled from the child; e.elapsedTime is 0.75");

    ui::Event transition;
    transition.type = ui::EventType::TransitionEnd;
    transition.set_text("background-color");
    transition.timestamp_s = 0.2;
    (void)ui::dispatch_event_to(label, transition);
    check(component.last() == "background-color", "e.propertyName reached the string state");

    check(!component.started(), "no start yet");
    ui::Event start;
    start.type = ui::EventType::AnimationStart;
    (void)ui::dispatch_event_to(label, start);
    check(component.started(), "a parameterless onAnimationStart ran");
}

void test_runtime_to_generated_handler() {
    using tessera::rendering::DamageAccumulator;
    using tessera::rendering::DamageConfig;
    using tessera::rendering::rhi::Extent2D;
    ui::Node root(1000);
    fader::Fader component;
    component.build(root);
    if (root.children().empty() || root.children().front()->children().empty()) {
        check(false, "the component built its tree");
        return;
    }
    const ui::NodeId label_id = root.children().front()->children().front()->id();

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    ui::animation::AnimationRuntime animations;
    ui::layout::DamageTracker tracker;
    DamageAccumulator damage(DamageConfig{Extent2D{200, 200}, 8});
    ui::DirtyPass dirty;
    ui::frame::FramePipeline pipeline(animations, loop, tracker, damage, dirty);

    ui::animation::AnimationInput input;
    input.target = label_id;
    input.keyframes.name = "fade";
    input.keyframes.steps.push_back(
        ui::style::KeyframeStep{0.0, {ui::style::Declaration{"opacity", "0", false, 0}}});
    input.keyframes.steps.push_back(
        ui::style::KeyframeStep{100.0, {ui::style::Declaration{"opacity", "1", false, 0}}});
    input.timing.duration = 0.5;
    (void)animations.start(std::move(input));

    (void)pipeline.tick(root, 1.0 / 60.0);
    check(component.started(), "the animation's start reached onAnimationStart");
    check(component.elapsed() == 0.0f, "not ended yet");
    (void)pipeline.tick(root, 1.0);
    check(component.elapsed() == 0.5f, "the end reached onAnimationEnd with the active seconds");
}

} // namespace

int main() {
    test_bubbled_events_reach_the_handlers();
    test_runtime_to_generated_handler();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
