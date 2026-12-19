// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/values/svg_paint_values.hpp"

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
           property == "stroke-linecap";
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

std::optional<float> parse_stroke_width(std::string_view text) {
    std::string token = lower(trim(text));
    if (token.empty()) {
        return std::nullopt;
    }
    if (token.front() == '+') {
        token.erase(token.begin());
    }
    if (token.empty()) {
        return std::nullopt;
    }
    double parsed = 0.0;
    const char* const first = token.data();
    const auto result = std::from_chars(first, first + token.size(), parsed);
    if (result.ec != std::errc{} || !std::isfinite(parsed)) {
        return std::nullopt;
    }
    const std::size_t used = static_cast<std::size_t>(result.ptr - first);
    const std::string_view suffix(token.data() + used, token.size() - used);
    if (!suffix.empty() && suffix != "px") {
        return std::nullopt;
    }
    const float value = static_cast<float>(parsed);
    if (!std::isfinite(value) || value < 0.0f) {
        return std::nullopt;
    }
    return value;
}

std::optional<SvgStrokeLineCap> parse_stroke_linecap(std::string_view text) {
    const std::string token = lower(trim(text));
    if (token == "butt") {
        return SvgStrokeLineCap::butt;
    }
    if (token == "round") {
        return SvgStrokeLineCap::round;
    }
    if (token == "square") {
        return SvgStrokeLineCap::square;
    }
    return std::nullopt;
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
    return false;
}

const char* svg_paint_value_message(std::string_view property) noexcept {
    if (property == "fill" || property == "stroke") {
        return "expected a colour, none or currentColor";
    }
    if (property == "stroke-width") {
        return "expected a non-negative px length or bare number";
    }
    return "stroke-linecap takes butt, round or square";
}

} // namespace tessera::ui::style
