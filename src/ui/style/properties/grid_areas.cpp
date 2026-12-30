// SPDX-License-Identifier: MIT
//
// The `grid-area` shorthand (docs/specs/grid-v1.md section 3.2). The `grid-template-areas` grid
// parser lives in the layout area (`layout/grid_template_areas.cpp`).

#include "grid_areas.hpp"
#include "layout/grid_values_internal.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::split_top_level;
using tessera::detail::trim;
using namespace grid_detail;

namespace {

bool is_ident_side(std::string_view part) {
    return is_grid_ident(trim(part));
}

// One token of the left side of an area-form `grid-template`: a row string, a `[line names]` block
// or a track size (parentheses kept together).
std::vector<std::string_view> template_tokens(std::string_view text) {
    std::vector<std::string_view> tokens;
    for (std::size_t i = 0; i < text.size();) {
        if (tessera::detail::is_css_whitespace(text[i])) {
            ++i;
            continue;
        }
        const std::size_t start = i;
        const char first = text[i];
        if (first == '"' || first == '\'' || first == '[') {
            const std::size_t close = text.find(first == '[' ? ']' : first, i + 1);
            i = close == std::string_view::npos ? text.size() : close + 1;
        } else {
            int depth = 0;
            for (; i < text.size(); ++i) {
                const char c = text[i];
                depth += (c == '(') - (c == ')');
                if (depth == 0 && (tessera::detail::is_css_whitespace(c) || c == '[' || c == '"' ||
                                   c == '\'')) {
                    break;
                }
            }
        }
        tokens.push_back(text.substr(start, i - start));
    }
    return tokens;
}

bool is_row_string(std::string_view token) {
    return token.size() > 1 && (token.front() == '"' || token.front() == '\'') &&
           token.back() == token.front();
}

struct TemplateValues {
    std::string rows;
    std::string columns = "none";
    std::string areas = "none";
};

// `[ <line-names>? <string> <track-size>? <line-names>? ]+`: each string is one row, its size
// `auto` when none follows, and names on both sides of a line are merged.
bool read_area_rows(std::string_view text, TemplateValues& out) {
    std::string names;
    out.areas.clear();
    const std::vector<std::string_view> tokens = template_tokens(text);
    const auto take_names = [&] {
        if (!names.empty()) {
            out.rows += (out.rows.empty() ? "[" : " [") + names + "]";
            names.clear();
        }
    };
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const std::string_view token = tokens[i];
        if (token.front() == '[') {
            if (token.back() != ']') {
                return false;
            }
            const std::string_view inner = trim(token.substr(1, token.size() - 2));
            names += (names.empty() || inner.empty() ? "" : " ") + std::string(inner);
            continue;
        }
        if (!is_row_string(token)) {
            return false;
        }
        take_names();
        out.areas += (out.areas.empty() ? "" : " ") + std::string(token);
        std::string_view size = "auto";
        if (i + 1 < tokens.size() && tokens[i + 1].front() != '[' &&
            !is_row_string(tokens[i + 1])) {
            size = tokens[++i];
        }
        out.rows += (out.rows.empty() ? "" : " ") + std::string(size);
    }
    take_names();
    return !out.areas.empty();
}

bool is_template_part(std::string_view value) {
    return value.find("var(") != std::string_view::npos || parse_grid_template(value).valid;
}

} // namespace

PropertyExpansionResult expand_grid_template_shorthand(const Declaration& declaration) {
    PropertyExpansionResult result;
    const std::string_view value = trim(declaration.value);
    TemplateValues values;
    bool ok = true;
    if (value == "none") {
        values.rows = "none";
    } else {
        const std::vector<std::string_view> parts = split_top_level(value, '/');
        ok = !parts.empty() && parts.size() <= 2;
        const bool areas = value.find_first_of("\"'") != std::string_view::npos;
        if (ok && areas) {
            ok = read_area_rows(parts[0], values);
            if (parts.size() == 2) {
                values.columns = std::string(trim(parts[1]));
                ok = ok && values.columns.find("repeat(") == std::string::npos;
            }
            ok = ok && (values.areas.find("var(") != std::string::npos ||
                        parse_grid_areas(values.areas).valid);
        } else if (ok) {
            ok = parts.size() == 2;
            values.rows = std::string(trim(parts[0]));
            values.columns = std::string(trim(parts.back()));
        }
        ok = ok && is_template_part(values.rows) && is_template_part(values.columns);
    }
    if (!ok) {
        result.diagnostics.push_back(StyleDiagnostic{
            StyleDiagnosticKind::UnsupportedValue, declaration.offset, "grid-template",
            "grid-template takes none, <rows> / <columns>, or row strings with optional sizes"});
        return result;
    }
    if (value == "none") {
        values.columns = "none";
    }
    for (const auto& [property, part] :
         {std::pair<const char*, const std::string&>{"grid-template-rows", values.rows},
          std::pair<const char*, const std::string&>{"grid-template-columns", values.columns},
          std::pair<const char*, const std::string&>{"grid-template-areas", values.areas}}) {
        Declaration longhand = declaration;
        longhand.property = property;
        longhand.value = part;
        result.declarations.push_back(std::move(longhand));
    }
    return result;
}

PropertyExpansionResult expand_grid_area_shorthand(const Declaration& declaration) {
    PropertyExpansionResult result;
    const std::vector<std::string_view> parts = split_top_level(trim(declaration.value), '/');
    bool ok = !parts.empty() && parts.size() <= 4;
    for (const std::string_view part : parts) {
        ok = ok && parse_grid_line(part).valid;
    }
    if (!ok) {
        result.diagnostics.push_back(
            StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset, "grid-area",
                            "grid-area takes one to four <line> values separated by /"});
        return result;
    }
    // An omitted side copies the matching start when that is a name, otherwise it is `auto`.
    const auto side = [&](std::size_t index, const std::string& copy_from) -> std::string {
        if (index < parts.size()) {
            return std::string(trim(parts[index]));
        }
        return is_ident_side(copy_from) ? copy_from : "auto";
    };
    const std::string row_start = std::string(trim(parts[0]));
    const std::string column_start = side(1, row_start);
    const std::string row_end = side(2, row_start);
    const std::string column_end = side(3, column_start);
    for (const auto& [property, value] :
         {std::pair<const char*, std::string>{"grid-row", row_start + " / " + row_end},
          std::pair<const char*, std::string>{"grid-column", column_start + " / " + column_end}}) {
        Declaration longhand = declaration;
        longhand.property = property;
        longhand.value = value;
        result.declarations.push_back(std::move(longhand));
    }
    return result;
}

} // namespace tessera::ui::style
