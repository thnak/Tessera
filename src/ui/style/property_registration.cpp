// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/property_registration.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;
namespace {

constexpr std::array<std::string_view, 15> kDataTypes = {
    "length",       "number",         "percentage", "length-percentage",
    "color",        "image",          "url",        "integer",
    "angle",        "time",           "resolution", "transform-function",
    "custom-ident", "transform-list", "string"};

bool is_ident(std::string_view word) {
    if (word.empty() || (std::isalpha(static_cast<unsigned char>(word.front())) == 0 &&
                         word.front() != '_' && word.front() != '-')) {
        return false;
    }
    return std::all_of(word.begin(), word.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-';
    });
}

// A numeric token: `number` is the leading number, `unit` the rest.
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

bool is_length_unit(const std::string& unit) {
    static constexpr std::array<std::string_view, 17> kUnits = {
        "px", "em", "rem", "vw", "vh", "vmin", "vmax", "cm", "mm",
        "q",  "in", "pt",  "pc", "ch", "ex",   "cqw",  "cqh"};
    return std::find(kUnits.begin(), kUnits.end(), unit) != kUnits.end();
}

// Whether `text` is one value of `type`. Types whose grammar is large (angle, time, resolution,
// transform functions, urls, images) accept any non-empty token here: a registration is a
// declaration of intent and the typed computed value that would reject them is Later.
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
        return parse_color(text).ok;
    }
    if (type == "custom-ident") {
        return is_ident(text);
    }
    return true;
}

struct SyntaxComponent {
    std::string name; // data type name without `<>`, or a keyword
    bool is_type = false;
    char multiplier = 0; // '+' or '#', 0 for none
};

bool parse_syntax(std::string_view syntax, std::vector<SyntaxComponent>& out) {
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
        } else if (is_ident(part) && component.multiplier == 0) {
            component.name = std::string(part);
        } else {
            return false;
        }
        out.push_back(std::move(component));
    }
    return !out.empty();
}

bool matches_component(const SyntaxComponent& component, std::string_view value) {
    if (!component.is_type) {
        return trim(value) == component.name;
    }
    if (component.multiplier == 0) {
        return matches_type(component.name, value);
    }
    std::vector<std::string_view> items;
    if (component.multiplier == '#') {
        items = tessera::detail::split_commas(value);
    } else {
        std::size_t pos = 0;
        while (pos < value.size()) {
            while (pos < value.size() &&
                   std::isspace(static_cast<unsigned char>(value[pos])) != 0) {
                ++pos;
            }
            const std::size_t start = pos;
            while (pos < value.size() &&
                   std::isspace(static_cast<unsigned char>(value[pos])) == 0) {
                ++pos;
            }
            if (pos > start) {
                items.push_back(value.substr(start, pos - start));
            }
        }
    }
    return !items.empty() && std::all_of(items.begin(), items.end(), [&](std::string_view item) {
        return matches_type(component.name, item);
    });
}

bool unquote(std::string_view text, std::string& out) {
    text = trim(text);
    if (text.size() < 2 || (text.front() != '"' && text.front() != '\'') ||
        text.back() != text.front()) {
        return false;
    }
    out = std::string(trim(text.substr(1, text.size() - 2)));
    return true;
}

} // namespace

PropertyRegistrationResult parse_property_registration(const AtRule& at_rule) {
    PropertyRegistrationResult result;
    const auto fail = [&](std::string message) {
        result.ok = false;
        result.error = std::move(message);
        return result;
    };
    PropertyRegistration& registration = result.registration;
    registration.offset = at_rule.offset;

    const std::string_view name = trim(at_rule.prelude);
    if (name.size() < 3 || name.substr(0, 2) != "--" || !is_ident(name)) {
        return fail("@property needs one custom property name (--name)");
    }
    registration.name = std::string(name);
    if (!at_rule.has_block) {
        return fail("@property needs a block with syntax, inherits and initial-value");
    }

    // The block is a declaration list; the rule parser reads it through a dummy selector.
    const StyleSheet nested = parse_stylesheet("x{" + at_rule.block + "}");
    bool have_syntax = false;
    bool have_inherits = false;
    for (const Rule& rule : nested.rules) {
        for (const Declaration& declaration : rule.declarations) {
            const std::string descriptor = lower(declaration.property);
            if (descriptor == "syntax") {
                if (!unquote(declaration.value, registration.syntax)) {
                    return fail("@property syntax must be a quoted string");
                }
                have_syntax = true;
            } else if (descriptor == "inherits") {
                const std::string value = lower(trim(declaration.value));
                if (value != "true" && value != "false") {
                    return fail("@property inherits must be true or false");
                }
                registration.inherits = value == "true";
                have_inherits = true;
            } else if (descriptor == "initial-value") {
                registration.initial_value = std::string(trim(declaration.value));
                registration.has_initial_value = true;
            }
        }
    }
    if (!have_syntax) {
        return fail("@property is missing the syntax descriptor");
    }
    if (!have_inherits) {
        return fail("@property is missing the inherits descriptor");
    }

    registration.universal = registration.syntax == "*";
    if (registration.universal) {
        // `initial-value` is optional for the universal syntax; with none the registered property
        // starts as the guaranteed-invalid value, exactly as an unregistered one does.
        result.ok = true;
        return result;
    }
    std::vector<SyntaxComponent> components;
    if (!parse_syntax(registration.syntax, components)) {
        return fail("@property syntax `" + registration.syntax + "` is not a valid syntax string");
    }
    if (!registration.has_initial_value) {
        return fail("@property with a typed syntax needs an initial-value");
    }
    const bool matched =
        std::any_of(components.begin(), components.end(), [&](const SyntaxComponent& component) {
            return matches_component(component, registration.initial_value);
        });
    if (!matched) {
        return fail("@property initial-value `" + registration.initial_value +
                    "` does not match syntax `" + registration.syntax + "`");
    }
    result.ok = true;
    return result;
}

} // namespace tessera::ui::style
