// SPDX-License-Identifier: MIT

// See svg_attributes.hpp. The paint/opacity/transform attribute rules of the `<svg>` rewrite.

#include "svg_attributes.hpp"
#include "svg_shapes.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kCode = "TESSERA_JSX_SUBSET_SVG";

// Attributes a `Path` has no way to carry. Each is named in the diagnostic.
constexpr std::array<std::string_view, 10> kUnsupportedAttrs = {
    "strokeDashoffset", "strokeMiterlimit",    "clipPath",   "clipRule", "mask", "filter",
    "vectorEffect",     "preserveAspectRatio", "pathLength", "markerEnd"};

bool fail(DiagnosticSink& sink, const std::string& message, Span span, const std::string& fix) {
    sink.error(kCode, message, span, fix);
    return false;
}

} // namespace

bool is_svg_paint_attribute(std::string_view name) {
    return std::ranges::find(kSvgPaintNames, name) != kSvgPaintNames.end();
}

bool is_svg_opacity_attribute(std::string_view name) {
    return std::ranges::find(kSvgOpacityNames, name) != kSvgOpacityNames.end();
}

bool read_svg_paint(const JsxNode& node, const SvgGradients& gradients, SvgPaint& paint,
                    DiagnosticSink& sink) {
    bool ok = true;
    for (const JsxAttribute& attribute : node.attributes) {
        const std::string name = std::string(attribute.name);
        if (!is_svg_paint_attribute(name)) {
            continue;
        }
        const std::optional<std::string> value = literal(attribute);
        if (!value) {
            ok = fail(sink, "`" + name + "` of an SVG element must be a literal", attribute.span,
                      "write the value as a string or number literal");
            continue;
        }
        if (name == "fill" || name == "stroke") {
            bool is_gradient = false;
            std::string resolved;
            if (!resolve_svg_paint_value(name, *value, gradients, is_gradient, resolved,
                                         attribute.span, sink)) {
                ok = false;
                continue;
            }
            const std::string gradient_name = name + "Gradient";
            if (is_gradient) {
                paint.erase(name);
                paint[gradient_name] = std::move(resolved);
            } else {
                paint.erase(gradient_name);
                paint[name] = std::move(resolved);
            }
            continue;
        }
        if (name == "strokeWidth") {
            double width = 0.0;
            if (!svg::parse_number(*value, width)) {
                ok = fail(sink, "`strokeWidth` must be a plain number", attribute.span,
                          "write a number without a unit");
                continue;
            }
            paint[name] = svg::format_number(width);
        } else {
            paint[name] = *value;
        }
    }
    for (const JsxAttribute& attribute : node.attributes) {
        const std::string name = std::string(attribute.name);
        if (!is_svg_opacity_attribute(name)) {
            continue;
        }
        const std::optional<std::string> value = literal(attribute);
        double number = 0.0;
        if (!value || !svg::parse_number(*value, number)) {
            ok = fail(sink, "`" + name + "` of an SVG element must be a plain number",
                      attribute.span, "write a number between 0 and 1");
            continue;
        }
        // Clamped into [0, 1] like SVG's own opacity handling, and stored as the formatted number
        // so the emitted attribute is a number literal codegen can read.
        number = number < 0.0 ? 0.0 : (number > 1.0 ? 1.0 : number);
        paint[name] = svg::format_number(number);
    }
    return ok;
}

bool read_svg_class(const JsxNode& node, SvgPaint& paint, DiagnosticSink& sink) {
    for (const JsxAttribute& attribute : node.attributes) {
        if (attribute.name != "className") {
            continue;
        }
        const std::optional<std::string> value = literal(attribute);
        if (!value) {
            return fail(sink, "`className` of an SVG shape must be a string literal",
                        attribute.span,
                        "write the class names out, or put a dynamic class on the `<svg>`");
        }
        paint["className"] = *value;
    }
    return true;
}

bool merge_svg_class(const JsxAttribute& root, std::vector<JsxAttribute>& out,
                     DiagnosticSink& sink) {
    if (root.name != "className") {
        return false;
    }
    const auto own = std::ranges::find_if(
        out, [](const JsxAttribute& attribute) { return attribute.name == "className"; });
    if (own == out.end()) {
        return false;
    }
    const std::optional<std::string> value = literal(root);
    if (!value) {
        sink.error(kCode,
                   "a dynamic `className` on an `<svg>` of one shape that has its own `className`",
                   root.span, "write one of the two classes as a string literal");
        return true;
    }
    own->string_value = *value + ' ' + own->string_value;
    return true;
}

bool read_svg_transform(const JsxNode& node, svg::Affine& out, DiagnosticSink& sink) {
    out = svg::Affine{};
    for (const JsxAttribute& attribute : node.attributes) {
        if (attribute.name != "transform") {
            continue;
        }
        const std::optional<std::string> value = literal(attribute);
        if (!value || !svg::parse_transform(*value, out)) {
            return fail(sink,
                        "the `transform` of an SVG element must be a list of "
                        "translate/scale/rotate/skew/matrix functions",
                        attribute.span,
                        "write plain numbers, e.g. transform=\"translate(2 3) scale(2)\"");
        }
        return true;
    }
    return true;
}

bool check_svg_attributes(const JsxNode& node, bool allow_all, DiagnosticSink& sink) {
    bool ok = true;
    for (const JsxAttribute& attribute : node.attributes) {
        const std::string name = std::string(attribute.name);
        if (attribute.kind == JsxAttrKind::Spread) {
            ok = fail(sink, "an attribute spread on an SVG element is not supported",
                      attribute.span, "write the attributes out");
        } else if (std::ranges::find(kUnsupportedAttrs, name) != kUnsupportedAttrs.end()) {
            ok = fail(sink, "the SVG attribute `" + name + "` is not supported", attribute.span,
                      "`Path` carries fill, stroke and the geometry only; bake the effect into "
                      "the path data");
        } else if (!allow_all && !is_svg_paint_attribute(name) && !is_svg_opacity_attribute(name) &&
                   name != "transform" && name != "id" && name != "key" &&
                   !(name == "className" && is_svg_shape_tag(node.tag)) &&
                   !is_geometry_attribute(node.tag, name)) {
            ok = fail(sink, "the attribute `" + name + "` of `<" + node.tag + ">` is not supported",
                      attribute.span, "move it to the `<svg>` element or remove it");
        }
    }
    return ok;
}

} // namespace tessera::compiler::jsx::shim
