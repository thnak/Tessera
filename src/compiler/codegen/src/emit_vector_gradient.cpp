// SPDX-License-Identifier: MIT

// See emit_vector_gradient.hpp. Gradient paint servers on `Path` (issue #1159).

#include "emit_vector_gradient.hpp"

#include <charconv>
#include <cstdint>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

std::string number_text(double value) {
    if (value == 0.0) {
        return "0"; // normalize -0
    }
    char buffer[64];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
}

void append_number(std::string& out, double value) {
    out += number_text(value);
}

void append_hex_byte(std::string& out, std::uint8_t value) {
    constexpr char kHex[] = "0123456789abcdef";
    out += kHex[(value >> 4U) & 0xFU];
    out += kHex[value & 0xFU];
}

void append_attribute(std::string& out, std::string_view name, std::string_view value) {
    out += ' ';
    out += name;
    out += "=\"";
    out += value;
    out += '"';
}

void append_transform(std::string& out, const svg_gradient::Transform& transform) {
    if (transform.is_identity()) {
        return;
    }
    out += " gradientTransform=\"matrix(";
    append_number(out, transform.a);
    out += ' ';
    append_number(out, transform.b);
    out += ' ';
    append_number(out, transform.c);
    out += ' ';
    append_number(out, transform.d);
    out += ' ';
    append_number(out, transform.e);
    out += ' ';
    append_number(out, transform.f);
    out += ")\"";
}

} // namespace

bool read_gradient_prop(const ir::Node& node, const char* prop,
                        std::optional<svg_gradient::Gradient>& out, std::string& error) {
    out.reset();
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
    svg_gradient::Gradient gradient;
    if (!svg_gradient::parse(*text, gradient)) {
        return fail(error, "`Path` node `" + node.id + "` has an invalid `" + prop +
                               "` gradient descriptor; only the `<svg>` rewrite writes it");
    }
    out = std::move(gradient);
    return true;
}

std::string gradient_markup(std::string_view id, const svg_gradient::Gradient& gradient) {
    std::string out;
    const bool linear = gradient.kind == svg_gradient::Kind::linear;
    out += linear ? "<linearGradient" : "<radialGradient";
    append_attribute(out, "id", id);
    append_attribute(out, "gradientUnits",
                     gradient.units == svg_gradient::Units::object_bounding_box
                         ? "objectBoundingBox"
                         : "userSpaceOnUse");
    append_attribute(out, "spreadMethod",
                     gradient.spread == svg_gradient::Spread::pad       ? "pad"
                     : gradient.spread == svg_gradient::Spread::reflect ? "reflect"
                                                                        : "repeat");
    if (linear) {
        append_attribute(out, "x1", number_text(gradient.coords[0]));
        append_attribute(out, "y1", number_text(gradient.coords[1]));
        append_attribute(out, "x2", number_text(gradient.coords[2]));
        append_attribute(out, "y2", number_text(gradient.coords[3]));
    } else {
        append_attribute(out, "cx", number_text(gradient.coords[0]));
        append_attribute(out, "cy", number_text(gradient.coords[1]));
        append_attribute(out, "r", number_text(gradient.coords[2]));
        append_attribute(out, "fx", number_text(gradient.coords[3]));
        append_attribute(out, "fy", number_text(gradient.coords[4]));
        append_attribute(out, "fr", number_text(gradient.coords[5]));
    }
    append_transform(out, gradient.transform);
    out += '>';
    for (const svg_gradient::Stop& stop : gradient.stops) {
        out += "<stop offset=\"";
        out += number_text(stop.offset);
        out += "\" stop-color=\"#";
        append_hex_byte(out, stop.r);
        append_hex_byte(out, stop.g);
        append_hex_byte(out, stop.b);
        out += "\" stop-opacity=\"";
        out += number_text(static_cast<double>(stop.a) / 255.0);
        out += "\"/>";
    }
    out += linear ? "</linearGradient>" : "</radialGradient>";
    return out;
}

} // namespace tessera::compiler::codegen::internal
