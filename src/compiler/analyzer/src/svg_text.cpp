// SPDX-License-Identifier: MIT

// See svg_text.hpp. The `<svg>` `<text>` rewrite (#1159).

#include "svg_shapes.hpp"
#include "svg_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kCode = "TESSERA_JSX_SUBSET_SVG";
constexpr double kDefaultFontSize = 16.0;

bool fail(DiagnosticSink& sink, const std::string& message, Span span, const std::string& fix) {
    sink.error(kCode, message, span, fix);
    return false;
}

ExprPtr number_expr(double value, Span span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Number;
    expr->span = span;
    expr->number = value;
    expr->text = svg::format_number(value);
    return expr;
}

ExprPtr string_expr(std::string value, Span span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::String;
    expr->span = span;
    expr->text = std::move(value);
    return expr;
}

bool plain_number(const JsxAttribute& attribute, double& value) {
    const std::optional<std::string> text = literal(attribute);
    return text && svg::parse_number(*text, value) && std::isfinite(value);
}

// Reads one optional opacity-like attribute from `paint` (already formatted by the caller) into
// a clamped 0..1 multiplier; absent is 1.
double paint_multiplier(const SvgPaint& paint, std::string_view name) {
    const auto found = paint.find(std::string(name));
    if (found == paint.end()) {
        return 1.0;
    }
    double value = 1.0;
    if (!svg::parse_number(found->second, value) || !std::isfinite(value)) {
        return 0.0;
    }
    return std::clamp(value, 0.0, 1.0);
}

bool parse_attr_opacity(const JsxAttribute& attribute, std::string& formatted,
                        DiagnosticSink& sink) {
    double value = 0.0;
    if (!plain_number(attribute, value)) {
        return fail(sink, "`" + attribute.name + "` of `<text>` must be a plain number",
                    attribute.span, "write a number between 0 and 1");
    }
    formatted = svg::format_number(std::clamp(value, 0.0, 1.0));
    return true;
}

// Collects the literal text children of `<text>`; dynamic or element children are diagnostics.
bool collect_text_content(const JsxNode& node, std::string& content, DiagnosticSink& sink) {
    for (const JsxPtr& child : node.children) {
        if (child == nullptr) {
            continue;
        }
        if (child->kind == JsxKind::Text) {
            content += child->text;
            continue;
        }
        if (child->kind == JsxKind::ExprContainer) {
            return fail(sink, "a dynamic child of `<text>` is not supported", child->span,
                        "write the label as a literal string");
        }
        const std::string tag =
            child->kind == JsxKind::Element ? "`<" + child->tag + ">`" : std::string("text");
        return fail(sink, "the `<text>` child " + tag + " is not supported", child->span,
                    "`<text>` accepts literal text only; write `<tspan>` as plain text");
    }
    if (content.empty()) {
        return fail(sink, "`<text>` has no literal text", node.span,
                    "write the label as a literal string child");
    }
    return true;
}

} // namespace

SvgTextViewport read_svg_text_viewport(const std::array<double, 4>& view_box,
                                       const JsxAttribute* width, const JsxAttribute* height) {
    SvgTextViewport viewport;
    viewport.min_x = view_box[0];
    viewport.min_y = view_box[1];
    viewport.min_width = view_box[2];
    viewport.min_height = view_box[3];
    if (width == nullptr || height == nullptr || !(viewport.min_width > 0.0) ||
        !(viewport.min_height > 0.0)) {
        return viewport;
    }
    double pixel_width = 0.0;
    double pixel_height = 0.0;
    if (!plain_number(*width, pixel_width) || !plain_number(*height, pixel_height) ||
        !(pixel_width > 0.0) || !(pixel_height > 0.0)) {
        return viewport;
    }
    viewport.scale = std::min(pixel_width / viewport.min_width, pixel_height / viewport.min_height);
    viewport.offset_x = (pixel_width - viewport.min_width * viewport.scale) * 0.5;
    viewport.offset_y = (pixel_height - viewport.min_height * viewport.scale) * 0.5;
    viewport.ready = true;
    return viewport;
}

bool convert_svg_text(const JsxNode& node, const SvgPaint& inherited,
                      const svg::Affine& inherited_transform, const SvgTextViewport& viewport,
                      JsxPtr& out, DiagnosticSink& sink) {
    out.reset();
    if (!inherited_transform.is_identity()) {
        return fail(sink, "`transform` on or above `<text>` is not supported", node.span,
                    "place the text with `x`/`y`; transforms are baked for shapes only");
    }
    const Span span = node.span;
    if (!viewport.ready) {
        return fail(sink,
                    "`<text>` inside an `<svg>` needs literal positive `width`, `height` and "
                    "`viewBox` to scale its coordinates",
                    span, "give the `<svg>` numeric width and height, e.g. width={24} height={24}");
    }
    SvgPaint paint = inherited;
    double x = 0.0;
    double y = 0.0;
    double font_size = kDefaultFontSize;
    std::optional<std::string> font_family;
    std::optional<ExprPtr> font_weight;
    for (const JsxAttribute& attribute : node.attributes) {
        const std::string name = std::string(attribute.name);
        if (attribute.kind == JsxAttrKind::Spread) {
            return fail(sink, "an attribute spread on `<text>` is not supported", attribute.span,
                        "write the text attributes out");
        }
        if (name == "id" || name == "key") {
            continue;
        }
        if (name == "x" || name == "y") {
            if (!plain_number(attribute, name == "x" ? x : y)) {
                return fail(sink, "`" + name + "` of `<text>` must be a plain number",
                            attribute.span,
                            "write a user-space number (percentages are unsupported)");
            }
            continue;
        }
        if (name == "transform") {
            return fail(sink, "`transform` on `<text>` is not supported", attribute.span,
                        "place the text with `x`/`y`");
        }
        if (name == "fontSize") {
            if (!plain_number(attribute, font_size) || !(font_size > 0.0)) {
                return fail(sink, "`fontSize` of `<text>` must be a positive plain number",
                            attribute.span, "write a number in viewBox units");
            }
            continue;
        }
        if (name == "fontFamily") {
            const std::optional<std::string> value = literal(attribute);
            if (!value || value->empty()) {
                return fail(sink, "`fontFamily` of `<text>` must be a non-empty literal string",
                            attribute.span, "write fontFamily=\"sans-serif\"");
            }
            font_family = *value;
            continue;
        }
        if (name == "fontWeight") {
            const std::optional<std::string> value = literal(attribute);
            if (!value || value->empty()) {
                return fail(sink, "`fontWeight` of `<text>` must be a literal", attribute.span,
                            "write a numeric weight or normal/bold");
            }
            double weight = 0.0;
            if (svg::parse_number(*value, weight) && weight > 0.0 && weight <= 1000.0) {
                font_weight = number_expr(weight, attribute.span);
            } else if (*value == "normal") {
                font_weight = number_expr(400.0, attribute.span);
            } else if (*value == "bold") {
                font_weight = number_expr(700.0, attribute.span);
            } else {
                return fail(sink,
                            "`fontWeight` of `<text>` is `" + *value +
                                "`; relative bolder/lighter "
                                "is unsupported",
                            attribute.span, "use a number or normal/bold");
            }
            continue;
        }
        if (name == "textAnchor") {
            const std::optional<std::string> value = literal(attribute);
            if (!value || (*value != "start" && *value != "middle" && *value != "end")) {
                return fail(sink, "`textAnchor` of `<text>` must be start, middle or end",
                            attribute.span, "write textAnchor=\"start\"");
            }
            if (*value != "start") {
                return fail(sink, "`textAnchor=\"" + *value + "\"` on `<text>` is not supported",
                            attribute.span, "use textAnchor=\"start\" (the default)");
            }
            continue;
        }
        if (name == "dominantBaseline") {
            const std::optional<std::string> value = literal(attribute);
            if (!value || (*value != "auto" && *value != "alphabetic")) {
                return fail(sink,
                            "`dominantBaseline` of `<text>` other than alphabetic is not supported",
                            attribute.span, "use dominantBaseline=\"alphabetic\" (the default)");
            }
            continue;
        }
        if (name == "fill" || name == "stroke") {
            const std::optional<std::string> value = literal(attribute);
            if (!value) {
                return fail(sink, "`" + name + "` of `<text>` must be a literal", attribute.span,
                            "write a colour literal");
            }
            if (*value == "none" && name == "fill") {
                return fail(sink, "`fill=\"none\"` on `<text>` paints nothing", attribute.span,
                            "use a solid colour");
            }
            if (*value == "none" && name == "stroke") {
                paint["stroke"] = "none";
                continue;
            }
            if (name == "stroke") {
                return fail(sink, "`stroke` on `<text>` is not supported", attribute.span,
                            "text paints a solid fill only");
            }
            if (value->find("url(") != std::string::npos) {
                return fail(sink, "a gradient or paint-server fill on `<text>` is not supported",
                            attribute.span, "use a solid colour");
            }
            if (value->find("var(") != std::string::npos) {
                return fail(sink, "a `var()` fill on `<text>` is not supported", attribute.span,
                            "use a literal colour");
            }
            paint["fill"] = *value;
            paint.erase("fillGradient");
            continue;
        }
        if (name == "opacity" || name == "fillOpacity") {
            std::string formatted;
            if (!parse_attr_opacity(attribute, formatted, sink)) {
                return false;
            }
            paint[name] = std::move(formatted);
            continue;
        }
        return fail(sink, "the attribute `" + name + "` of `<text>` is not supported",
                    attribute.span,
                    "`<text>` takes x, y, fontSize, fontFamily, fontWeight, fill, opacity, "
                    "fillOpacity, textAnchor and dominantBaseline");
    }
    if (const auto stroke = paint.find("stroke");
        stroke != paint.end() && stroke->second != "none") {
        return fail(sink, "`stroke` on or above `<text>` is not supported", span,
                    "text paints a solid fill only");
    }
    if (paint.contains("fillGradient")) {
        return fail(sink, "a gradient fill on `<text>` is not supported", span,
                    "use a solid colour");
    }
    const auto fill = paint.find("fill");
    if (fill != paint.end() && fill->second == "none") {
        return fail(sink, "`fill=\"none\"` on `<text>` paints nothing", span, "use a solid colour");
    }
    std::optional<std::string> color;
    if (fill == paint.end()) {
        color = "#000000";
    } else if (fill->second != "currentColor") {
        color = fill->second;
    }
    const double opacity =
        paint_multiplier(paint, "opacity") * paint_multiplier(paint, "fillOpacity");
    std::string content;
    if (!collect_text_content(node, content, sink)) {
        return false;
    }

    auto text = std::make_unique<JsxNode>();
    text->kind = JsxKind::Element;
    text->span = span;
    text->tag_span = span;
    text->tag = "Text";
    text->self_closing = false;
    text->height = 2;

    auto style = std::make_unique<Expr>();
    style->kind = ExprKind::Object;
    style->span = span;
    style->height = 2;
    const auto property = [&](std::string name, ExprPtr value) {
        style->properties.push_back(ObjectProperty{std::move(name), false, span, std::move(value)});
    };
    property("position", string_expr("absolute", span));
    property("left", number_expr(viewport.offset_x + (x - viewport.min_x) * viewport.scale, span));
    property("top", number_expr(viewport.offset_y + (y - viewport.min_y) * viewport.scale, span));
    if (color) {
        property("color", string_expr(*color, span));
    }
    property("fontSize", number_expr(font_size * viewport.scale, span));
    property("whiteSpace", string_expr("nowrap", span));
    if (font_family) {
        property("fontFamily", string_expr(*font_family, span));
    }
    if (font_weight) {
        property("fontWeight", std::move(*font_weight));
    }
    if (opacity != 1.0) {
        property("opacity", number_expr(opacity, span));
    }
    JsxAttribute style_attribute;
    style_attribute.name = "style";
    style_attribute.name_span = span;
    style_attribute.span = span;
    style_attribute.kind = JsxAttrKind::Expression;
    style_attribute.expr = std::move(style);
    text->attributes.push_back(std::move(style_attribute));

    JsxAttribute baseline_attribute;
    baseline_attribute.name = "baselineOffset";
    baseline_attribute.name_span = span;
    baseline_attribute.span = span;
    baseline_attribute.kind = JsxAttrKind::Expression;
    baseline_attribute.expr = number_expr(0.0, span);
    text->attributes.push_back(std::move(baseline_attribute));

    auto text_child = std::make_unique<JsxNode>();
    text_child->kind = JsxKind::Text;
    text_child->span = span;
    text_child->text = std::move(content);
    text->children.push_back(std::move(text_child));
    out = std::move(text);
    return true;
}

} // namespace tessera::compiler::jsx::shim
