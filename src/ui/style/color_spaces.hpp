// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/color.hpp"

#include <cstdint>
#include <string_view>

// The CSS Color 4 functions that name a colour in a space other than sRGB channels: `hwb()`,
// `lab()`, `lch()`, `oklab()`, `oklch()` and `color(<space> ...)`. Internal to the style library.
//
// The engine's colour is one sRGB `ColorRgba`, so every value is converted to sRGB when it is
// parsed. A colour outside the sRGB gamut (a wide-gamut `color(display-p3 ...)`, a very chromatic
// `oklch()`) is gamut mapped by reducing its OKLCH chroma at constant lightness and hue, the CSS
// Color 4 approach, not by clipping each channel. Relative colour syntax (`from <color>`) is not
// supported and is an invalid colour.
namespace tessera::ui::style::detail {

enum class SpaceParse : std::uint8_t {
    NotSpaceFunction, // the text is not one of these functions: the caller keeps parsing
    Invalid,          // it is one of them but malformed: an invalid colour, never a fallthrough
    Ok,
};

// `text` is the trimmed, lower-cased value. On `Ok`, `color` holds the sRGB result.
[[nodiscard]] SpaceParse parse_color_space_function(std::string_view text, ColorRgba& color);

} // namespace tessera::ui::style::detail
