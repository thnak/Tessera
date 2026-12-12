// SPDX-License-Identifier: MIT

#include "emit_vector_stroke.hpp"

#include <charconv>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <system_error>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

bool read_enum(const ir::Node& node, const char* prop,
               std::initializer_list<std::string_view> allowed, std::string_view& out,
               std::string& error) {
    const auto found = node.props.find(prop);
    if (found == node.props.end() || found->second == nullptr) {
        return true;
    }
    const ir::Expr& value = *found->second;
    const auto* text =
        value.kind == ir::ExprKind::Literal ? std::get_if<std::string>(&value.literal) : nullptr;
    if (text == nullptr) {
        return fail(error, "`Path` node `" + node.id + "` has a non-literal `" + prop +
                               "`; only a string literal is supported");
    }
    for (const std::string_view candidate : allowed) {
        if (*text == candidate) {
            out = candidate;
            return true;
        }
    }
    std::string list;
    for (const std::string_view candidate : allowed) {
        list += (list.empty() ? "\"" : ", \"") + std::string(candidate) + "\"";
    }
    return fail(error, "`Path` node `" + node.id + "` has `" + prop + "` `" + *text +
                           "`; expected one of " + list);
}

// An opacity prop: a number literal (the form the `<svg>` rewrite emits) or a plain-number
// string literal, clamped into [0, 1] and formatted shortest-round-trip so the document bytes
// are a pure function of the IR.
bool read_opacity(const ir::Node& node, const char* prop, std::string& out, std::string& error) {
    const auto found = node.props.find(prop);
    if (found == node.props.end() || found->second == nullptr) {
        return true;
    }
    const ir::Expr& value = *found->second;
    double number = 0.0;
    bool parsed = false;
    if (value.kind == ir::ExprKind::Literal) {
        if (const auto* whole = std::get_if<std::int64_t>(&value.literal)) {
            number = static_cast<double>(*whole);
            parsed = true;
        } else if (const auto* real = std::get_if<double>(&value.literal)) {
            number = *real;
            parsed = true;
        } else if (const auto* text = std::get_if<std::string>(&value.literal)) {
            const auto result = std::from_chars(text->data(), text->data() + text->size(), number);
            parsed = result.ec == std::errc{} && result.ptr == text->data() + text->size();
        }
    }
    if (!parsed || !std::isfinite(number)) {
        return fail(error, "`Path` node `" + node.id + "` has a non-numeric `" + prop +
                               "`; only a plain number between 0 and 1 is supported");
    }
    number = number < 0.0 ? 0.0 : (number > 1.0 ? 1.0 : number);
    char buffer[40];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), number);
    out.assign(buffer, result.ptr);
    return true;
}

void append_attribute(std::string& svg, std::string_view name, std::string_view value) {
    if (value.empty()) {
        return;
    }
    svg += ' ';
    svg += name;
    svg += "=\"";
    svg += value;
    svg += '"';
}

} // namespace

bool read_path_extras(const ir::Node& node, PathExtras& extras, std::string& error) {
    return read_enum(node, "strokeLinecap", {"butt", "round", "square"}, extras.linecap, error) &&
           read_enum(node, "strokeLinejoin", {"miter", "round", "bevel"}, extras.linejoin, error) &&
           read_enum(node, "fillRule", {"nonzero", "evenodd"}, extras.fill_rule, error) &&
           read_opacity(node, "opacity", extras.opacity, error) &&
           read_opacity(node, "fillOpacity", extras.fill_opacity, error) &&
           read_opacity(node, "strokeOpacity", extras.stroke_opacity, error);
}

void append_path_extras(const PathExtras& extras, std::string& svg) {
    append_attribute(svg, "stroke-linecap", extras.linecap);
    append_attribute(svg, "stroke-linejoin", extras.linejoin);
    append_attribute(svg, "fill-rule", extras.fill_rule);
    append_attribute(svg, "opacity", extras.opacity);
    append_attribute(svg, "fill-opacity", extras.fill_opacity);
    append_attribute(svg, "stroke-opacity", extras.stroke_opacity);
}

} // namespace tessera::compiler::codegen::internal
