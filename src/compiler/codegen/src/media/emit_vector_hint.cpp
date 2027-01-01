// SPDX-License-Identifier: MIT

#include "emit_vector_hint.hpp"
#include "plan/emit_dynamic_collect.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <system_error>
#include <utility>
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

namespace {

const ir::Expr* prop_value(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    return found == node.props.end() ? nullptr : found->second.get();
}

// The literal as text; empty for a boolean or null.
std::string literal_value_text(const ir::Expr& value) {
    if (const std::optional<std::string> text = static_text_value(&value)) {
        return *text;
    }
    if (const auto* whole = std::get_if<std::int64_t>(&value.literal)) {
        return std::to_string(*whole);
    }
    if (const auto* real = std::get_if<double>(&value.literal)) {
        return number_css(*real);
    }
    return {};
}

bool parse_px_number(std::string_view text, double& out) {
    if (text.ends_with("px")) {
        text.remove_suffix(2);
    }
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), out);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() &&
           std::isfinite(out);
}

bool unsupported(const ir::Node& node, std::string_view what, std::string& error) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: `Path` node `" + node.id + "` has " + std::string(what);
    return false;
}

} // namespace

bool read_path_dash(const ir::Node& node, PathDash& dash, std::string& error) {
    dash = {};
    if (const ir::Expr* value = prop_value(node, "strokeDasharray");
        value != nullptr && is_literal_value(*value)) {
        if (!dash_list_css(literal_value_text(*value), dash.array_css)) {
            return unsupported(node,
                               "a `strokeDasharray` that is not a list of up to 16 non-negative "
                               "numbers or \"none\"",
                               error);
        }
    }
    if (const ir::Expr* value = prop_value(node, "strokeDashoffset");
        value != nullptr && is_literal_value(*value)) {
        double number = 0.0;
        if (!parse_px_number(literal_value_text(*value), number)) {
            return unsupported(node, "a `strokeDashoffset` that is not a number", error);
        }
        dash.offset_css = number_css(number);
    }
    if (const ir::Expr* value = prop_value(node, "pathLength"); value != nullptr) {
        if (!is_literal_value(*value) ||
            !parse_px_number(literal_value_text(*value), dash.path_length) ||
            dash.path_length <= 0.0) {
            return unsupported(node, "a `pathLength` that is not a positive number literal", error);
        }
        const ir::Expr* d = prop_value(node, "d");
        if (d != nullptr && is_literal_value(*d) &&
            literal_value_text(*d).find_first_of("aA") != std::string::npos) {
            return unsupported(node,
                               "a `pathLength` on a path with arcs (`A`, `circle`, `ellipse`, "
                               "rounded `rect`), which cannot be measured",
                               error);
        }
    }
    return true;
}

void emit_path_hints(CppWriter& writer, std::string_view variable, std::string_view fill_css,
                     std::string_view stroke_css, const PathDash& dash, std::string_view data) {
    const std::pair<std::string_view, std::string_view> hints[] = {
        {"-attr-fill", fill_css},
        {"-attr-stroke", stroke_css},
        {"-attr-stroke-dasharray", dash.array_css},
        {"-attr-stroke-dashoffset", dash.offset_css},
    };
    for (const auto& [name, css] : hints) {
        if (!css.empty()) {
            writer.line(std::string(variable) + "->set_inline_style_text(\"" + std::string(name) +
                        "\", " + literal_text(ir::LiteralValue{std::string(css)}) + ");");
        }
    }
    if (dash.path_length > 0.0) {
        writer.line("tessera::ui::set_path_length(*" + std::string(variable) + ", " +
                    literal_text(ir::LiteralValue{std::string(data)}) + ", static_cast<float>(" +
                    literal_text(ir::LiteralValue{dash.path_length}) + "));");
    }
}

} // namespace tessera::compiler::codegen::internal
