// SPDX-License-Identifier: MIT
//
// Animation of registered `@property` custom properties (stylesheet-v1 section 10). A non-universal
// registration interpolates by its typed canonical form in transitions and `@keyframes`; a pair
// that does not share a type (a different union component, a keyword against a type) is discrete;
// universal (`*`) and unregistered custom properties keep the untyped path byte for byte. A custom
// property sample marks the full dirty chain so the style stage re-resolves its `var()` consumers.
//
// ManualClock-driven: no wall clock.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/loop_bridge.hpp"
#include "tessera/ui/animation/property_dirty.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/style_overlay.hpp"
#include "tessera/ui/animation/transition.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace animation = tessera::ui::animation;
namespace style = tessera::ui::style;
namespace runtime = tessera::runtime;
using tessera::ui::has_flag;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "animation_custom_property: " << message << "\n";
    }
    return condition;
}

std::string value_of(const style::ComputedStyle& computed, std::string_view property) {
    const auto value = computed.find(property);
    return value != nullptr ? std::string(*value) : std::string("<absent>");
}

const std::string* declaration_value(const animation::AnimationTickResult& result,
                                     std::string_view property) {
    for (const animation::AnimationSample& sample : result.samples) {
        for (const style::Declaration& declaration : sample.declarations) {
            if (declaration.property == property) {
                return &declaration.value;
            }
        }
    }
    return nullptr;
}

style::PropertyRegistration registration(std::string_view name, std::string_view syntax,
                                         bool universal = false, bool inherits = true,
                                         std::string initial = {}) {
    style::PropertyRegistration out;
    out.name = std::string(name);
    out.syntax = std::string(syntax);
    out.universal = universal;
    out.inherits = inherits;
    out.has_initial_value = !initial.empty();
    out.initial_value = std::move(initial);
    return out;
}

style::KeyframeBlock two_value_block(std::string_view name, std::string_view property,
                                     std::string_view from, std::string_view to) {
    style::KeyframeBlock block;
    block.name = std::string(name);
    block.steps.push_back(style::KeyframeStep{
        0.0, {style::Declaration{std::string(property), std::string(from), false, 0}}});
    block.steps.push_back(style::KeyframeStep{
        100.0, {style::Declaration{std::string(property), std::string(to), false, 0}}});
    return block;
}

std::string sample_custom_property(const style::KeyframeBlock& block, double progress,
                                   const std::vector<style::PropertyRegistration>* registrations) {
    animation::KeyframeTiming timing;
    timing.duration = 1.0;
    timing.easing = animation::Easing{};
    timing.fill = animation::FillMode::Forwards;
    const auto sampled = animation::sample_keyframes(block, timing, progress, registrations);
    for (const style::Declaration& declaration : sampled) {
        if (!declaration.property.empty()) {
            return declaration.value;
        }
    }
    return {};
}

runtime::RuntimeLoop loop_for(runtime::ManualClock& clock) {
    return runtime::RuntimeLoop(
        clock, runtime::RuntimeLoopConfig{runtime::FixedStepConfig{60.0, 250.0, 5, 1.0}, true});
}

// A registered `<length>` transition samples through intermediate values; injecting the sample
// into an unresolved consumer style and resolving `var()` moves `width` with it. The runtime's
// dirty result marks the style/layout chain a `var()` consumer needs.
bool registered_length_transition_moves_a_var_consumer() {
    style::StyleNode from_node;
    from_node.set_id("from");
    style::StyleNode to_node;
    to_node.set_id("to");
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "@property --len { syntax: '<length>'; inherits: true; initial-value: 0px; }\n"
        "#from { --len: 10px; }\n"
        "#to { --len: 20px; }\n");
    const style::ComputedStyle before = sheet.compute(from_node, nullptr);
    const style::ComputedStyle after = sheet.compute(to_node, nullptr);

    const animation::TransitionParseResult parsed =
        animation::parse_transition_list("--len 1s linear");
    if (!expect(parsed.ok && parsed.transitions.size() == 1, "parse --len transition")) {
        return false;
    }

    animation::AnimationRuntime runtime;
    runtime.set_property_registrations(&sheet.property_registrations());
    const auto ids =
        animation::start_style_transitions(runtime, 1, parsed.transitions, before, after);
    if (!expect(ids.size() == 1, "one custom property transition")) {
        return false;
    }

    runtime::ManualClock clock;
    runtime::RuntimeLoop loop = loop_for(clock);
    const animation::AnimationTickResult quarter = animation::tick_animations(runtime, loop, 0.25);
    const std::string* quarter_value = declaration_value(quarter, "--len");
    if (!expect(quarter_value != nullptr && *quarter_value == "12.5px",
                "typed length samples at a quarter")) {
        return false;
    }
    // Shape of the sample the frame pipeline sees: the custom property itself, no guessed
    // consumer.
    bool ok = expect(has_flag(quarter.dirty, tessera::ui::Dirty::Style) &&
                         has_flag(quarter.dirty, tessera::ui::Dirty::Layout) &&
                         has_flag(quarter.dirty, tessera::ui::Dirty::Paint) &&
                         has_flag(quarter.dirty, tessera::ui::Dirty::Render),
                     "a custom property sample dirties style, layout, paint and render");
    ok = expect(tessera::ui::animation::is_layout_property("--len") &&
                    tessera::ui::animation::is_essential_animation_property("--len"),
                "a custom property is layout-feeding and essential") &&
         ok;
    ok = expect(loop.should_render(), "a running transition requests a frame") && ok;

    // The consumer style is still unresolved here (the real style stage re-cascades it with the
    // animated value injected); `resolve_variables` then re-substitutes `width`. Each frame starts
    // from the declared style, so the sample is injected before resolution.
    const auto resolve_consumer = [&](const animation::AnimationTickResult& result) {
        style::ComputedStyle consumer;
        consumer.set("--len", "10px");
        consumer.set("width", "var(--len)");
        animation::apply_animation_result(consumer, result, 1);
        style::resolve_variables(consumer, nullptr, nullptr, sheet.environment(),
                                 &sheet.property_registrations());
        return consumer;
    };
    const style::ComputedStyle consumer = resolve_consumer(quarter);
    ok = expect(value_of(consumer, "--len") == "12.5px", "the sampled custom value is canonical") &&
         ok;
    ok = expect(value_of(consumer, "width") == "12.5px",
                "width: var(--len) moves to the sampled value") &&
         ok;

    clock.advance(0.5);
    const animation::AnimationTickResult three_quarter =
        animation::tick_animations(runtime, loop, 0.5);
    const std::string* later = declaration_value(three_quarter, "--len");
    if (!expect(later != nullptr && *later == "17.5px", "the sampled length keeps moving")) {
        return false;
    }
    ok = expect(value_of(resolve_consumer(three_quarter), "width") == "17.5px",
                "the consumer follows each sampled value") &&
         ok;
    return ok;
}

// A registered `<color>` keyframe animation interpolates in the regular colour machinery and
// canonicalizes to the same `rgb()` form the computed-value pass emits.
bool registered_color_keyframes_interpolate() {
    const std::vector<style::PropertyRegistration> registrations = {
        registration("--tint", "<color>", false, true, "black")};
    const style::KeyframeBlock block = two_value_block("tint", "--tint", "red", "blue");
    const std::string half = sample_custom_property(block, 0.5, &registrations);
    if (!expect(half == "rgb(128, 0, 128)", "a registered colour blends halfway")) {
        return false;
    }
    // Progress 0 returns the first step verbatim (every sampler does); from there on the typed
    // path serializes canonically, including the exact end.
    const std::string start = sample_custom_property(block, 0.0, &registrations);
    const std::string end = sample_custom_property(block, 1.0, &registrations);
    return expect(start == "red", "the start keeps the authored value") &&
           expect(end == "rgb(0, 0, 255)", "the end is the canonical colour");
}

// `<integer>` interpolates as a number and rounds; the untyped path would emit "1.5", which the
// registered syntax would then reject as guaranteed-invalid.
bool registered_integer_rounds() {
    const std::vector<style::PropertyRegistration> registrations = {
        registration("--n", "<integer>", false, true, "0")};
    const style::KeyframeBlock block = two_value_block("count", "--n", "0", "3");
    const std::string typed = sample_custom_property(block, 0.5, &registrations);
    const std::string untyped = sample_custom_property(block, 0.5, nullptr);
    return expect(typed == "2", "a registered integer rounds to an integer") &&
           expect(untyped == "1.5", "the untyped path is unchanged");
}

// Different components of a union, and a value the syntax rejects, are discrete: the value flips
// at 50%, never blending.
bool mismatched_syntax_is_discrete() {
    const std::vector<style::PropertyRegistration> unions = {
        registration("--u", "<length> | <number>", false, true, "0px")};
    const style::KeyframeBlock union_block = two_value_block("u", "--u", "10px", "2");
    const std::string early = sample_custom_property(union_block, 0.25, &unions);
    const std::string late = sample_custom_property(union_block, 0.75, &unions);

    const std::vector<style::PropertyRegistration> lengths = {
        registration("--len", "<length>", false, true, "0px")};
    const style::KeyframeBlock bad_block = two_value_block("len", "--len", "10px", "auto");
    const std::string bad_early = sample_custom_property(bad_block, 0.25, &lengths);
    const std::string bad_late = sample_custom_property(bad_block, 0.75, &lengths);
    return expect(early == "10px" && late == "2", "a union across types flips at 50%") &&
           expect(bad_early == "10px" && bad_late == "auto",
                  "a value the syntax rejects flips at 50%");
}

// Universal (`*`) and unregistered custom properties take the untyped path byte for byte: the old
// heuristics still interpolate matching numerics and flip everything else.
bool universal_and_unregistered_are_unchanged() {
    const std::vector<style::PropertyRegistration> universal = {registration("--any", "*", true)};
    const style::KeyframeBlock numeric = two_value_block("any", "--any", "10px", "20px");
    const std::string with_registration = sample_custom_property(numeric, 0.5, &universal);
    const std::string without = sample_custom_property(numeric, 0.5, nullptr);

    const style::KeyframeBlock words = two_value_block("any", "--any", "left", "right");
    const std::string word_early = sample_custom_property(words, 0.25, &universal);
    const std::string word_late = sample_custom_property(words, 0.75, &universal);
    return expect(with_registration == without,
                  "a universal registration takes the untyped path exactly") &&
           expect(with_registration == "15px", "the untyped numeric heuristic still blends") &&
           expect(word_early == "left" && word_late == "right",
                  "untyped keywords still flip at 50%");
}

// A registered `inherits: false` property animated on the parent does not leak into a child that
// does not declare it: the child computes the registered initial value.
bool inherits_false_does_not_leak_an_animated_value() {
    style::StyleNode parent;
    parent.set_tag("root");
    parent.set_id("app");
    style::StyleNode child;
    child.set_tag("view");
    child.set_classes({"child"});
    child.parent = &parent;
    parent.children().push_back(&child);

    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "@property --len { syntax: '<length>'; inherits: false; initial-value: 8px; }\n"
        "#app { --len: 10px; width: var(--len); }\n"
        ".child { height: var(--len); }\n");
    const style::ComputedStyle parent_style = sheet.compute(parent, nullptr);
    style::ComputedStyle animated = parent_style;
    animation::apply_declarations(animated, {style::Declaration{"--len", "4px", false, 0}});
    style::resolve_variables(animated, nullptr, nullptr, sheet.environment(),
                             &sheet.property_registrations());

    const style::ComputedStyle child_style = sheet.compute(child, &animated);
    return expect(value_of(animated, "--len") == "4px", "the parent holds the animated value") &&
           expect(!child_style.contains("--len"),
                  "the child does not inherit a non-inheriting animated value") &&
           expect(value_of(child_style, "height") == "8px",
                  "the child computes the registered initial value");
}

} // namespace

int main() {
    if (!registered_length_transition_moves_a_var_consumer()) {
        return 1;
    }
    if (!registered_color_keyframes_interpolate()) {
        return 2;
    }
    if (!registered_integer_rounds()) {
        return 3;
    }
    if (!mismatched_syntax_is_discrete()) {
        return 4;
    }
    if (!universal_and_unregistered_are_unchanged()) {
        return 5;
    }
    if (!inherits_false_does_not_leak_an_animated_value()) {
        return 6;
    }
    tessera::testing::out() << "animation_custom_property: ok\n";
    return 0;
}
