// SPDX-License-Identifier: MIT

#include "property_syntax.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/ui/style/color/color.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::ui::style::detail {

using tessera::detail::lower;
using tessera::detail::trim;

namespace {

constexpr std::array<std::string_view, 15> kDataTypes = {
    "length",       "number",         "percentage", "length-percentage",
    "color",        "image",          "url",        "integer",
    "angle",        "time",           "resolution", "transform-function",
    "custom-ident", "transform-list", "string"};

bool is_length_unit(const std::string& unit) {
    static constexpr std::array<std::string_view, 17> kUnits = {
        "px", "em", "rem", "vw", "vh", "vmin", "vmax", "cm", "mm",
        "q",  "in", "pt",  "pc", "ch", "ex",   "cqw",  "cqh"};
    return std::find(kUnits.begin(), kUnits.end(), unit) != kUnits.end();
}

// A numeric token: `number` is the leading number, `unit` the rest (lower-cased).
bool split_number(std::string_view text, double& number, std::string& unit) {
    const std::string owned(text);
    char* end = nullptr;
    number = std::strtod(owned.c_str(), &end);
    if (end == owned.c_str()) {
        return false;
    }
    unit = lower(std::string_view(end));
    return true;
}

// Whether `text` is one value of `type`. Types whose grammar is large (angle, time, resolution,
// transform functions, urls, images) accept any non-empty token: the registration validates intent,
// and the canonical form below still lower-cases a recognisable unit.
bool matches_type(std::string_view type, std::string_view text) {
    text = trim(text);
    if (text.empty()) {
        return false;
    }
    double number = 0.0;
    std::string unit;
    if (type == "number") {
        return split_number(text, number, unit) && unit.empty();
    }
    if (type == "integer") {
        return split_number(text, number, unit) && unit.empty() &&
               number == static_cast<double>(static_cast<long long>(number));
    }
    if (type == "percentage") {
        return split_number(text, number, unit) && unit == "%";
    }
    if (type == "length") {
        return split_number(text, number, unit) &&
               (is_length_unit(unit) || (unit.empty() && number == 0.0));
    }
    if (type == "length-percentage") {
        return matches_type("length", text) || matches_type("percentage", text);
    }
    if (type == "color") {
        return lower(text) == "currentcolor" || parse_color(text).ok;
    }
    if (type == "custom-ident") {
        return is_css_ident(text);
    }
    return true;
}

// Splits `value` on CSS whitespace: the `+` multiplier's item list.
std::vector<std::string_view> split_space(std::string_view value) {
    std::vector<std::string_view> items;
    std::size_t pos = 0;
    while (pos < value.size()) {
        while (pos < value.size() && tessera::detail::is_css_whitespace(value[pos])) {
            ++pos;
        }
        const std::size_t start = pos;
        while (pos < value.size() && !tessera::detail::is_css_whitespace(value[pos])) {
            ++pos;
        }
        if (pos > start) {
            items.push_back(value.substr(start, pos - start));
        }
    }
    return items;
}

bool matches_component(const SyntaxComponent& component, std::string_view value) {
    if (!component.is_type) {
        return trim(value) == component.name;
    }
    if (component.multiplier == 0) {
        return matches_type(component.name, value);
    }
    const std::vector<std::string_view> items =
        component.multiplier == '#' ? tessera::detail::split_commas(value) : split_space(value);
    return !items.empty() && std::all_of(items.begin(), items.end(), [&](std::string_view item) {
        return matches_type(component.name, item);
    });
}

// The shortest round-tripping decimal form: `10`, `0.5`, `1000`, never `10.0`.
std::string format_number(double value) {
    char buffer[64] = {};
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer, result.ptr);
}

std::string format_integer(double value) {
    char buffer[32] = {};
    const auto result =
        std::to_chars(buffer, buffer + sizeof(buffer), static_cast<long long>(value));
    if (result.ec != std::errc{}) {
        return format_number(value);
    }
    return std::string(buffer, result.ptr);
}

std::optional<std::string> canonicalize_type(std::string_view type, std::string_view text) {
    text = trim(text);
    if (text.empty()) {
        return std::nullopt;
    }
    double number = 0.0;
    std::string unit;
    const bool numeric = split_number(text, number, unit);
    if (type == "number") {
        if (!numeric || !unit.empty()) {
            return std::nullopt;
        }
        return format_number(number);
    }
    if (type == "integer") {
        if (!numeric || !unit.empty() ||
            number != static_cast<double>(static_cast<long long>(number))) {
            return std::nullopt;
        }
        return format_integer(number);
    }
    if (type == "percentage") {
        if (!numeric || unit != "%") {
            return std::nullopt;
        }
        return format_number(number) + "%";
    }
    if (type == "length") {
        if (!numeric) {
            return std::nullopt;
        }
        if (is_length_unit(unit)) {
            return format_number(number) + unit;
        }
        if (unit.empty() && number == 0.0) {
            return "0px";
        }
        return std::nullopt;
    }
    if (type == "length-percentage") {
        if (std::optional<std::string> length = canonicalize_type("length", text)) {
            return length;
        }
        return canonicalize_type("percentage", text);
    }
    if (type == "color") {
        if (lower(text) == "currentcolor") {
            return std::string("currentcolor");
        }
        const ColorParseResult parsed = parse_color(text);
        return parsed.ok ? std::optional<std::string>(format_color(parsed.color)) : std::nullopt;
    }
    if (type == "custom-ident") {
        return is_css_ident(text) ? std::optional<std::string>(std::string(text)) : std::nullopt;
    }
    if ((type == "angle" || type == "time" || type == "resolution") && numeric && !unit.empty()) {
        return format_number(number) + unit;
    }
    // image, url, transform-function, transform-list, string, and the lenient numeric types with
    // an unrecognised (but non-empty) token: the trimmed text is the canonical value.
    return std::string(text);
}

std::optional<std::string> canonicalize_component(const SyntaxComponent& component,
                                                  std::string_view value) {
    if (!component.is_type) {
        return std::string(component.name);
    }
    if (component.multiplier == 0) {
        return canonicalize_type(component.name, value);
    }
    const std::vector<std::string_view> items =
        component.multiplier == '#' ? tessera::detail::split_commas(value) : split_space(value);
    if (items.empty()) {
        return std::nullopt;
    }
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        std::optional<std::string> item = canonicalize_type(component.name, items[i]);
        if (!item) {
            return std::nullopt;
        }
        if (i != 0) {
            out.append(component.multiplier == '#' ? ", " : " ");
        }
        out.append(*item);
    }
    return out;
}

} // namespace

bool is_css_ident(std::string_view word) {
    if (word.empty() || (std::isalpha(static_cast<unsigned char>(word.front())) == 0 &&
                         word.front() != '_' && word.front() != '-')) {
        return false;
    }
    return std::all_of(word.begin(), word.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-';
    });
}

bool parse_property_syntax(std::string_view syntax, PropertySyntax& out) {
    out.components.clear();
    for (std::string_view part : tessera::detail::split_top_level(syntax, '|')) {
        part = trim(part);
        SyntaxComponent component;
        if (!part.empty() && (part.back() == '+' || part.back() == '#')) {
            component.multiplier = part.back();
            part.remove_suffix(1);
        }
        if (part.size() > 2 && part.front() == '<' && part.back() == '>') {
            component.name = lower(part.substr(1, part.size() - 2));
            component.is_type = true;
            if (std::find(kDataTypes.begin(), kDataTypes.end(), component.name) ==
                kDataTypes.end()) {
                return false;
            }
            // `transform-list` is itself the list form; it takes no multiplier.
            if (component.name == "transform-list" && component.multiplier != 0) {
                return false;
            }
        } else if (is_css_ident(part) && component.multiplier == 0) {
            component.name = std::string(part);
        } else {
            return false;
        }
        out.components.push_back(std::move(component));
    }
    return !out.components.empty();
}

bool property_value_matches(const PropertySyntax& syntax, std::string_view value) {
    return std::any_of(
        syntax.components.begin(), syntax.components.end(),
        [&](const SyntaxComponent& component) { return matches_component(component, value); });
}

std::optional<std::string> canonical_property_value(const PropertySyntax& syntax,
                                                    std::string_view value) {
    for (const SyntaxComponent& component : syntax.components) {
        if (matches_component(component, value)) {
            return canonicalize_component(component, value);
        }
    }
    return std::nullopt;
}

const SyntaxComponent* matching_syntax_component(const PropertySyntax& syntax,
                                                 std::string_view value) {
    for (const SyntaxComponent& component : syntax.components) {
        if (matches_component(component, value)) {
            return &component;
        }
    }
    return nullptr;
}

std::optional<std::string> canonical_component_value(const SyntaxComponent& component,
                                                     std::string_view value) {
    return canonicalize_component(component, value);
}

std::string format_syntax_number(double value) {
    return format_number(value);
}

} // namespace tessera::ui::style::detail
