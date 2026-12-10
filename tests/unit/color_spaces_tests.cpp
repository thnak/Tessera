// SPDX-License-Identifier: MIT
//
// `hwb()`, `lab()`, `lch()`, `oklab()`, `oklch()` and `color()` (issue #1309): each converts to the
// engine's sRGB colour at parse time, with published reference values (CSS Color 4: red is
// lab(54.2905 80.8049 69.891) and oklch(0.628 0.2577 29.23)), a gamut map that reduces chroma
// instead of clipping, alpha, `none`, case-insensitivity and malformed calls.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/color_oklch.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace {

using tessera::ui::style::ColorRgba;
using tessera::ui::style::parse_color;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "color_spaces: " << message << "\n";
    }
    return condition;
}

bool is(const std::string& text, float r, float g, float b, float a = 1.0f,
        float tolerance = 0.015f) {
    const auto parsed = parse_color(text);
    const bool close = parsed.ok && std::abs(parsed.color.r - r) <= tolerance &&
                       std::abs(parsed.color.g - g) <= tolerance &&
                       std::abs(parsed.color.b - b) <= tolerance &&
                       std::abs(parsed.color.a - a) <= tolerance;
    if (!close) {
        tessera::testing::err() << "color_spaces: " << text << " parsed to ("
                                << (parsed.ok ? parsed.color.r : -1.0f) << ", " << parsed.color.g
                                << ", " << parsed.color.b << ", " << parsed.color.a << ")\n";
    }
    return close;
}

bool invalid(const std::string& text) {
    return expect(!parse_color(text).ok, "should be invalid: " + text);
}

bool lab_and_oklab() {
    bool ok = true;
    ok = is("lab(54.2905 80.8049 69.891)", 1, 0, 0) && ok;
    ok = is("oklch(0.628 0.2577 29.23)", 1, 0, 0) && ok;
    ok = is("lab(87.8185 -79.2711 80.9946)", 0, 1, 0, 1, 0.03f) && ok; // lime
    ok = is("lab(100 0 0)", 1, 1, 1) && ok;
    ok = is("lab(0 0 0)", 0, 0, 0) && ok;
    ok = is("lab(50% 0 0)", 0.466f, 0.466f, 0.466f) && ok; // L 50 is sRGB 119
    ok = is("lch(100 0 0)", 1, 1, 1) && ok;
    ok = is("lch(54.2905 106.84 40.85)", 1, 0, 0, 1, 0.02f) && ok;
    ok = is("oklab(1 0 0)", 1, 1, 1) && ok;
    ok = is("oklab(0.5 0 0)", 0.3885f, 0.3885f, 0.3885f) && ok;
    ok = is("oklab(0.628 0.2249 0.1258)", 1, 0, 0) && ok;
    ok = is("OKLCH(0.5 0 0)", 0.3885f, 0.3885f, 0.3885f) && ok;
    ok = is("oklch(none none none)", 0, 0, 0) && ok;
    ok = is("oklch(50% 0 0deg)", 0.3885f, 0.3885f, 0.3885f) && ok;
    return ok;
}

// An in-gamut sRGB colour survives the trip through the existing OKLCH transform and the
// oklch() parser, so the two agree on one definition of the space.
bool oklch_round_trip() {
    bool ok = true;
    for (const ColorRgba source :
         {ColorRgba{0.04f, 0.47f, 0.78f, 1.0f}, ColorRgba{0.9f, 0.6f, 0.1f, 1.0f},
          ColorRgba{0.3f, 0.3f, 0.3f, 1.0f}, ColorRgba{0.5f, 0.2f, 0.7f, 1.0f}}) {
        const auto oklch = tessera::ui::style::to_oklch(source);
        char text[96] = {};
        std::snprintf(text, sizeof(text), "oklch(%.6f %.6f %.4fdeg)", oklch.lightness, oklch.chroma,
                      oklch.hue);
        ok = is(text, source.r, source.g, source.b, 1.0f, 0.004f) && ok;
    }
    return ok;
}

bool alpha_and_gamut() {
    bool ok = true;
    ok = expect(std::abs(parse_color("oklch(0.5 0.1 200 / 50%)").color.a - 0.5f) < 1e-4f,
                "oklch alpha %") &&
         ok;
    ok = expect(std::abs(parse_color("lab(50 20 20 / 0.25)").color.a - 0.25f) < 1e-4f,
                "lab alpha") &&
         ok;
    // A very chromatic oklch stays in gamut and keeps its hue (reduced chroma, not clipped).
    const ColorRgba vivid = parse_color("oklch(0.7 0.4 150)").color;
    ok = expect(vivid.g > vivid.r && vivid.g > vivid.b && vivid.r >= 0.0f && vivid.g <= 1.0f &&
                    vivid.b >= 0.0f,
                "out-of-gamut oklch maps to a green inside sRGB") &&
         ok;
    // L above 1 is white, below 0 is black, whatever the chroma.
    ok = is("oklch(1.2 0.3 20)", 1, 1, 1) && ok;
    ok = is("lab(-5 40 40)", 0, 0, 0) && ok;
    return ok;
}

bool predefined_spaces() {
    bool ok = true;
    ok = is("color(srgb 1 0 0)", 1, 0, 0) && ok;
    ok = is("color(srgb 50% 0% 100% / 0.5)", 0.5f, 0, 1, 0.5f) && ok;
    ok = is("color(srgb-linear 0.214 0.214 0.214)", 0.5f, 0.5f, 0.5f) && ok;
    ok = is("color(srgb-linear 1 1 1)", 1, 1, 1) && ok;
    ok = is("color(display-p3 1 1 1)", 1, 1, 1) && ok;
    ok = is("color(a98-rgb 1 1 1)", 1, 1, 1) && ok;
    ok = is("color(rec2020 1 1 1)", 1, 1, 1) && ok;
    ok = is("color(prophoto-rgb 1 1 1)", 1, 1, 1) && ok;
    ok = is("color(prophoto-rgb 0 0 0)", 0, 0, 0) && ok;
    ok = is("color(xyz 0.95047 1 1.08883)", 1, 1, 1) && ok;
    ok = is("color(xyz-d65 0.4124 0.2127 0.0193)", 1, 0, 0) && ok;
    ok = is("color(xyz-d50 0.96430 1 0.82510)", 1, 1, 1) && ok;
    // display-p3 red is outside sRGB: mapped inside the gamut, still red.
    const ColorRgba p3 = parse_color("color(display-p3 1 0 0)").color;
    ok = expect(p3.r > 0.9f && p3.r <= 1.0f && p3.g >= 0.0f && p3.g < 0.35f && p3.b >= 0.0f &&
                    p3.b < 0.35f,
                "display-p3 red maps to an sRGB red") &&
         ok;
    // The display-p3 midpoint of grey is the same grey as sRGB.
    ok = is("color(display-p3 0.5 0.5 0.5)", 0.5f, 0.5f, 0.5f) && ok;
    return ok;
}

bool hwb_forms() {
    bool ok = true;
    ok = is("hwb(120 0% 0%)", 0, 1, 0) && ok;
    ok = is("hwb(0 0% 0%)", 1, 0, 0) && ok;
    ok = is("hwb(240deg 0% 0%)", 0, 0, 1) && ok;
    ok = is("hwb(0 100% 0%)", 1, 1, 1) && ok;
    ok = is("hwb(0 0% 100%)", 0, 0, 0) && ok;
    ok = is("hwb(0 50% 50%)", 0.5f, 0.5f, 0.5f) && ok; // white + black >= 100% is a grey
    ok = is("hwb(240 20% 20%)", 0.2f, 0.2f, 0.8f) && ok;
    ok = is("hwb(60 0 0 / 25%)", 1, 1, 0, 0.25f) && ok;
    ok = is("hwb(0.5turn 0% 0%)", 0, 1, 1) && ok;
    return ok;
}

bool malformed() {
    bool ok = true;
    for (const char* text :
         {"lab(50 20)", "lab(50 20 20 20)", "lab(a b c)", "oklch(0.5, 0.1, 200)", "oklch()",
          "color(foo 1 1 1)", "color(srgb 1 0)", "color(srgb 1 0 0 0)", "color()",
          "oklab(0.5 0.1 0.1 /)", "oklab(0.5 0.1 0.1 / x)", "hwb(0 0%)", "lch(50 20 20px)",
          "oklch(from red l c h)", "lab(50 20 20", "color(srgb 1 0 0 / 5 5)"}) {
        ok = invalid(text) && ok;
    }
    return ok;
}

} // namespace

int main() {
    const bool ok = lab_and_oklab() && oklch_round_trip() && alpha_and_gamut() &&
                    predefined_spaces() && hwb_forms() && malformed();
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "color_spaces: ok\n";
    return 0;
}
