// SPDX-License-Identifier: MIT

#pragma once

#include "color_space_convert.hpp"
#include "tessera/foundation/value/color_value.hpp"

#include <array>
#include <optional>
#include <string_view>
#include <vector>

// The shared half of `color_spaces.cpp`: the space -> sRGB conversions and the small component
// readers both the absolute grammar and the CSS Color 5 relative-syntax evaluator
// (`color_relative.cpp`) use, so a substituted relative channel runs through exactly the
// conversions an absolute value does. Internal to the style library.
namespace tessera::ui::style::detail {

using SpaceVec3 = std::array<double, 3>;

// A parsed `<number> | <percentage> | none` component: its value, whether it carried ` %`, and
// whether it was the missing value `none` (which reads as 0 scaled, 1 as an alpha).
struct SpaceComponent {
    double value = 0.0;
    bool percent = false;
    bool none = false;
};

[[nodiscard]] std::optional<SpaceComponent> read_space_component(std::string_view token);

// The whitespace-separated words of `text`; nullopt when a comma shows up (these grammars have
// none). Shared by the absolute grammar and the relative channel evaluator.
[[nodiscard]] std::optional<std::vector<std::string_view>> space_words(std::string_view text);

// `<number> | <percentage>` where 100% is `full`; `none` reads as 0 (a missing component).
[[nodiscard]] std::optional<double> scaled_component(std::string_view token, double full);

// A hue with an optional angle unit (or `none`, which is 0), normalised to 0..360 degrees.
[[nodiscard]] std::optional<double> hue_component(std::string_view token);

// The alpha slot of the absolute grammar: a number/percentage clamped to 0..1, with `none`
// reading as 1 (a colour with no alpha channel is opaque).
[[nodiscard]] std::optional<float> alpha_component(std::string_view token);

// `hwb()` from its channels: whiteness/blackness as fractions in 0..1.
[[nodiscard]] ColorRgba hwb_channels_to_rgb(double hue, double white, double black, float alpha);

// `lab()`/`lch()`/`oklab()`/`oklch()` from three already-scaled tokens (an evaluated relative
// channel list is three plain tokens by the time it reaches here).
[[nodiscard]] std::optional<ColorRgba> lab_family_channels(std::string_view name,
                                                           const std::string_view* channels,
                                                           std::size_t count, float alpha);

// The `color(<space> ...)` conversion of three plain channel values.
[[nodiscard]] std::optional<ColorRgba>
predefined_channels_to_rgb(std::string_view space, const SpaceVec3& value, float alpha);

} // namespace tessera::ui::style::detail
