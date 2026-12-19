// SPDX-License-Identifier: MIT

#include "property_outline.hpp"
#include "tessera/foundation/value/outline_values.hpp"
#include "tessera/ui/style/values/outline_parse.hpp"

#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui::style {
namespace {

// Whitespace split outside parentheses, so `rgb(0 0 0 / 50%)` stays one component.
std::vector<std::string_view> components_of(std::string_view text) {
    std::vector<std::string_view> parts;
    int depth = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const bool end = i == text.size();
        if (!end && text[i] == '(') {
            ++depth;
        } else if (!end && text[i] == ')') {
            --depth;
        }
        if (end || (depth == 0 && std::isspace(static_cast<unsigned char>(text[i])) != 0)) {
            if (i > start) {
                parts.push_back(text.substr(start, i - start));
            }
            start = i + 1;
        }
    }
    return parts;
}

} // namespace

PropertyExpansionResult expand_outline_shorthand(const Declaration& declaration) {
    PropertyExpansionResult result;
    const auto reject = [&](std::string message) {
        result.declarations.clear();
        result.diagnostics.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue,
                                                     declaration.offset, "outline",
                                                     std::move(message)});
        return result;
    };
    const std::vector<std::string_view> parts = components_of(declaration.value);
    if (parts.empty()) {
        return reject("outline needs a width, a style, a colour or none");
    }
    std::string width = "medium";
    std::string line = "none";
    std::string color = "currentColor";
    bool have_width = false;
    bool have_line = false;
    bool have_color = false;
    for (const std::string_view part : parts) {
        bool* seen = nullptr;
        std::string* slot = nullptr;
        if (is_outline_style_keyword(part)) {
            seen = &have_line;
            slot = &line;
        } else if (parse_outline_width(part).has_value()) {
            seen = &have_width;
            slot = &width;
        } else if (is_outline_color(part)) {
            seen = &have_color;
            slot = &color;
        } else {
            return reject("unsupported outline component `" + std::string(part) + "`");
        }
        if (*seen) {
            return reject("outline has more than one of the same component");
        }
        *seen = true;
        *slot = std::string(part);
    }
    const auto emit = [&](const char* property, std::string value) {
        result.declarations.push_back(
            Declaration{property, std::move(value), declaration.important, declaration.offset});
    };
    emit("outline-width", std::move(width));
    emit("outline-style", std::move(line));
    emit("outline-color", std::move(color));
    return result;
}

} // namespace tessera::ui::style
