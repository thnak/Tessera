// SPDX-License-Identifier: MIT

#include "svg_geometry.hpp"
#include "svg_shapes.hpp"

#include <algorithm>
#include <map>
#include <vector>

namespace tessera::compiler::jsx::shim {

std::optional<std::string> literal(const JsxAttribute& attribute) {
    if (attribute.kind == JsxAttrKind::String) {
        return attribute.string_value;
    }
    if (attribute.kind == JsxAttrKind::Expression && attribute.expr) {
        if (attribute.expr->kind == ExprKind::String) {
            return attribute.expr->text;
        }
        if (attribute.expr->kind == ExprKind::Number) {
            return svg::format_number(attribute.expr->number);
        }
    }
    return std::nullopt;
}

namespace {

void fail(DiagnosticSink& sink, const std::string& message, Span span, const std::string& fix) {
    sink.error("TESSERA_JSX_SUBSET_SVG", message, span, fix);
}

} // namespace

namespace {

const std::map<std::string_view, std::vector<std::string_view>>& geometry_table() {
    static const std::map<std::string_view, std::vector<std::string_view>> kGeometry = {
        {"path", {"d"}},
        {"rect", {"x", "y", "width", "height", "rx", "ry"}},
        {"circle", {"cx", "cy", "r"}},
        {"ellipse", {"cx", "cy", "rx", "ry"}},
        {"line", {"x1", "y1", "x2", "y2"}},
        {"polyline", {"points"}},
        {"polygon", {"points"}},
        // A `<use>` carries its reference and optional translation as attributes too (#1159).
        {"use", {"href", "xlinkHref", "x", "y"}},
    };
    return kGeometry;
}

} // namespace

bool is_svg_shape_tag(std::string_view tag) {
    return geometry_table().contains(tag) && tag != "use";
}

bool is_geometry_attribute(std::string_view tag, std::string_view name) {
    const auto& geometry = geometry_table();
    const auto found = geometry.find(tag);
    return found != geometry.end() && std::ranges::find(found->second, name) != found->second.end();
}

namespace {

// A numeric geometry attribute: absent gives `fallback`, a non-number is an error.
std::optional<double> number(const JsxNode& node, std::string_view name, double fallback,
                             bool required, DiagnosticSink& sink) {
    for (const JsxAttribute& attribute : node.attributes) {
        if (attribute.name != name) {
            continue;
        }
        const std::optional<std::string> text = literal(attribute);
        double value = 0.0;
        if (!text || !svg::parse_number(*text, value)) {
            fail(sink,
                 "`" + std::string(name) + "` of `<" + node.tag +
                     ">` must be a plain number literal",
                 attribute.span, "write a number without a unit, or percentage");
            return std::nullopt;
        }
        return value;
    }
    if (required) {
        fail(sink, "`<" + node.tag + ">` needs `" + std::string(name) + "`", node.span,
             "add the attribute");
        return std::nullopt;
    }
    return fallback;
}

} // namespace

std::optional<std::string> shape_path(const JsxNode& node, DiagnosticSink& sink) {
    const std::string& tag = node.tag;
    const auto text_of = [&](std::string_view name) -> std::optional<std::string> {
        for (const JsxAttribute& attribute : node.attributes) {
            if (attribute.name == name) {
                return literal(attribute);
            }
        }
        return std::nullopt;
    };
    if (tag == "path") {
        std::optional<std::string> d = text_of("d");
        if (!d) {
            fail(sink, "`<path>` needs a literal `d`", node.span,
                 "write the path data as a string");
        }
        return d;
    }
    if (tag == "polyline" || tag == "polygon") {
        std::vector<double> points;
        const std::optional<std::string> text = text_of("points");
        if (!text || !svg::parse_number_list(*text, points) || points.size() < 2 ||
            points.size() % 2 != 0) {
            fail(sink, "`<" + tag + ">` needs literal `points` of x y pairs", node.span,
                 "write the points as a string of numbers");
            return std::nullopt;
        }
        return svg::poly_path(points, tag == "polygon");
    }
    if (tag == "line") {
        const auto x1 = number(node, "x1", 0.0, false, sink);
        const auto y1 = number(node, "y1", 0.0, false, sink);
        const auto x2 = number(node, "x2", 0.0, false, sink);
        const auto y2 = number(node, "y2", 0.0, false, sink);
        if (!x1 || !y1 || !x2 || !y2) {
            return std::nullopt;
        }
        return svg::line_path(*x1, *y1, *x2, *y2);
    }
    if (tag == "circle") {
        const auto cx = number(node, "cx", 0.0, false, sink);
        const auto cy = number(node, "cy", 0.0, false, sink);
        const auto r = number(node, "r", 0.0, true, sink);
        if (!cx || !cy || !r) {
            return std::nullopt;
        }
        return svg::ellipse_path(*cx, *cy, *r, *r);
    }
    if (tag == "ellipse") {
        const auto cx = number(node, "cx", 0.0, false, sink);
        const auto cy = number(node, "cy", 0.0, false, sink);
        const auto rx = number(node, "rx", 0.0, true, sink);
        const auto ry = number(node, "ry", 0.0, true, sink);
        if (!cx || !cy || !rx || !ry) {
            return std::nullopt;
        }
        return svg::ellipse_path(*cx, *cy, *rx, *ry);
    }
    // rect: an absent rx takes ry's value and the reverse, as in SVG.
    const auto x = number(node, "x", 0.0, false, sink);
    const auto y = number(node, "y", 0.0, false, sink);
    const auto width = number(node, "width", 0.0, true, sink);
    const auto height = number(node, "height", 0.0, true, sink);
    auto rx = number(node, "rx", -1.0, false, sink);
    auto ry = number(node, "ry", -1.0, false, sink);
    if (!x || !y || !width || !height || !rx || !ry) {
        return std::nullopt;
    }
    if (*rx < 0.0) {
        rx = *ry < 0.0 ? 0.0 : *ry;
    }
    if (*ry < 0.0) {
        ry = *rx;
    }
    return svg::rect_path(*x, *y, *width, *height, *rx, *ry);
}

} // namespace tessera::compiler::jsx::shim
