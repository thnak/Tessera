// SPDX-License-Identifier: MIT

// ADR-139 / element-transitions-v1 sections 4, 6 and 7: the view-transition controller's shared
// capture hook, pairing and diagnostics, low-power/reduced-motion policy, resize skip clearing the
// groups, the presence-suppression consume flag and diagnostics, all on the simulation clock.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/style_bridge.hpp"
#include "tessera/ui/animation/view_transition.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui::animation;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_transition_shared: " << message << "\n";
        ++failures;
    }
}

bool near(float lhs, float rhs, float eps = 0.02f) {
    return std::abs(lhs - rhs) <= eps;
}

SharedElementRect rect(float x, float y, float w, float h) {
    return SharedElementRect{x, y, w, h};
}

SharedElementCapture capture(const char* name, float x, float y, float w, float h, int order) {
    SharedElementCapture out;
    out.name = name;
    out.node_id = static_cast<std::uint64_t>(order + 1);
    out.rect = rect(x, y, w, h);
    out.paint_order = order;
    return out;
}

struct FakeTextures final : ViewTransitionTextures {
    int live = 0;
    bool allow = true;
    bool acquire(std::uint32_t, std::uint32_t) override {
        if (!allow) {
            return false;
        }
        ++live;
        return true;
    }
    void release() override {
        --live;
    }
};

ViewTransitionEnvironment window() {
    ViewTransitionEnvironment env;
    env.width = 800.0f;
    env.height = 600.0f;
    return env;
}

ViewTransitionSpec linear_spec(ViewTransitionEffect effect, float ms = 200.0f) {
    ViewTransitionSpec spec;
    spec.effect = effect;
    spec.duration_ms = ms;
    spec.easing = Easing{};
    return spec;
}

struct CaptureRig {
    SharedElementSnapshot old_snapshot;
    SharedElementSnapshot new_snapshot;
    int calls = 0;

    static void capture(void* context, SharedElementSnapshot& out) {
        auto* self = static_cast<CaptureRig*>(context);
        out = self->calls++ == 0 ? self->old_snapshot : self->new_snapshot;
    }
    ViewTransitionSharedCapture hook() {
        ViewTransitionSharedCapture capture_hook;
        capture_hook.context = this;
        capture_hook.capture = &capture;
        return capture_hook;
    }
};

struct DiagnosticLog {
    std::vector<std::pair<std::string, std::string>> events;
    static void emit(void* context, std::string_view code, std::string_view name) {
        static_cast<DiagnosticLog*>(context)->events.emplace_back(std::string(code),
                                                                  std::string(name));
    }
    SharedElementDiagnosticSink sink() {
        SharedElementDiagnosticSink out;
        out.context = this;
        out.emit = &emit;
        return out;
    }
};

void test_capture_pairing_and_sampling() {
    FakeTextures textures;
    ViewTransitionController vt(&textures);
    vt.set_environment(window());
    CaptureRig rig;
    rig.old_snapshot.elements.push_back(capture("card", 0, 0, 100, 50, 0));
    rig.new_snapshot.elements.push_back(capture("card", 100, 50, 200, 100, 0));
    auto hook = rig.hook();
    DiagnosticLog log;
    hook.diagnostics = log.sink();
    vt.set_shared_element_capture(hook);

    const auto handle = vt.start({}, linear_spec(ViewTransitionEffect::Slide));
    check(vt.shared_plan().groups.empty(), "no plan before the transition begins");
    vt.tick(0.0);
    check(rig.calls == 2, "old snapshot captured before update and new after");
    check(vt.state() == ViewTransitionState::Composing, "composing after capture and update");
    check(vt.shared_plan().paired == 1 && vt.shared_plan().groups.size() == 1,
          "paired group planned");
    check(vt.shared_elements().present && vt.shared_elements().groups.size() == 1,
          "first composed frame samples the group");
    if (!vt.shared_elements().groups.empty()) {
        const SharedElementGroupSample& sample = vt.shared_elements().groups.front();
        check(near(sample.box.x, 0.0f) && near(sample.box.width, 100.0f),
              "progress 0 holds the old rectangle");
        check(near(sample.old_opacity, 1.0f) && near(sample.new_opacity, 0.0f),
              "progress 0 shows the old image");
    }

    vt.tick(0.1);
    check(near(vt.pseudo_tree().vars.progress, 0.5f), "half duration progress");
    if (!vt.shared_elements().groups.empty()) {
        const SharedElementGroupSample& sample = vt.shared_elements().groups.front();
        check(near(sample.box.x, 50.0f) && near(sample.box.y, 25.0f) &&
                  near(sample.box.width, 150.0f) && near(sample.box.height, 75.0f),
              "midpoint box is the lerp of the two rectangles");
        check(near(sample.old_opacity, 0.5f) && near(sample.new_opacity, 0.5f),
              "midpoint cross-fade");
    }

    vt.tick(0.3);
    check(vt.state() == ViewTransitionState::Composing &&
              handle.finished.reason() == ViewTransitionSkipReason::None,
          "last frame still composing");
    check(vt.shared_plan().groups.size() == 1, "plan retained through the last frame");
    vt.tick(0.316);
    check(vt.state() == ViewTransitionState::Idle, "finishes after the last frame");
    check(vt.shared_plan().groups.empty() && vt.shared_elements().groups.empty(),
          "plan and sample cleared at finish");
    check(textures.live == 0, "textures released");
    check(log.events.empty(), "no diagnostics for a clean pair");
}

void test_duplicates_budget_and_low_power() {
    // Duplicate in the old snapshot emits the diagnostic and neither takes part.
    {
        FakeTextures textures;
        ViewTransitionController vt(&textures);
        vt.set_environment(window());
        CaptureRig rig;
        rig.old_snapshot.elements.push_back(capture("dup", 0, 0, 10, 10, 0));
        rig.old_snapshot.elements.push_back(capture("dup", 0, 0, 10, 10, 1));
        auto hook = rig.hook();
        DiagnosticLog log;
        hook.diagnostics = log.sink();
        vt.set_shared_element_capture(hook);
        vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
        vt.tick(0.0);
        check(vt.shared_plan().duplicates == 1 && vt.shared_plan().groups.empty(),
              "duplicate excluded from the plan");
        check(log.events.size() == 1 && log.events[0].first == "TESSERA_VT_DUPLICATE_NAME" &&
                  log.events[0].second == "dup",
              "duplicate diagnostic reaches the controller sink");
        vt.skip();
        vt.tick(0.016);
    }

    // Environment max_shared_elements caps admission and diagnoses the rest.
    {
        FakeTextures textures;
        ViewTransitionController vt(&textures);
        auto env = window();
        env.max_shared_elements = 1;
        vt.set_environment(env);
        CaptureRig rig;
        rig.old_snapshot.elements.push_back(capture("a", 0, 0, 10, 10, 0));
        rig.new_snapshot.elements.push_back(capture("a", 0, 0, 10, 10, 0));
        rig.new_snapshot.elements.push_back(capture("b", 0, 0, 10, 10, 1));
        auto hook = rig.hook();
        DiagnosticLog log;
        hook.diagnostics = log.sink();
        vt.set_shared_element_capture(hook);
        vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
        vt.tick(0.0);
        check(vt.shared_plan().groups.size() == 1 && vt.shared_plan().over_budget == 1,
              "max_shared_elements limits the plan");
        check(log.events.size() == 1 && log.events[0].first == "TESSERA_VT_NAME_BUDGET" &&
                  log.events[0].second == "b",
              "over-budget diagnostic");
        vt.skip();
        vt.tick(0.016);
    }

    // Low power ignores names: no capture, root effect is crossfade even for Slide.
    {
        FakeTextures textures;
        ViewTransitionController vt(&textures);
        auto env = window();
        env.low_power = true;
        vt.set_environment(env);
        CaptureRig rig;
        rig.old_snapshot.elements.push_back(capture("card", 0, 0, 10, 10, 0));
        rig.new_snapshot.elements.push_back(capture("card", 0, 0, 10, 10, 0));
        vt.set_shared_element_capture(rig.hook());
        vt.start({}, linear_spec(ViewTransitionEffect::Slide));
        vt.tick(0.0);
        check(rig.calls == 0, "low power does not capture named subtrees");
        check(vt.shared_plan().groups.empty() && !vt.shared_elements().present,
              "low power drops all shared groups");
        check(vt.pseudo_tree().old_image.translate_x == 0.0f &&
                  vt.pseudo_tree().new_image.translate_x == 0.0f,
              "low power runs the root effect as a crossfade");
        vt.skip();
        vt.tick(0.016);
    }

    // Battery saver skips the whole transition before captur.
    {
        FakeTextures textures;
        ViewTransitionController vt(&textures);
        auto env = window();
        env.battery_saver = true;
        vt.set_environment(env);
        CaptureRig rig;
        vt.set_shared_element_capture(rig.hook());
        const auto handle = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
        vt.tick(0.0);
        check(rig.calls == 0 && textures.live == 0, "battery saver skips before capture");
        check(handle.finished.reason() == ViewTransitionSkipReason::LowPower,
              "battery saver reports LowPower");
    }
}

void test_reduced_motion_resize_and_suppression() {
    // Reduced motion: groups stay in place and cross-fade; root is a crossfade capped at 120 ms.
    {
        FakeTextures textures;
        ViewTransitionController vt(&textures);
        auto env = window();
        env.reduced_motion = true;
        vt.set_environment(env);
        CaptureRig rig;
        rig.old_snapshot.elements.push_back(capture("card", 0, 0, 100, 50, 0));
        rig.new_snapshot.elements.push_back(capture("card", 100, 50, 200, 100, 0));
        vt.set_shared_element_capture(rig.hook());
        ViewTransitionSpec spec = linear_spec(ViewTransitionEffect::Slide, 300.0f);
        spec.reduced_motion = ViewTransitionReducedMotion::Crossfade;
        const auto handle = vt.start({}, spec);
        vt.tick(0.0);
        check(vt.shared_elements().present && !vt.shared_elements().groups.empty(),
              "reduced motion still runs groups");
        if (!vt.shared_elements().groups.empty()) {
            const SharedElementGroupSample& sample = vt.shared_elements().groups.front();
            check(sample.in_place && near(sample.box.x, 100.0f) && near(sample.box.width, 200.0f),
                  "reduced motion holds the new rectangle");
        }
        check(vt.pseudo_tree().old_image.translate_x == 0.0f &&
                  vt.pseudo_tree().new_image.translate_x == 0.0f,
              "reduced motion root effect is a crossfade");
        vt.tick(0.1);
        check(vt.pseudo_tree().vars.progress > 0.75f,
              "reduced motion duration is capped at 120 ms");
        vt.tick(0.25);
        vt.tick(0.266);
        check(handle.finished.resolved() &&
                  handle.finished.reason() == ViewTransitionSkipReason::None,
              "reduced-motion transition finishes");
    }

    // Resize during composition skips and clears the groups and textures.
    {
        FakeTextures textures;
        ViewTransitionController vt(&textures);
        vt.set_environment(window());
        CaptureRig rig;
        rig.old_snapshot.elements.push_back(capture("card", 0, 0, 100, 50, 0));
        rig.new_snapshot.elements.push_back(capture("card", 100, 50, 200, 100, 0));
        vt.set_shared_element_capture(rig.hook());
        const auto handle = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
        vt.tick(0.0);
        check(vt.shared_plan().groups.size() == 1 && textures.live == 1, "composing with group");
        auto resized = window();
        resized.width = 900.0f;
        vt.set_environment(resized);
        check(textures.live == 0, "resize releases textures immediately");
        check(vt.shared_plan().groups.empty() && vt.shared_elements().groups.empty(),
              "resize ends every shared group at once");
        vt.tick(0.016);
        check(handle.finished.reason() == ViewTransitionSkipReason::Resize,
              "finished resolves with the resize skip");
        check(vt.state() == ViewTransitionState::Idle, "idle after skip");
    }

    // The presence-suppression flag is set only when an update ran and is consumed once.
    {
        ViewTransitionController vt;
        vt.set_environment(window());
        vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
        vt.tick(0.0);
        check(!vt.consume_suppress_presence(), "no update callback means no presence suppression");
        vt.skip();
        vt.tick(0.016);

        int updates = 0;
        vt.start([&] { ++updates; }, linear_spec(ViewTransitionEffect::Crossfade));
        vt.tick(0.032);
        check(updates == 1, "update ran");
        check(vt.consume_suppress_presence(), "an update run flags presence suppression");
        check(!vt.consume_suppress_presence(), "the suppression flag is consumed once");
        vt.skip();
        vt.tick(0.048);
    }
}

void test_style_bridge_suppresses_presence_animations() {
    // element-transitions-v1 section 7: the style pass caused by a view-transition update must
    // not start presence (:entering/:exiting) transitions or keyframe animations.
    tessera::ui::Node root(1);
    root.set_bounds({0, 0, 100, 100});
    tessera::ui::Node& child = root.add_child(std::make_unique<tessera::ui::Node>(2));
    child.set_bounds({0, 0, 50, 50});
    std::unordered_map<tessera::ui::NodeId, tessera::ui::style::ComputedStyle> table;
    table.emplace(1, tessera::ui::style::ComputedStyle{});
    tessera::ui::style::ComputedStyle initial;
    initial.set("transition", "opacity 100ms linear");
    initial.set("opacity", "1");
    table.emplace(2, initial);
    const auto lookup =
        [](void* context,
           const tessera::ui::Node& node) -> const tessera::ui::style::ComputedStyle& {
        return static_cast<
                   std::unordered_map<tessera::ui::NodeId, tessera::ui::style::ComputedStyle>*>(
                   context)
            ->at(node.id());
    };
    tessera::ui::style::KeyframeBlock fade;
    fade.name = "fade";
    fade.steps.push_back(tessera::ui::style::KeyframeStep{
        0.0, {tessera::ui::style::Declaration{"opacity", "1", false, 0}}});
    fade.steps.push_back(tessera::ui::style::KeyframeStep{
        100.0, {tessera::ui::style::Declaration{"opacity", "0", false, 0}}});
    const std::vector<tessera::ui::style::KeyframeBlock> keyframes = {fade};

    tessera::ui::animation::AnimationRuntime runtime;
    tessera::ui::animation::StyleBridge bridge;
    const auto baseline = bridge.sync(runtime, root, +lookup, &table, keyframes);
    check(baseline.transitions_started == 0, "first sync is a baseline");

    // The presence state and style change inside a view-transition update: suppressed.
    child.set_pseudo_state(tessera::ui::style::PseudoState::Entering, true);
    tessera::ui::style::ComputedStyle entering;
    entering.set("transition", "opacity 100ms linear");
    entering.set("opacity", "0.5");
    entering.set("animation-name", "fade");
    entering.set("animation-duration", "100ms");
    table[2] = entering;
    const auto suppressed =
        bridge.sync(runtime, root, +lookup, &table, keyframes, {}, {}, nullptr, nullptr, true);
    check(suppressed.transitions_started == 0 && suppressed.animations_started == 0,
          "suppressed presence change starts no transition or keyframe animation");

    // The same change outside an update runs normally.
    tessera::ui::style::ComputedStyle changed = entering;
    changed.set("opacity", "0.25");
    table[2] = changed;
    const auto normal = bridge.sync(runtime, root, +lookup, &table, keyframes);
    check(normal.transitions_started == 1, "presence change outside an update transitions");
    check(normal.animations_started == 1, "presence change outside an update animates");
}

} // namespace

int main() {
    test_capture_pairing_and_sampling();
    test_duplicates_budget_and_low_power();
    test_reduced_motion_resize_and_suppression();
    test_style_bridge_suppresses_presence_animations();
    if (failures != 0) {
        tessera::testing::err() << "view_transition_shared: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
