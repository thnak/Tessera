// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/ui/style/color/color.hpp"

#include <cstdint>
#include <string_view>

// The CSS Color 4 functions that name a colour in a space other than sRGB channels: `hwb()`,
// `lab()`, `lch()`, `oklab()`, `oklch()` and `color(<space> ...)`. Internal to the style library.
//
// The engine's colour is one sRGB `ColorRgba`, so every value is converted to sRGB when it is
// parsed. A colour outside the sRGB gamut (a wide-gamut `color(display-p3 ...)`, a very chromatic
// `oklch()`) is gamut mapped by reducing its OKLCH chroma at constant lightness and hue, the CSS
// Color 4 approach, not by clipping each channel. CSS Color 5 relative colour syntax
// (`oklch(from <color> l c h)`, with `currentColor`, channel keywords, plain arithmetic and
// `calc()`) is supported: the origin is resolved in the function's own space (`color_spaces.cpp`
// evaluates the substituted channels through the same conversions as the absolute grammar).
namespace tessera::ui::style::detail {

enum class SpaceParse : std::uint8_t {
    NotSpaceFunction, // the text is not one of these functions: the caller keeps parsing
    Invalid,          // it is one of them but malformed: an invalid colour, never a fallthrough
    Ok,
};

// `text` is the trimmed, lower-cased value. On `Ok`, `color` holds the sRGB result. `context`
// supplies `currentColor` for a relative origin and the nesting depth the origin is parsed at.
[[nodiscard]] SpaceParse parse_color_space_function(std::string_view text, ColorRgba& color,
                                                    const ColorContext& context, int depth);

} // namespace tessera::ui::style::detail
