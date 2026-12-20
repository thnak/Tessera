// SPDX-License-Identifier: MIT
//
// Non-sRGB interpolation between animation keyframes (issue #1313, CSS Color 4 section 12):
// `color_interpolation_space` derives the space from the authored keyframe colours (legacy -> sRGB,
// the same modern space -> that space, anything else -> oklab), and both the typed and the text
// sampling paths blend in it. Deterministic: no clock, fonts, network or GPU.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/syntax/keyframes.hpp"

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::animation::KeyframeTiming;
using tessera::ui::animation::sample_keyframes;
using tessera::ui::style::ColorInterpolationSpace;
using tessera::ui::style::ColorRgba;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "color_interpolation: " << message << "\n";
    }
    return condition;
}

ColorRgba parsed(std::string_view text) {
    const auto result = tessera::ui::style::parse_color(text);
    if (!result.ok) {
        tessera::testing::err() << "color_interpolation: failed to parse " << text << "\n";
    }
    return result.color;
}

std::string sampled_value(const std::vector<Declaration>& declarations, std::string_view property) {
    for (const Declaration& declaration : declarations) {
        if (declaration.property == property) {
            return declaration.value;
        }
    }
    return {};
}

// One keyframe pair of `background-color` declarations, sampled halfway. `typed` keeps the authored
// text and adds the resolved sRGB typed value, which is what a prepared stylesheet hands the
// runtime; an untyped block stays on the text fallback.
std::vector<Declaration> sample_half(std::string_view from, std::string_view to, bool typed) {
    KeyframeBlock block;
    block.name = "sweep";
    Declaration first{"background-color", std::string(from), false, 0};
    Declaration last{"background-color", std::string(to), false, 0};
    if (typed) {
        first.typed = tessera::ui::style::inline_color_value(parsed(from));
        last.typed = tessera::ui::style::inline_color_value(parsed(to));
    }
    block.steps.push_back(KeyframeStep{0.0, {std::move(first)}});
    block.steps.push_back(KeyframeStep{100.0, {std::move(last)}});
    KeyframeTiming timing;
    timing.duration = 1.0;
    timing.fill = tessera::ui::animation::FillMode::Forwards;
    return sample_keyframes(block, timing, 0.5);
}

bool selects_the_space_from_the_authored_syntax() {
    using Space = ColorInterpolationSpace;
    const auto space = tessera::ui::style::color_interpolation_space;
    bool good = expect(space("red", "blue") == Space::Srgb, "two legacy colours are sRGB");
    good = expect(space("#ff0000", "hsl(240 100% 50%)") == Space::Srgb,
                  "hex and hsl are both legacy") &&
           good;
    good = expect(space("oklch(0.6 0.2 30)", "oklch(0.7 0.1 200)") == Space::Oklch,
                  "two oklch colours interpolate in oklch") &&
           good;
    good = expect(space("oklab(0.6 0.2 0.1)", "oklab(0.7 0.1 0.2)") == Space::Oklab,
                  "two oklab colours interpolate in oklab") &&
           good;
    good = expect(space("lab(50 40 30)", "lab(70 10 20)") == Space::Lab, "two lab colours") && good;
    good =
        expect(space("lch(50 40 30)", "lch(70 10 200)") == Space::Lch, "two lch colours") && good;
    good = expect(space("color(srgb-linear 0.2 0.3 0.4)", "color(srgb-linear 0.6 0.7 0.8)") ==
                      Space::SrgbLinear,
                  "two srgb-linear colours") &&
           good;
    // Different spaces take the CSS default, oklab.
    good = expect(space("oklch(0.6 0.2 30)", "oklab(0.7 0.1 0.2)") == Space::Oklab,
                  "different modern spaces fall back to oklab") &&
           good;
    good = expect(space("red", "oklch(0.6 0.2 30)") == Space::Oklab,
                  "legacy and modern fall back to oklab") &&
           good;
    // A `color-mix()` result is in its interpolation space, so two mixes in the same space blend
    // there; an unsupported mix space takes the oklab fallback.
    good = expect(space("color-mix(in oklch, red, blue)", "color-mix(in oklch, red, white)") ==
                      Space::Oklch,
                  "color-mix(in oklch) results interpolate in oklch") &&
           good;
    good = expect(space("color-mix(in srgb, red, blue)", "color-mix(in srgb, red, white)") ==
                      Space::Srgb,
                  "color-mix(in srgb) results interpolate in sRGB") &&
           good;
    good =
        expect(space("color-mix(in hwb, red, blue)", "color-mix(in hwb, red, white)") == Space::Hwb,
               "color-mix(in hwb) results interpolate in hwb") &&
        good;
    good = expect(space("color-mix(in oklch, red, blue)", "oklch(0.6 0.2 30)") == Space::Oklch,
                  "a mix result and a matching space agree") &&
           good;
    good = expect(space("color-mix(in display-p3, red, blue)",
                        "color-mix(in display-p3, red, white)") == Space::Oklab,
                  "an unsupported mix space falls back to oklab") &&
           good;
    // A space the engine cannot blend in is "some modern space": two of them take oklab rather
    // than lying about blend space.
    good = expect(space("color(display-p3 1 0 0)", "color(display-p3 0 0 1)") == Space::Oklab,
                  "an unsupported predefined space falls back to oklab") &&
           good;
    // `currentcolor` has no resolved value here.
    good = expect(!space("currentcolor", "red").has_value(), "currentcolor is not interpolable") &&
           good;
    return good;
}

bool blends_in_the_selected_space() {
    const ColorRgba red = parsed("red");
    const ColorRgba blue = parsed("blue");
    // sRGB is byte-for-byte the existing `interpolate_color`.
    bool good = expect(tessera::ui::style::interpolate_color_in_space(
                           red, blue, 0.5f, ColorInterpolationSpace::Srgb) ==
                           tessera::ui::style::interpolate_color(red, blue, 0.5f),
                       "srgb matches interpolate_color");
    // The shared primitive means an oklch blend equals `color-mix(in oklch, ...)` exactly.
    const ColorRgba ok = parsed("color-mix(in oklch, red, blue)");
    const ColorRgba oklch = tessera::ui::style::interpolate_color_in_space(
        red, blue, 0.5f, ColorInterpolationSpace::Oklch);
    good = expect(std::abs(ok.r - oklch.r) < 0.002f && std::abs(ok.g - oklch.g) < 0.002f &&
                      std::abs(ok.b - oklch.b) < 0.002f,
                  "oklch blend matches color-mix(in oklch)") &&
           good;
    // The oklch sweep differs from the sRGB midpoint, which is the whole point of the feature.
    const ColorRgba srgb = tessera::ui::style::interpolate_color(red, blue, 0.5f);
    good = expect(std::abs(ok.r - srgb.r) > 0.01f || std::abs(ok.g - srgb.g) > 0.01f ||
                      std::abs(ok.b - srgb.b) > 0.01f,
                  "oklch midpoint differs from the sRGB midpoint") &&
           good;
    // Premultiplied alpha survives: a transparent end keeps the visible colour.
    const ColorRgba fade = tessera::ui::style::interpolate_color_in_space(
        ColorRgba{0, 0, 0, 0}, ColorRgba{1, 1, 1, 1}, 0.5f, ColorInterpolationSpace::Srgb);
    good = expect(std::abs(fade.a - 0.5f) < 0.001f && fade.r > 0.99f, "alpha is premultiplied") &&
           good;
    return good;
}

bool keyframe_text_and_typed_paths_blend_in_oklch() {
    constexpr std::string_view kFrom = "oklch(0.63 0.26 29)";
    constexpr std::string_view kTo = "oklch(0.45 0.31 264)";
    const std::string expected =
        tessera::ui::style::format_color(tessera::ui::style::interpolate_color_in_space(
            parsed(kFrom), parsed(kTo), 0.5f, ColorInterpolationSpace::Oklch));
    const std::string srgb = tessera::ui::style::format_color(
        tessera::ui::style::interpolate_color(parsed(kFrom), parsed(kTo), 0.5f));
    bool good =
        expect(sampled_value(sample_half(kFrom, kTo, false), "background-color") == expected,
               "text fallback blends oklch keyframes in oklch");
    good = expect(sampled_value(sample_half(kFrom, kTo, true), "background-color") == expected,
                  "typed keyframes blend oklch in oklch") &&
           good;
    good = expect(expected != srgb, "the oklch path is observably not the sRGB blend") && good;
    return good;
}

bool legacy_keyframes_stay_in_srgb() {
    const ColorRgba red = parsed("red");
    const ColorRgba blue = parsed("blue");
    const std::string expected =
        tessera::ui::style::format_color(tessera::ui::style::interpolate_color(red, blue, 0.5f));
    bool good =
        expect(sampled_value(sample_half("red", "blue", true), "background-color") == expected,
               "legacy typed keyframes keep the sRGB midpoint");
    good = expect(sampled_value(sample_half("red", "blue", false), "background-color") == expected,
                  "legacy text keyframes keep the sRGB midpoint") &&
           good;
    return good;
}

} // namespace

int main() {
    bool good = selects_the_space_from_the_authored_syntax();
    good = blends_in_the_selected_space() && good;
    good = keyframe_text_and_typed_paths_blend_in_oklch() && good;
    good = legacy_keyframes_stay_in_srgb() && good;
    tessera::testing::out() << "color_interpolation: " << (good ? "ok" : "FAILED") << "\n";
    return good ? 0 : 1;
}
