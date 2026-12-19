// SPDX-License-Identifier: MIT
//
// `animation-composition` (issue #1313): add and accumulate compose onto the underlying value, and
// animations stack in start order.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/composition.hpp"
#include "tessera/ui/animation/style_overlay.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <string>
#include <vector>

namespace {

using namespace tessera::ui::animation;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "animation_composition: " << message << "\n";
        ++failures;
    }
}

std::string composed(const char* property, const char* under, const char* effect,
                     Composition mode) {
    return compose_values(property, under, effect, mode).value_or("<replace>");
}

KeyframeBlock block(const char* name, const char* property, const char* from, const char* to) {
    KeyframeBlock result;
    result.name = name;
    result.steps.push_back(KeyframeStep{0.0, {Declaration{property, from, false, 0}}});
    result.steps.push_back(KeyframeStep{100.0, {Declaration{property, to, false, 0}}});
    return result;
}

std::string width_after(ComputedStyle style, const std::vector<KeyframeBlock>& blocks,
                        double seconds) {
    AnimationRuntime runtime;
    start_style_animations(runtime, 5, style, blocks);
    ComputedStyle shown = style;
    apply_animation_result(shown, runtime.tick(seconds), 5);
    const auto width = shown.find("width");
    return width != nullptr ? std::string(*width) : std::string();
}

} // namespace

int main() {
    expect(composed("width", "10px", "5px", Composition::Add) == "15px", "lengths add");
    expect(composed("width", "10px", "5px", Composition::Accumulate) == "15px",
           "lengths accumulate");
    expect(composed("width", "10px", "5%", Composition::Add) == "<replace>", "mixed units replace");
    expect(composed("width", "auto", "5px", Composition::Add) == "<replace>", "keywords replace");
    expect(composed("width", "10px", "5px", Composition::Replace) == "<replace>",
           "replace composes nothing");
    expect(composed("opacity", "0.25", "0.5", Composition::Add) == "0.75", "numbers add");
    expect(composed("transform", "translateX(10px)", "rotate(5deg)", Composition::Add) ==
               "translateX(10px) rotate(5deg)",
           "add appends transform functions");
    expect(composed("transform", "translateX(10px)", "translateX(5px)", Composition::Add) ==
               "translateX(10px) translateX(5px)",
           "add keeps matching functions apart");
    expect(composed("transform", "translateX(10px)", "translateX(5px)", Composition::Accumulate) ==
               "translateX(15px)",
           "accumulate sums matching functions");
    expect(composed("transform", "scale(2)", "scale(3)", Composition::Accumulate) == "scale(4)",
           "accumulate scale as a + b - 1");
    expect(composed("transform", "none", "rotate(5deg)", Composition::Accumulate) == "rotate(5deg)",
           "none is the identity");
    expect(composed("background-color", "rgb(255, 0, 0)", "rgb(0, 0, 255)", Composition::Add) ==
               tessera::ui::style::format_color({1.0f, 0.0f, 1.0f, 1.0f}),
           "colours add");

    ComputedStyle list;
    list.set("animation-name", "a, b, c");
    list.set("animation-duration", "1s");
    list.set("animation-composition", "add, accumulate");
    const auto parsed = parse_style_animations(list);
    expect(parsed.ok && parsed.animations.size() == 3 &&
               parsed.animations[0].composition == Composition::Add &&
               parsed.animations[1].composition == Composition::Accumulate &&
               parsed.animations[2].composition == Composition::Add,
           "the composition list cycles over the names");
    list.set("animation-composition", "merge");
    expect(!parse_style_animations(list).ok, "an unknown word makes the list invalid");

    // The effect runs 0px -> 10px on top of the underlying 100px.
    const std::vector<KeyframeBlock> grow = {block("grow", "width", "0px", "10px")};
    ComputedStyle add;
    add.set("width", "100px");
    add.set("animation-name", "grow");
    add.set("animation-duration", "1s");
    add.set("animation-timing-function", "linear");
    add.set("animation-composition", "add");
    expect(width_after(add, grow, 0.5) == "105px", "add composes onto the underlying width");
    add.set("animation-composition", "replace");
    expect(width_after(add, grow, 0.5) == "5px", "replace is unchanged");

    // Two stacked animations: the second adds onto the first's value, not the underlying one.
    const std::vector<KeyframeBlock> stack = {block("a", "width", "40px", "60px"),
                                              block("b", "width", "0px", "10px")};
    ComputedStyle stacked;
    stacked.set("width", "100px");
    stacked.set("animation-name", "a, b");
    stacked.set("animation-duration", "1s");
    stacked.set("animation-timing-function", "linear");
    stacked.set("animation-composition", "replace, add");
    expect(width_after(stacked, stack, 0.5) == "55px", "animations stack in start order");

    return failures == 0 ? 0 : 1;
}
