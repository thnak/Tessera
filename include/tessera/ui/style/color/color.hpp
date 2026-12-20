// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/color_value.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// The resolved `color-scheme` a colour value is evaluated against. `light-dark()` is the only
// function that reads it (CSS Color 5 section 3): every other colour is scheme-independent, so a
// caller that has no scheme (a test stub, a theme generator) keeps the light branch by default.
struct ColorContext {
    bool dark = false;
    // The element's own resolved `color`, for CSS Color 5 relative colour syntax
    // (`oklch(from currentColor l c h)`). `parse_color` has no element, so the cascade fills this
    // in at computed-value time; a caller that leaves it nullopt gets a parse failure for
    // `from currentColor`, never a silently invented colour.
    const ColorRgba* current_color = nullptr;
};

// How many colour functions may enclose one another before the value is rejected
// (TESSERA_CSS_LIMIT_COLOR_DEPTH). `light-dark()` and `color-mix()` take colours as arguments, so
// they recurse through `parse_color`; a stylesheet is untrusted input, so the recursion needs a
// budget exactly like the selector and at-rule grammars do (security review finding S11). The
// bound is generous for real sheets - a hand-written theme nests two or three levels - and it is
// the same order as `kMaxNestedSelectorDepth` (16) and `kMaxAtRuleDepth` (32).
inline constexpr int kMaxColorFunctionDepth = 16;

// Parses one CSS colour: named, `#rgb[a]`/`#rrggbb[aa]`, `rgb()`/`rgba()`, `hsl()`/`hsla()`,
// `transparent`, `currentcolor` is NOT handled here (it is a keyword the cascade resolves),
// `light-dark()` and `color-mix()`. `light-dark()` picks its branch from `context`; `color-mix()`
// interpolates in the requested space. A nested function is evaluated recursively, so
// `color-mix(in oklab, light-dark(#fff, #000) 40%, red)` works.
//
// `depth` is the number of enclosing colour functions; callers outside this module pass 0. A value
// nested deeper than `kMaxColorFunctionDepth` is an invalid colour rather than a stack overflow.
ColorParseResult parse_color(std::string_view text, const ColorContext& context = {},
                             int depth = 0);

// The spaces the engine can interpolate two colours in (CSS Color 5 section 4.1, shared with
// `color-mix()`): `srgb`, `srgb-linear`, `lab`, `lch`, `oklab`, `oklch` and `hwb`.
enum class ColorInterpolationSpace : std::uint8_t {
    Srgb,
    SrgbLinear,
    Lab,
    Lch,
    Oklab,
    Oklch,
    Hwb,
};

// The interpolation space CSS Color 4 section 12 selects for two authored colour texts, used by
// animation sampling between keyframes:
// - two legacy colours (hex, a named colour, `rgb()`, `hsl()`, `hwb()`, `transparent`) interpolate
//   in sRGB, the historical default;
// - two colours in the same modern space among the spaces above interpolate in that space
//   (`lab()` with `lab()`, `oklch()` with `oklch()`, two `color(srgb-linear ...)`, two
//   `color-mix(in oklch, ...)` results, and so on);
// - any other pair interpolates in `oklab`, the CSS default when the spaces differ.
// A `color()` predefined space the engine cannot blend in (`display-p3`, `xyz`, ...) is treated as
// "some modern space": two of the same fall back to `oklab` rather than lying about the space.
// Nullopt when either text is not a colour this engine can resolve (`currentcolor`); the caller
// then keeps its discrete fallback.
[[nodiscard]] std::optional<ColorInterpolationSpace>
color_interpolation_space(std::string_view from, std::string_view to);

// Interpolates `from` (weight 0) toward `to` (weight 1) in `space`, premultiplied by alpha, with
// polar spaces taking the shorter hue arc. Both are resolved sRGB colours; the conversion into
// `space` and back is the one `color-mix()` uses, so an in-gamut authored colour round-trips.
[[nodiscard]] ColorRgba interpolate_color_in_space(const ColorRgba& from, const ColorRgba& to,
                                                   float t, ColorInterpolationSpace space);

} // namespace tessera::ui::style
