// SPDX-License-Identifier: MIT

// The interpolation space CSS Color 4 section 12 selects between two authored colour texts, and the
// blend itself. `color-mix()` (color_functions.cpp) takes an explicit `in <space>`; animation
// sampling has no such keyword, so it derives the space from the colors the keyframes were written
// in: two legacy colours blend in sRGB, two colours in the same modern space blend in that space
// (including a `color-mix()` result's own interpolation space), and any other pair blends in
// `oklab`. The blend primitive is shared with `color-mix()`
// (color_space_convert.cpp), so both paths produce identical values for the same space.

#include "color_space_convert.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color/color.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace tessera::ui::style {
namespace {

using tessera::detail::ascii_lower;

// The authored syntax of one endpoint, as far as the interpolation space cares.
enum class AuthoredSpace : std::uint8_t {
    NotAColor,
    Legacy, // hex, a named colour, rgb()/hsl()/hwb()/transparent: interpolate in sRGB
    SrgbLinear,
    Lab,
    Lch,
    Oklab,
    Oklch,
    Hwb,         // only from a `color-mix(in hwb, ...)` result; `hwb()` itself is legacy
    OtherModern, // a modern space the engine cannot blend in (display-p3, xyz, a colour function)
};

bool name_equals(std::string_view name, std::string_view expected) {
    if (name.size() != expected.size()) {
        return false;
    }
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (ascii_lower(name[i]) != expected[i]) {
            return false;
        }
    }
    return true;
}

// The function name before the first '(' with trailing spaces removed, or an empty view when the
// text is not a function (a named colour, `#hex`, `transparent`). No allocation: this runs once
// per sampled colour on the animation hot path.
std::string_view leading_function(std::string_view value) {
    const std::size_t open = value.find('(');
    if (open == std::string_view::npos) {
        return {};
    }
    std::string_view name = value.substr(0, open);
    while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) {
        name.remove_suffix(1);
    }
    return name;
}

// The first token after '(' (the space name of `color(<space> ...)`), up to whitespace, a comma or
// the closing parenthesis.
std::string_view color_function_space(std::string_view value) {
    const std::size_t open = value.find('(');
    if (open == std::string_view::npos) {
        return {};
    }
    std::string_view rest = value.substr(open + 1);
    while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) {
        rest.remove_prefix(1);
    }
    std::size_t end = 0;
    while (end < rest.size() && rest[end] != ' ' && rest[end] != '\t' && rest[end] != ',' &&
           rest[end] != ')') {
        ++end;
    }
    return rest.substr(0, end);
}

// The `<space>` of `color-mix(in <space>, ...)`, the space the function's result is in. Empty when
// the head is not the required `in <space>`.
std::string_view color_mix_space(std::string_view value) {
    const std::size_t open = value.find('(');
    if (open == std::string_view::npos) {
        return {};
    }
    std::string_view rest = value.substr(open + 1);
    while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) {
        rest.remove_prefix(1);
    }
    if (rest.size() < 3 || !name_equals(rest.substr(0, 2), "in") ||
        (rest[2] != ' ' && rest[2] != '\t')) {
        return {};
    }
    rest.remove_prefix(3);
    while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) {
        rest.remove_prefix(1);
    }
    std::size_t end = 0;
    while (end < rest.size() && rest[end] != ' ' && rest[end] != '\t' && rest[end] != ',' &&
           rest[end] != ')') {
        ++end;
    }
    return rest.substr(0, end);
}

// The space a `color()`/`color-mix()` name denotes, when the engine can blend in it.
std::optional<AuthoredSpace> named_space(std::string_view space) {
    if (name_equals(space, "srgb")) {
        return AuthoredSpace::Legacy; // the same result as legacy sRGB
    }
    if (name_equals(space, "srgb-linear")) {
        return AuthoredSpace::SrgbLinear;
    }
    if (name_equals(space, "lab")) {
        return AuthoredSpace::Lab;
    }
    if (name_equals(space, "lch")) {
        return AuthoredSpace::Lch;
    }
    if (name_equals(space, "oklab")) {
        return AuthoredSpace::Oklab;
    }
    if (name_equals(space, "oklch")) {
        return AuthoredSpace::Oklch;
    }
    if (name_equals(space, "hwb")) {
        return AuthoredSpace::Hwb;
    }
    return std::nullopt;
}

AuthoredSpace authored_space(std::string_view text) {
    const std::string_view value = tessera::detail::trim(text);
    if (value.empty()) {
        return AuthoredSpace::NotAColor;
    }
    const std::string_view name = leading_function(value);
    if (name.empty()) {
        // A named colour or hex is legacy; `currentcolor` has no value here to interpolate.
        return name_equals(value, "currentcolor") ? AuthoredSpace::NotAColor
                                                  : AuthoredSpace::Legacy;
    }
    if (name_equals(name, "lab")) {
        return AuthoredSpace::Lab;
    }
    if (name_equals(name, "lch")) {
        return AuthoredSpace::Lch;
    }
    if (name_equals(name, "oklab")) {
        return AuthoredSpace::Oklab;
    }
    if (name_equals(name, "oklch")) {
        return AuthoredSpace::Oklch;
    }
    if (name_equals(name, "color")) {
        if (const auto space = named_space(color_function_space(value))) {
            return *space;
        }
        return AuthoredSpace::OtherModern;
    }
    if (name_equals(name, "color-mix")) {
        // A `color-mix()` result is in its interpolation space, so two mixes in the same space
        // interpolate there rather than in the `oklab` fallback.
        if (const auto space = named_space(color_mix_space(value))) {
            return *space;
        }
        return AuthoredSpace::OtherModern;
    }
    // rgb()/rgba()/hsl()/hsla()/hwb() are the legacy syntaxes; `light-dark()` and an unknown
    // function resolved to some modern colour the engine cannot name cheaply.
    if (name_equals(name, "rgb") || name_equals(name, "rgba") || name_equals(name, "hsl") ||
        name_equals(name, "hsla") || name_equals(name, "hwb")) {
        return AuthoredSpace::Legacy;
    }
    return AuthoredSpace::OtherModern;
}

detail::MixSpace mix_space(ColorInterpolationSpace space) {
    switch (space) {
    case ColorInterpolationSpace::Srgb:
        return {"srgb", false};
    case ColorInterpolationSpace::SrgbLinear:
        return {"srgb-linear", false};
    case ColorInterpolationSpace::Lab:
        return {"lab", false};
    case ColorInterpolationSpace::Lch:
        return {"lch", true};
    case ColorInterpolationSpace::Oklab:
        return {"oklab", false};
    case ColorInterpolationSpace::Oklch:
        return {"oklch", true};
    case ColorInterpolationSpace::Hwb:
        return {"hwb", true};
    }
    return {"srgb", false};
}

} // namespace

std::optional<ColorInterpolationSpace> color_interpolation_space(std::string_view from,
                                                                 std::string_view to) {
    const AuthoredSpace first = authored_space(from);
    const AuthoredSpace second = authored_space(to);
    if (first == AuthoredSpace::NotAColor || second == AuthoredSpace::NotAColor) {
        return std::nullopt;
    }
    if (first == AuthoredSpace::Legacy && second == AuthoredSpace::Legacy) {
        return ColorInterpolationSpace::Srgb;
    }
    if (first == second) {
        switch (first) {
        case AuthoredSpace::SrgbLinear:
            return ColorInterpolationSpace::SrgbLinear;
        case AuthoredSpace::Lab:
            return ColorInterpolationSpace::Lab;
        case AuthoredSpace::Lch:
            return ColorInterpolationSpace::Lch;
        case AuthoredSpace::Oklab:
            return ColorInterpolationSpace::Oklab;
        case AuthoredSpace::Oklch:
            return ColorInterpolationSpace::Oklch;
        case AuthoredSpace::Hwb:
            return ColorInterpolationSpace::Hwb;
        case AuthoredSpace::OtherModern:
            // The same space twice, but not one the engine blends in: CSS Color 4 would use that
            // space, so `oklab` is the closest well-defined answer rather than sRGB.
            return ColorInterpolationSpace::Oklab;
        case AuthoredSpace::Legacy:
        case AuthoredSpace::NotAColor:
            break;
        }
    }
    // Different spaces (a legacy colour and a modern one, or two different modern spaces).
    return ColorInterpolationSpace::Oklab;
}

ColorRgba interpolate_color_in_space(const ColorRgba& from, const ColorRgba& to, float t,
                                     ColorInterpolationSpace space) {
    return detail::mix_in_space(from, to, static_cast<double>(t), mix_space(space));
}

} // namespace tessera::ui::style
