// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/values/outline_values.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <string>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

// `<number>px` or a bare zero; nothing else (a bare non-zero number is not a CSS length).
std::optional<float> px_length(std::string_view text) {
    const std::string token = lower(trim(text));
    if (token.empty()) {
        return std::nullopt;
    }
    char* end = nullptr;
    const float number = std::strtof(token.c_str(), &end);
    if (end == token.c_str() || !std::isfinite(number)) {
        return std::nullopt;
    }
    const std::string_view unit(end);
    if (unit == "px" || (unit.empty() && number == 0.0f)) {
        return number;
    }
    return std::nullopt;
}

} // namespace

std::optional<float> parse_outline_width(std::string_view text) {
    const std::string token = lower(trim(text));
    if (token == "thin") {
        return 1.0f;
    }
    if (token == "medium") {
        return 3.0f;
    }
    if (token == "thick") {
        return 5.0f;
    }
    const std::optional<float> length = px_length(token);
    if (!length.has_value() || *length < 0.0f) {
        return std::nullopt;
    }
    return length;
}

std::optional<float> parse_outline_offset(std::string_view text) {
    return px_length(text);
}

bool is_outline_style_keyword(std::string_view text) {
    static constexpr std::array<std::string_view, 9> kStyles = {
        "none", "auto", "dotted", "dashed", "solid", "double", "groove", "ridge", "inset"};
    const std::string token = lower(trim(text));
    return token == "outset" || std::find(kStyles.begin(), kStyles.end(), token) != kStyles.end();
}

bool outline_style_paints(std::string_view text) {
    return is_outline_style_keyword(text) && lower(trim(text)) != "none";
}

bool is_outline_color(std::string_view text) {
    const std::string_view token = trim(text);
    return lower(token) == "currentcolor" || parse_color(token).ok;
}

} // namespace tessera::ui::style
