// SPDX-License-Identifier: MIT

// The interpolation space CSS Color 4 section 12 selects between two authored colour texts, and the
// blend itself, as Chromium does it: two legacy colours (hex, a named colour, `rgb()`, `hsl()`,
// `hwb()`, `transparent`) blend in sRGB, and any pair with a modern colour blends in `oklab`, even
// when both are written in the same space (`oklch()` to `oklch()`). The blend primitive is shared
// with `color-mix()` (color_space_convert.cpp).

#include "color_space_convert.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color/color.hpp"

#include <cstddef>
#include <optional>

namespace tessera::ui::style {
namespace {

using tessera::detail::ascii_lower;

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

} // namespace

bool is_modern_color_syntax(std::string_view text) {
    const std::string_view value = tessera::detail::trim(text);
    const std::size_t open = value.find('(');
    if (open == std::string_view::npos) {
        return false; // a named colour, `#hex` or `transparent`
    }
    std::string_view name = value.substr(0, open);
    while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) {
        name.remove_suffix(1);
    }
    return !(name_equals(name, "rgb") || name_equals(name, "rgba") || name_equals(name, "hsl") ||
             name_equals(name, "hsla") || name_equals(name, "hwb"));
}

std::optional<ColorInterpolationSpace> color_interpolation_space(std::string_view from,
                                                                 std::string_view to) {
    const auto unresolved = [](std::string_view text) {
        const std::string_view value = tessera::detail::trim(text);
        return value.empty() || name_equals(value, "currentcolor");
    };
    if (unresolved(from) || unresolved(to)) {
        return std::nullopt;
    }
    return is_modern_color_syntax(from) || is_modern_color_syntax(to)
               ? ColorInterpolationSpace::Oklab
               : ColorInterpolationSpace::Srgb;
}

ColorRgba interpolate_color_in_space(const ColorRgba& from, const ColorRgba& to, float t,
                                     ColorInterpolationSpace space) {
    const detail::MixSpace mix{space == ColorInterpolationSpace::Oklab ? "oklab" : "srgb", false};
    return detail::mix_in_space(from, to, static_cast<double>(t), mix);
}

} // namespace tessera::ui::style
