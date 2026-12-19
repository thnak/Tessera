// SPDX-License-Identifier: MIT

// The box, pair and flex shorthand expanders of PropertyRegistry, and the component splitter they
// share. Split out of property_registry.cpp to keep that file under the 500 line hard limit.

#include "property_registry_declaration.hpp"
#include "property_registry_shorthand.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"

#include <cctype>
#include <charconv>
#include <string>
#include <system_error>
#include <utility>

namespace tessera::ui::style {
namespace registry_detail {

std::vector<std::string_view> split_components(std::string_view value) {
    std::vector<std::string_view> components;
    std::size_t start = std::string_view::npos;
    int depth = 0;
    char quote = 0;

    for (std::size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (quote != 0) {
            if (c == '\\' && i + 1 < value.size()) {
                ++i;
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '(' || c == '[') {
            ++depth;
        } else if (c == ')' || c == ']') {
            --depth;
        } else if (std::isspace(static_cast<unsigned char>(c)) != 0 && depth == 0) {
            if (start != std::string_view::npos) {
                components.push_back(value.substr(start, i - start));
                start = std::string_view::npos;
            }
            continue;
        }
        if (start == std::string_view::npos && std::isspace(static_cast<unsigned char>(c)) == 0) {
            start = i;
        }
    }
    if (start != std::string_view::npos) {
        components.push_back(value.substr(start));
    }
    return components;
}

StyleDiagnostic invalid_shorthand(const Declaration& declaration, std::string_view property,
                                  std::string message) {
    return StyleDiagnostic{StyleDiagnosticKind::InvalidShorthand, declaration.offset,
                           std::string(property), std::move(message)};
}

} // namespace registry_detail

namespace {

bool parse_number(std::string_view text, double& value) {
    tessera::ui::style::count_parse(tessera::ui::style::ParseKind::Number);
    if (!text.empty() && text.front() == '+') {
        text.remove_prefix(1);
    }
    if (text.empty()) {
        return false;
    }
    const char* first = text.data();
    const char* last = text.data() + text.size();
    const auto result = std::from_chars(first, last, value);
    return result.ec == std::errc{} && result.ptr == last;
}

using registry_detail::invalid_shorthand;
using registry_detail::make_declaration;
using registry_detail::split_components;

} // namespace

PropertyExpansionResult PropertyRegistry::expand_box(const Declaration& declaration,
                                                     const ShorthandInfo& shorthand,
                                                     std::string_view property) const {
    PropertyExpansionResult result;
    const auto components = split_components(declaration.value);
    if (components.empty() || components.size() > 4) {
        result.diagnostics.push_back(
            invalid_shorthand(declaration, property, "expected one to four values"));
        return result;
    }

    const std::string_view top = components[0];
    const std::string_view right = components.size() > 1 ? components[1] : top;
    const std::string_view bottom = components.size() > 2 ? components[2] : top;
    const std::string_view left = components.size() > 3 ? components[3] : right;
    const std::string_view values[] = {top, right, bottom, left};

    for (std::size_t i = 0; i < shorthand.longhands.size(); ++i) {
        result.declarations.push_back(
            make_declaration(declaration, shorthand.longhands[i], std::string(values[i])));
    }
    return result;
}

PropertyExpansionResult PropertyRegistry::expand_pair(const Declaration& declaration,
                                                      const ShorthandInfo& shorthand,
                                                      std::string_view property) const {
    PropertyExpansionResult result;
    const auto components = split_components(declaration.value);
    if (components.empty() || components.size() > 2) {
        result.diagnostics.push_back(
            invalid_shorthand(declaration, property, "expected one or two values"));
        return result;
    }

    const std::string_view first = components[0];
    const std::string_view second = components.size() > 1 ? components[1] : first;
    result.declarations.push_back(
        make_declaration(declaration, shorthand.longhands[0], std::string(first)));
    result.declarations.push_back(
        make_declaration(declaration, shorthand.longhands[1], std::string(second)));
    return result;
}

PropertyExpansionResult PropertyRegistry::expand_flex(const Declaration& declaration) const {
    PropertyExpansionResult result;
    const auto components = split_components(declaration.value);
    if (components.empty() || components.size() > 3) {
        result.diagnostics.push_back(
            invalid_shorthand(declaration, "flex", "expected one to three values"));
        return result;
    }

    std::string grow = "1";
    std::string shrink = "1";
    std::string basis = "0%";

    if (components.size() == 1) {
        double number = 0.0;
        if (components[0] == "none") {
            grow = "0";
            shrink = "0";
            basis = "auto";
        } else if (components[0] == "auto") {
            grow = "1";
            shrink = "1";
            basis = "auto";
        } else if (parse_number(components[0], number)) {
            grow = std::string(components[0]);
            basis = "0%";
        } else {
            grow = "1";
            shrink = "1";
            basis = std::string(components[0]);
        }
    } else if (components.size() == 2) {
        grow = std::string(components[0]);
        double number = 0.0;
        if (parse_number(components[1], number)) {
            shrink = std::string(components[1]);
            basis = "0%";
        } else {
            shrink = "1";
            basis = std::string(components[1]);
        }
    } else {
        grow = std::string(components[0]);
        shrink = std::string(components[1]);
        basis = std::string(components[2]);
    }

    result.declarations.push_back(make_declaration(declaration, "flex-grow", std::move(grow)));
    result.declarations.push_back(make_declaration(declaration, "flex-shrink", std::move(shrink)));
    result.declarations.push_back(make_declaration(declaration, "flex-basis", std::move(basis)));
    return result;
}

} // namespace tessera::ui::style
