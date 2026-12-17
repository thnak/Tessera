// SPDX-License-Identifier: MIT

#include "property_font.hpp"
#include "deferred_shorthand.hpp"
#include "substitution.hpp"
#include "tessera/detail/text_util.hpp"

#include <array>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;

// One whitespace-separated component, with a top-level `/` as a component of its own so both
// `14px/1.5` and `14px / 1.5` split the same way. `begin` indexes the declaration text, so the
// family list can be taken verbatim (quotes and commas intact).
struct Part {
    std::size_t begin = 0;
    std::size_t end = 0;
};

std::vector<Part> split_parts(std::string_view text) {
    std::vector<Part> parts;
    int depth = 0;
    char quote = 0;
    std::size_t start = std::string_view::npos;
    const auto close = [&](std::size_t at) {
        if (start != std::string_view::npos) {
            parts.push_back(Part{start, at});
            start = std::string_view::npos;
        }
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote != 0) {
            if (c == '\\' && i + 1 < text.size()) {
                ++i;
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            if (start == std::string_view::npos) {
                start = i;
            }
        } else if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
        } else if (depth == 0 && std::isspace(static_cast<unsigned char>(c)) != 0) {
            close(i);
            continue;
        } else if (depth == 0 && c == '/') {
            close(i);
            parts.push_back(Part{i, i + 1});
            continue;
        }
        if (start == std::string_view::npos) {
            start = i;
        }
    }
    close(text.size());
    return parts;
}

const std::vector<std::string> kLonghandVector = {"font-style", "font-weight", "font-size",
                                                 "line-height", "font-family"};

bool is_one_of(std::string_view token, std::initializer_list<std::string_view> words) {
    for (const std::string_view word : words) {
        if (token == word) {
            return true;
        }
    }
    return false;
}

bool is_system_font(std::string_view token) {
    return is_one_of(token, {"caption", "icon", "menu", "message-box", "small-caption",
                             "status-bar"});
}

bool is_stretch_keyword(std::string_view token) {
    return is_one_of(token, {"ultra-condensed", "extra-condensed", "condensed", "semi-condensed",
                             "semi-expanded", "expanded", "extra-expanded", "ultra-expanded"});
}

bool is_css_wide(std::string_view token) {
    return is_one_of(token, {"inherit", "initial", "unset", "revert", "revert-layer"});
}

bool is_unitless_number(std::string_view token) {
    if (token.empty()) {
        return false;
    }
    bool digit = false;
    for (const char c : token) {
        if (std::isdigit(static_cast<unsigned char>(c)) != 0) {
            digit = true;
        } else if (c != '.') {
            return false;
        }
    }
    return digit;
}

bool is_font_size(std::string_view token) {
    if (is_one_of(token, {"xx-small", "x-small", "small", "medium", "large", "x-large", "xx-large",
                          "xxx-large", "smaller", "larger"})) {
        return true;
    }
    if (token.starts_with("calc(") || token.starts_with("min(") || token.starts_with("max(") ||
        token.starts_with("clamp(")) {
        return true;
    }
    const char first = token.empty() ? '\0' : token.front();
    return std::isdigit(static_cast<unsigned char>(first)) != 0 || first == '.' || first == '+';
}

} // namespace

PropertyExpansionResult expand_font_shorthand(const Declaration& declaration) {
    PropertyExpansionResult result;
    const auto fail = [&](StyleDiagnosticKind kind, std::string message) {
        result.declarations.clear();
        result.diagnostics.push_back(
            StyleDiagnostic{kind, declaration.offset, "font", std::move(message)});
        return result;
    };
    const auto invalid = [&](std::string message) {
        return fail(StyleDiagnosticKind::InvalidShorthand, std::move(message));
    };
    constexpr std::array<std::string_view, 5> kLonghands = {"font-style", "font-weight",
                                                            "font-size", "line-height",
                                                            "font-family"};

    // A `var()` component cannot be classified before substitution: wait for computed-value time
    // (issue #1880).
    if (detail::has_substitution_function(declaration.value)) {
        return detail::defer_shorthand(declaration, "font", kLonghandVector);
    }

    const std::string_view text = declaration.value;
    const std::vector<Part> parts = split_parts(text);
    const auto word = [&](std::size_t i) {
        return text.substr(parts[i].begin, parts[i].end - parts[i].begin);
    };
    if (parts.empty()) {
        return invalid("font needs a size and a family: [style] [weight] size[/line-height] family");
    }
    if (parts.size() == 1 && is_css_wide(lower(word(0)))) {
        for (const std::string_view longhand : kLonghands) {
            result.declarations.push_back(Declaration{std::string(longhand), lower(word(0)),
                                                      declaration.important, declaration.offset});
        }
        return result;
    }
    if (parts.size() == 1 && is_system_font(lower(word(0)))) {
        return fail(StyleDiagnosticKind::UnsupportedValue,
                    "the system-font keyword `" + std::string(word(0)) +
                        "` is not supported in font; declare font-family, font-size and "
                        "font-weight instead");
    }

    std::string style = "normal";
    std::string weight = "400";
    bool have_style = false;
    bool have_weight = false;
    std::size_t i = 0;
    // The optional prefix: at most four components (style, variant, weight, stretch) before the size.
    for (; i < parts.size() && i < 4; ++i) {
        const std::string token = lower(word(i));
        if (token == "normal") {
            continue;
        }
        if (token == "small-caps" || is_stretch_keyword(token)) {
            return fail(StyleDiagnosticKind::UnsupportedValue,
                        "`" + std::string(word(i)) +
                            "` inside font is not supported (font-variant and font-stretch are "
                            "not part of the V1 shorthand); declare " +
                            (token == "small-caps" ? "font-variant-caps" : "font-stretch") +
                            " separately");
        }
        if (token == "italic" || token == "oblique") {
            if (have_style) {
                return invalid("font has more than one font-style");
            }
            have_style = true;
            style = token;
            continue;
        }
        if (token == "bold" || token == "bolder" || token == "lighter" ||
            is_unitless_number(token)) {
            if (have_weight) {
                return invalid("font has more than one font-weight");
            }
            have_weight = true;
            weight = token;
            continue;
        }
        break;
    }
    if (i >= parts.size() || !is_font_size(word(i))) {
        return invalid(i >= parts.size() ? "font needs a font-size and a font-family"
                                         : "unsupported `" + std::string(word(i)) +
                                               "` where a font-size is expected");
    }
    const std::string size(word(i));
    ++i;
    std::string line_height = "normal";
    if (i < parts.size() && word(i) == "/") {
        if (i + 1 >= parts.size() || word(i + 1) == "/") {
            return invalid("font has a `/` without a line-height");
        }
        line_height = std::string(word(i + 1));
        i += 2;
    }
    if (i >= parts.size()) {
        return invalid("font needs a font-family after the font-size");
    }
    // The family list is everything left, verbatim (quotes, commas, a `/` inside it is invalid CSS
    // but harmless to pass on: font-family validation is the longhand's business).
    const std::string family(text.substr(parts[i].begin));

    const auto emit = [&](std::string_view property, std::string value) {
        result.declarations.push_back(Declaration{std::string(property), std::move(value),
                                                  declaration.important, declaration.offset});
    };
    emit("font-style", std::move(style));
    emit("font-weight", std::move(weight));
    emit("font-size", size);
    emit("line-height", std::move(line_height));
    emit("font-family", family);
    return result;
}

} // namespace tessera::ui::style
