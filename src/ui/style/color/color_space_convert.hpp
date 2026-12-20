// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/color_value.hpp"

#include <array>
#include <optional>
#include <string_view>

// Converting an sRGB colour *into* a named colour space (CSS Color 5 section 2, relative colour
// syntax, and section 4, `color-mix()` interpolation spaces). The reverse direction — a value in
// a space to sRGB — lives in `color_spaces.cpp` next to its grammar; this header is the forward
// half, split out so neither file crosses the size limit. Internal to the style library.
//
// Every conversion starts from the engine's one sRGB `ColorRgba`, so a colour that was gamut
// mapped on the way in is converted from its mapped value: `oklch(from color(display-p3 1 0 0)
// l c h)` takes the sRGB red the P3 colour mapped to. Offsetting that would need a wide-gamut
// colour representation, which the engine does not have (stylesheet-v1 section 8.2).
namespace tessera::ui::style::detail {

// A colour resolved to the three channel values of the function that names it, in that function's
// own units: `lab` is (L 0..100, a, b), `oklch` is (L 0..1, C, H degrees), `color(display-p3 ...)`
// is the three display-referred channels. `alpha` rides along because `alpha` (and
// `calc(alpha ...)`/`alpha * ...`) is a channel keyword of every relative syntax.
struct SpaceChannels {
    std::array<double, 3> value{};
    double alpha = 1.0;
};

// The channels of `color` in `space`, which is one of the `color()` predefined names, the
// `lab()`/`lch()`/`oklab()`/`oklch()`/`hwb()` function names, or `srgb`/`srgb-linear` (for
// `color-mix(in srgb ...)` the channels are the encoded ones). Nullopt for an unknown space.
// A hue channel of an achromatic colour is 0, which CSS treats as <powerless>: `h`/`H` of a grey
// is 0, and a polar `color-mix` keeps the other operand's hue when one side is powerless.
[[nodiscard]] std::optional<SpaceChannels> srgb_to_space_channels(const ColorRgba& color,
                                                                  std::string_view space);

// One of the interpolation spaces the engine blends in (CSS Color 5 section 4.1): a rectangular
// space (`srgb`, `srgb-linear`, `oklab`, `lab`) interpolates its channels directly, a polar one
// (`oklch`, `lch`, `hwb`) interpolates the hue along the shorter arc. `name` is one of those
// seven lower-case names.
struct MixSpace {
    std::string_view name;
    bool polar = false;
};

// The space named by `color-mix(in <space>, ...)`. Nullopt for a space the engine cannot blend in
// (`hsl`, an `xyz`/`display-p3` predefined space), so a stylesheet that asks for one gets a
// diagnostic instead of a silently sRGB result.
[[nodiscard]] std::optional<MixSpace> parse_mix_space(std::string_view text);

// Premultiplied interpolation of two sRGB colours in `space`, then back to sRGB. `t` is the
// weight of `second` in 0..1. Premultiplying is what makes a mix with `transparent` keep the
// visible colour instead of darkening toward black, the same rule `interpolate_color` follows.
[[nodiscard]] ColorRgba mix_in_space(const ColorRgba& first, const ColorRgba& second, double t,
                                     MixSpace space);

} // namespace tessera::ui::style::detail
