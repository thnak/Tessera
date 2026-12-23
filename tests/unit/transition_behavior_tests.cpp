// SPDX-License-Identifier: MIT
//
// `transition-behavior` (issue #1313): a keyword-to-keyword change transitions only with
// `allow-discrete`; everything the interpolator handles is unaffected.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/style_overlay.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/selector/selector_match.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <string>

namespace {

using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::apply_animation_result;
using tessera::ui::animation::parse_style_transitions;
using tessera::ui::animation::start_style_transitions;
using tessera::ui::style::ComputedStyle;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "transition_behavior: " << message << "\n";
        ++failures;
    }
}

std::string at(const ComputedStyle& before, const ComputedStyle& after, const char* transition,
               const char* behavior, const char* property, double seconds, std::size_t& started) {
    ComputedStyle declared = after;
    declared.set("transition", transition);
    if (behavior != nullptr) {
        declared.set("transition-behavior", behavior);
    }
    const auto parsed = parse_style_transitions(declared);
    AnimationRuntime runtime;
    started = start_style_transitions(runtime, 3, parsed.transitions, before, after).size();
    ComputedStyle shown = before;
    apply_animation_result(shown, runtime.tick(seconds), 3);
    const auto value = shown.find(property);
    return value != nullptr ? std::string(*value) : std::string();
}

} // namespace

int main() {
    ComputedStyle before;
    before.set("pointer-events", "auto");
    before.set("width", "10px");
    before.set("height", "auto");
    before.set("color", "red");
    ComputedStyle after;
    after.set("pointer-events", "none");
    after.set("width", "20px");
    after.set("height", "100px");
    after.set("color", "blue");

    std::size_t started = 0;
    at(before, after, "pointer-events 1s", nullptr, "pointer-events", 0.25, started);
    expect(started == 0, "normal: a keyword change does not transition");
    at(before, after, "all 1s", nullptr, "pointer-events", 0.25, started);
    expect(started == 2, "normal: all skips pointer-events and height, keeps width and color");

    expect(at(before, after, "pointer-events 1s", "allow-discrete", "pointer-events", 0.25,
              started) == "auto" &&
               started == 1,
           "allow-discrete: starts, still the old value before 50 percent");
    expect(at(before, after, "pointer-events 1s", "allow-discrete", "pointer-events", 0.75,
              started) == "none",
           "allow-discrete: flips after 50 percent");
    expect(at(before, after, "pointer-events 1s allow-discrete", nullptr, "pointer-events", 0.75,
              started) == "none" &&
               started == 1,
           "allow-discrete as a shorthand word");
    at(before, after, "all 1s allow-discrete", nullptr, "width", 0.25, started);
    expect(started == 4, "all with allow-discrete adds the two discrete properties");
    at(before, after, "pointer-events 1s allow-discrete", "normal", "pointer-events", 0.25,
       started);
    expect(started == 0, "the longhand wins over the shorthand word");

    ComputedStyle list;
    list.set("transition", "width 1s, pointer-events 1s");
    list.set("transition-behavior", "normal, allow-discrete");
    const auto parsed = parse_style_transitions(list);
    expect(parsed.ok && parsed.transitions.size() == 2 && !parsed.transitions[0].allow_discrete &&
               parsed.transitions[1].allow_discrete,
           "a behavior list pairs with the transitions");
    list.set("transition-behavior", "allow-discrete");
    const auto cycled = parse_style_transitions(list);
    expect(cycled.transitions[0].allow_discrete && cycled.transitions[1].allow_discrete,
           "a short list cycles");
    list.set("transition-behavior", "sometimes");
    expect(!parse_style_transitions(list).ok, "an unknown word makes the list invalid");

    // Transitions 2: visibility stays visible for the whole run when either end is.
    tessera::ui::style::KeyframeBlock fade;
    fade.steps.push_back({0.0, {{"visibility", "visible", false, 0}}});
    fade.steps.push_back({100.0, {{"visibility", "hidden", false, 0}}});
    tessera::ui::animation::KeyframeTiming timing;
    timing.duration = 1.0;
    timing.easing = {tessera::ui::animation::EasingKind::Linear};
    const auto mid = tessera::ui::animation::sample_keyframes(fade, timing, 0.9);
    expect(mid.size() == 1 && mid[0].value == "visible", "visibility holds visible until the end");

    // A transition between modern colours blends in oklab, not in the sRGB of their canonical
    // computed text (CSS Color 4 section 12; values as Chromium 159 computes them).
    const auto midpoint = [](const char* from, const char* to) {
        ComputedStyle start;
        start.set("color", from);
        ComputedStyle end;
        end.set("color", to);
        std::size_t count = 0;
        return at(start, end, "color 1s linear", nullptr, "color", 0.5, count);
    };
    const std::string oklab = tessera::ui::style::format_color(
        tessera::ui::style::parse_color("oklab(0.539974 0.0962087 -0.0928316)").color);
    expect(midpoint("color(srgb 1 0 0)", "blue") == oklab, "color() to a name blends in oklab");
    expect(midpoint("color-mix(in srgb, red, red)", "blue") == oklab, "a mix result is modern");
    expect(midpoint("red", "blue") == "rgb(128, 0, 128)", "legacy colours stay in sRGB");

    const auto sheet = tessera::ui::style::compile_stylesheet(
        ".a { color: red; } .b { color: oklch(from blue l c h); }"
        ".c { --tone: blue; color: color-mix(in srgb, var(--tone), var(--tone)); }");
    for (const char* cls : {"b", "c"}) {
        std::size_t count = 0;
        tessera::ui::style::StyleNode element;
        element.set_classes({"a"});
        const ComputedStyle start = sheet.compute(element, nullptr);
        element.set_classes({cls});
        expect(at(start, sheet.compute(element, nullptr), "color 1s linear", nullptr, "color", 0.5,
                  count) == oklab,
               "a cascaded relative colour or mix is modern");
    }

    tessera::ui::style::PropertyRegistry registry;
    expect(registry.supported("transition-behavior") && registry.supported("animation-composition"),
           "both longhands are registered");

    return failures == 0 ? 0 : 1;
}
