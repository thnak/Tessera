// SPDX-License-Identifier: MIT
//
// Non-sRGB interpolation between animation keyframes (issue #1313, CSS Color 4 section 12):
// `color_interpolation_space` derives the space from the authored keyframe colours (legacy -> sRGB,
// anything with a modern colour -> oklab), and both the typed and the text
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
    good = expect(space("hwb(0 0% 0%)", "transparent") == Space::Srgb, "hwb is legacy") && good;
    // Chromium blends any pair with a modern colour in oklab, two of one space included.
    for (const std::string_view modern :
         {"oklch(0.6 0.2 30)", "oklab(0.6 0.2 0.1)", "lab(50 40 30)", "lch(50 40 30)",
          "color(srgb 1 0 0)", "color(display-p3 1 0 0)", "color-mix(in srgb, red, blue)",
          "oklch(from red l c h)"}) {
        good = expect(space(modern, modern) == Space::Oklab, "modern pair is oklab") && good;
        good = expect(space("red", modern) == Space::Oklab, "legacy and modern is oklab") && good;
    }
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
    // The shared primitive means an oklab blend equals `color-mix(in oklab, ...)` exactly.
    const ColorRgba mixed = parsed("color-mix(in oklab, red, blue)");
    const ColorRgba oklab = tessera::ui::style::interpolate_color_in_space(
        red, blue, 0.5f, ColorInterpolationSpace::Oklab);
    good = expect(std::abs(mixed.r - oklab.r) < 0.002f && std::abs(mixed.g - oklab.g) < 0.002f &&
                      std::abs(mixed.b - oklab.b) < 0.002f,
                  "oklab blend matches color-mix(in oklab)") &&
           good;
    // Chromium 159 computes `oklab(0.539974 0.0962087 -0.0928316)` halfway from red to blue.
    const ColorRgba chromium = parsed("oklab(0.539974 0.0962087 -0.0928316)");
    good =
        expect(std::abs(chromium.r - oklab.r) < 0.002f && std::abs(chromium.b - oklab.b) < 0.002f,
               "oklab midpoint matches Chromium") &&
        good;
    // Premultiplied alpha survives: a transparent end keeps the visible colour.
    const ColorRgba fade = tessera::ui::style::interpolate_color_in_space(
        ColorRgba{0, 0, 0, 0}, ColorRgba{1, 1, 1, 1}, 0.5f, ColorInterpolationSpace::Srgb);
    good = expect(std::abs(fade.a - 0.5f) < 0.001f && fade.r > 0.99f, "alpha is premultiplied") &&
           good;
    return good;
}

bool keyframe_text_and_typed_paths_blend_in_oklab() {
    constexpr std::string_view kFrom = "oklch(0.63 0.26 29)";
    constexpr std::string_view kTo = "oklch(0.45 0.31 264)";
    const std::string expected =
        tessera::ui::style::format_color(tessera::ui::style::interpolate_color_in_space(
            parsed(kFrom), parsed(kTo), 0.5f, ColorInterpolationSpace::Oklab));
    const std::string srgb = tessera::ui::style::format_color(
        tessera::ui::style::interpolate_color(parsed(kFrom), parsed(kTo), 0.5f));
    bool good =
        expect(sampled_value(sample_half(kFrom, kTo, false), "background-color") == expected,
               "text fallback blends oklch keyframes in oklab");
    good = expect(sampled_value(sample_half(kFrom, kTo, true), "background-color") == expected,
                  "typed keyframes blend oklch in oklab") &&
           good;
    good = expect(expected != srgb, "the oklab path is observably not the sRGB blend") && good;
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
    good = keyframe_text_and_typed_paths_blend_in_oklab() && good;
    good = legacy_keyframes_stay_in_srgb() && good;
    tessera::testing::out() << "color_interpolation: " << (good ? "ok" : "FAILED") << "\n";
    return good ? 0 : 1;
}
