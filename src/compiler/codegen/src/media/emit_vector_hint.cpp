// SPDX-License-Identifier: MIT

#include "emit_vector_hint.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <system_error>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool has_fallback(std::string_view reference) {
    int depth = 0;
    for (const char c : reference) {
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
        } else if (c == ',' && depth == 1) {
            return true;
        }
    }
    return false;
}

double number_or_one(std::string_view text) {
    double value = 1.0;
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value;
}

std::string number_css(double value) {
    char buffer[40];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
}

// The `stroke-dasharray` property's own grammar (`none`, or up to 16 non-negative `px` lengths or
// bare numbers), rewritten as bare numbers. The code generator cannot link the value parser.
bool dash_list_css(std::string_view text, std::string& css) {
    if (text == "none") {
        return true;
    }
    constexpr std::string_view kSeparators = " \t\r\n,";
    std::size_t count = 0;
    for (std::size_t begin = text.find_first_not_of(kSeparators); begin != std::string_view::npos;
         begin = text.find_first_not_of(kSeparators, begin)) {
        const std::size_t end = std::min(text.find_first_of(kSeparators, begin), text.size());
        std::string_view token = text.substr(begin, end - begin);
        begin = end;
        if (token.ends_with("px")) {
            token.remove_suffix(2);
        }
        double value = 0.0;
        const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size() ||
            !std::isfinite(value) || value < 0.0 || ++count > 16) {
            return false;
        }
        css += css.empty() ? "" : " ";
        css += number_css(value);
    }
    return count != 0;
}

} // namespace

bool is_var_paint(std::string_view value) {
    if (!value.starts_with("var(") || !value.ends_with(')')) {
        return false;
    }
    // The last `)` closes the first `(`: `var(--a) var(--b)` is not one reference.
    int depth = 0;
    for (std::size_t i = 3; i < value.size(); ++i) {
        if (value[i] == '(') {
            ++depth;
        } else if (value[i] == ')' && --depth == 0) {
            return i + 1 == value.size();
        }
    }
    return false;
}

std::string var_paint_css(std::string_view value, std::string_view missing,
                          std::string_view opacity, std::string_view paint_opacity) {
    std::string css(value);
    if (!has_fallback(value)) {
        css.insert(css.size() - 1, std::string(", ") + std::string(missing));
    }
    const double alpha = number_or_one(opacity) * number_or_one(paint_opacity);
    if (alpha < 1.0) {
        css = "color-mix(in srgb, " + css + ' ' + number_css(alpha * 100.0) + "%, transparent)";
    }
    return css;
}

bool check_var_paint(const ir::Node& node, std::string_view prop, std::string_view value,
                     std::string& error) {
    if (value.find("var(") == std::string_view::npos || is_var_paint(value)) {
        return true;
    }
    error = "TESSERA_CODEGEN_UNSUPPORTED: `Path` node `" + node.id + "` has `" + std::string(prop) +
            "` `" + std::string(value) +
            "`; write one `var(--name)` or `var(--name, fallback)`, or a literal color";
    return false;
}

void lift_var_paint(std::string& paint, std::string_view missing, std::string_view opacity,
                    std::string_view paint_opacity, std::string& css) {
    if (is_var_paint(paint)) {
        css = var_paint_css(paint, missing, opacity, paint_opacity);
        paint = "#000000";
    }
}

bool read_path_dasharray(const ir::Node& node, std::string& css, std::string& error) {
    css.clear();
    const auto found = node.props.find("strokeDasharray");
    if (found == node.props.end() || found->second == nullptr) {
        return true;
    }
    const ir::Expr& value = *found->second;
    std::string text;
    if (value.kind == ir::ExprKind::Literal) {
        if (const auto* literal = std::get_if<std::string>(&value.literal)) {
            text = *literal;
        } else if (const auto* whole = std::get_if<std::int64_t>(&value.literal)) {
            text = std::to_string(*whole);
        } else if (const auto* real = std::get_if<double>(&value.literal)) {
            text = number_css(*real);
        }
    }
    if (!dash_list_css(text, css)) {
        error = "TESSERA_CODEGEN_UNSUPPORTED: `Path` node `" + node.id +
                "` has a `strokeDasharray` that is not a literal of up to 16 non-negative "
                "numbers or \"none\"";
        return false;
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
