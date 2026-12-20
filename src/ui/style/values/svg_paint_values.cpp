// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/path_data_parse.hpp"
#include "tessera/foundation/value/svg_paint_values.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/values/svg_paint_parse.hpp"

#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <system_error>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

bool is_css_wide(std::string_view value) {
    return value == "inherit" || value == "initial" || value == "unset" || value == "revert" ||
           value == "revert-layer";
}

bool is_svg_paint_keyword(std::string_view lowered) {
    return lowered == "none" || lowered == "currentcolor";
}

// A `from currentColor` relative colour, `color-mix()` or `light-dark()` only resolves at
// computed-value time; accept the shape here like `text-decoration-color`.
bool holds_deferred_color(std::string_view lowered) {
    return lowered.find("(from currentcolor") != std::string_view::npos ||
           lowered.find("color-mix(") != std::string_view::npos ||
           lowered.find("light-dark(") != std::string_view::npos;
}

} // namespace

bool is_svg_paint_property(std::string_view property) noexcept {
    return property == "fill" || property == "stroke" || property == "stroke-width" ||
           property == "stroke-linecap" || property == "stroke-dasharray" ||
           property == "stroke-dashoffset" || property == "d";
}

bool is_svg_paint_color(std::string_view text) {
    const std::string token = lower(trim(text));
    if (token.empty()) {
        return false;
    }
    if (is_css_wide(token) || is_svg_paint_keyword(token) || holds_deferred_color(token)) {
        return true;
    }
    return parse_color(text).ok;
}

bool svg_paint_value_valid(std::string_view property, std::string_view value) {
    const std::string lowered = lower(trim(value));
    if (lowered.empty()) {
        return false;
    }
    if (is_css_wide(lowered)) {
        return true;
    }
    if (property == "fill" || property == "stroke") {
        return is_svg_paint_color(value);
    }
    if (property == "stroke-width") {
        return parse_stroke_width(value).has_value();
    }
    if (property == "stroke-linecap") {
        return parse_stroke_linecap(value).has_value();
    }
    if (property == "stroke-dashoffset") {
        return stroke_dashoffset_from_text(value).has_value();
    }
    if (property == "stroke-dasharray") {
        return stroke_dasharray_from_text(value).has_value();
    }
    if (property == "d") {
        return lowered == "none" || path_data_from_text(value).ok();
    }
    return false;
}

const char* svg_paint_value_message(std::string_view property) noexcept {
    if (property == "fill" || property == "stroke") {
        return "expected a colour, none or currentColor";
    }
    if (property == "stroke-width") {
        return "expected a non-negative px length or bare number";
    }
    if (property == "stroke-dashoffset") {
        return "expected a px length or bare number";
    }
    if (property == "stroke-dasharray") {
        return "expected none or up to 16 non-negative px lengths or bare numbers";
    }
    if (property == "d") {
        return "expected none or SVG path data using M/L/H/V/C/S/Q/T/Z (absolute or relative); "
               "arcs and malformed data are not interpolable";
    }
    return "stroke-linecap takes butt, round or square";
}

} // namespace tessera::ui::style
