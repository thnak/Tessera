// SPDX-License-Identifier: MIT

#pragma once

#include "var_scan.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style::detail {

// A property holding exactly one `var(--name)` reference with no fallback: the only form whose
// resolved value can be taken from a typed theme token without reparsing (ADR-085 slice 6).
inline std::optional<std::string> single_var_reference(std::string_view value) {
    const std::string trimmed = trim(value);
    if (trimmed.empty() || !is_var_function(trimmed, 0)) {
        return std::nullopt;
    }
    const std::size_t close = match_paren(trimmed, 3);
    if (close == std::string_view::npos || close + 1 != trimmed.size()) {
        return std::nullopt;
    }
    const std::string_view inner = std::string_view(trimmed).substr(4, close - 4);
    if (find_comma(inner) != std::string_view::npos) {
        return std::nullopt;
    }
    const std::string name = trim(inner);
    if (!is_custom_property_name(name)) {
        return std::nullopt;
    }
    return name;
}

// The same classification the typed parser uses (`parse_typed_value` converts colours only on a
// colour property): a colour token feeding a non-colour property stays raw rather than mis-typed.
inline bool is_color_property_name(std::string_view property) {
    return property == "color" || property == "fill" || property == "stroke" ||
           (property.size() > 6 && property.substr(property.size() - 6) == "-color");
}

} // namespace tessera::ui::style::detail
