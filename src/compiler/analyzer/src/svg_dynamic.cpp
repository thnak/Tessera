// SPDX-License-Identifier: MIT

// See svg_dynamic.hpp.

#include "hook_expansion_internal.hpp"
#include "svg_attributes.hpp"
#include "svg_dynamic.hpp"
#include "svg_shapes.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

bool fail(const SvgDynamicContext& context, const std::string& message, Span span,
          const std::string& fix) {
    context.sink.error("TESSERA_JSX_SUBSET_SVG", message, span, fix);
    return false;
}

const JsxAttribute* attribute_of(const JsxNode& node, std::string_view name) {
    const auto found = std::ranges::find(node.attributes, name, &JsxAttribute::name);
    return found == node.attributes.end() ? nullptr : &*found;
}

JsxAttribute expression_attribute(std::string name, ExprPtr value, Span span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::Expression;
    attribute.expr = std::move(value);
    return attribute;
}

// The path data of a `<circle>` at a computed centre: a template string of a move to (cx, cy) and
// four relative cubics. The runtime path parser takes no arc, so `r` has to be a literal.
ExprPtr circle_path(const JsxNode& node, const SvgDynamicContext& context) {
    const JsxAttribute* radius = attribute_of(node, "r");
    const std::optional<std::string> radius_text = radius ? literal(*radius) : std::nullopt;
    double r = 0.0;
    if (!radius_text || !svg::parse_number(*radius_text, r)) {
        fail(context, "a mapped `<circle>` needs a literal `r`", node.span,
             "write r={4}; only `cx` and `cy` may be computed");
        return nullptr;
    }
    auto path = std::make_unique<Expr>();
    path->kind = ExprKind::Template;
    path->span = node.span;
    std::string before = "M";
    for (const std::string_view name : {"cx", "cy"}) {
        const JsxAttribute* attribute = attribute_of(node, name);
        ExprPtr value;
        if (attribute == nullptr) {
            value = svg_number_expr(0.0, node.span); // SVG's own default
        } else if (attribute->expr) {
            value = internal::clone_expr(*attribute->expr);
        } else {
            value = svg_string_expr(attribute->string_value, attribute->span);
        }
        path->template_strings.push_back(std::move(before));
        path->height = std::max(path->height, value->height + 1);
        path->operands.push_back(std::move(value));
        before = " ";
    }
    // The distance of a cubic's control point from its end for a quarter circle.
    const double k = r * 0.5522847498;
    const auto n = [](double value) { return svg::format_number(value); };
    const auto curve = [&](double x1, double y1, double x2, double y2, double x, double y) {
        return "c" + n(x1) + " " + n(y1) + " " + n(x2) + " " + n(y2) + " " + n(x) + " " + n(y);
    };
    path->template_strings.push_back("m" + n(-r) + " 0" + curve(0, -k, r - k, -r, r, -r) +
                                     curve(k, 0, r, r - k, r, r) + curve(0, k, k - r, r, -r, r) +
                                     curve(-k, 0, -r, k - r, -r, -r) + "z");
    return path;
}

// Rewrites one element of the child to a `Path` layer.
bool rewrite_element(JsxNode& node, const SvgDynamicContext& context) {
    if (node.kind != JsxKind::Element || !is_svg_shape_tag(node.tag)) {
        return fail(context, "a mapped or conditional child of an `<svg>` must be one shape",
                    node.span, "return a `<path>` or a `<circle>`; put a `<g>` around the list");
    }
    // A class may be computed here: the element is a `Path` of its own.
    const JsxAttribute* class_name = attribute_of(node, "className");
    const bool computed_class = class_name != nullptr && !literal(*class_name);
    SvgPaint paint = context.paint;
    svg::Affine own;
    std::vector<JsxAttribute> extra;
    bool ok = check_svg_attributes(node, false, context.sink) &&
              read_svg_paint(node, context.gradients, paint, context.sink) &&
              read_svg_transform(node, own, context.sink) &&
              (computed_class || read_svg_class(node, paint, context.sink)) &&
              read_svg_own(node, paint, extra, context.sink);
    if (!ok) {
        return false;
    }
    const svg::Affine effective = svg::compose(context.transform, own);
    const JsxAttribute* d = attribute_of(node, "d");
    const bool computed_d = node.tag == "path" && d != nullptr && d->expr && !literal(*d);
    const bool computed_circle =
        node.tag == "circle" && std::ranges::any_of(std::array{"cx", "cy", "r"}, [&](auto name) {
            const JsxAttribute* attribute = attribute_of(node, name);
            return attribute != nullptr && !literal(*attribute);
        });
    std::string baked;
    ExprPtr computed;
    if (computed_d || computed_circle) {
        if (!effective.is_identity()) {
            return fail(context, "a `transform` cannot apply to a computed shape", node.span,
                        "apply the transform to the values, or write the shape literally");
        }
        computed = computed_d ? internal::clone_expr(*d->expr) : circle_path(node, context);
        if (!computed) {
            return false;
        }
    } else {
        const std::optional<std::string> literal_d = shape_path(node, context.sink);
        if (!literal_d) {
            return false;
        }
        baked = effective.is_identity() ? *literal_d : svg::bake_transform(*literal_d, effective);
        if (baked.empty() && !literal_d->empty()) {
            return fail(context, "the path data of an SVG element cannot be transformed", node.span,
                        "use absolute commands the baker understands");
        }
    }
    if (!paint.contains("fill") && !paint.contains("fillGradient")) {
        paint.emplace("fill", "#000000");
    }
    std::vector<JsxAttribute> out = svg_path_attributes(paint, baked, context.view_box, node.span);
    if (computed) {
        const auto data = std::ranges::find(out, "d", &JsxAttribute::name);
        *data = expression_attribute("d", std::move(computed), node.span);
    }
    std::ranges::move(extra, std::back_inserter(out));
    for (JsxAttribute& attribute : node.attributes) {
        if (attribute.name == "key" || attribute.name == "id" ||
            (computed_class && attribute.name == "className")) {
            out.push_back(std::move(attribute));
        }
    }
    out.push_back(svg_fill_style(node.span));
    node.tag = "Path";
    node.self_closing = true;
    node.children.clear();
    node.attributes = std::move(out);
    return true;
}

bool is_nothing(const Expr& expr) {
    return expr.kind == ExprKind::Null || (expr.kind == ExprKind::Boolean && !expr.boolean);
}

bool is_element(const Expr* expr) {
    return expr != nullptr && expr->kind == ExprKind::Jsx && expr->jsx != nullptr;
}

// One arm of a conditional: an element, nothing, or a further conditional.
bool rewrite_arm(Expr& arm, const SvgDynamicContext& context) {
    if (is_element(&arm)) {
        return rewrite_element(*arm.jsx, context);
    }
    if (is_nothing(arm)) {
        return true;
    }
    if (arm.kind == ExprKind::Conditional && arm.operands.size() == 3 && arm.operands[1] &&
        arm.operands[2]) {
        return rewrite_arm(*arm.operands[1], context) && rewrite_arm(*arm.operands[2], context);
    }
    if (arm.kind == ExprKind::Binary && arm.text == "&&" && arm.operands.size() == 2 &&
        is_element(arm.operands[1].get())) {
        return rewrite_element(*arm.operands[1]->jsx, context);
    }
    return fail(context, "this dynamic child of an `<svg>` is not supported", arm.span,
                "use `list.map(x => <path key={...} />)` or `cond && <path />`");
}

} // namespace

bool rewrite_svg_dynamic_child(Expr& child, const SvgDynamicContext& context) {
    if (child.kind == ExprKind::Call && child.operands.size() == 2 && child.operands[0] &&
        child.operands[0]->kind == ExprKind::Member && child.operands[0]->text == "map" &&
        child.operands[1] && child.operands[1]->kind == ExprKind::Arrow &&
        !child.operands[1]->arrow_block_body && child.operands[1]->operands.size() == 1 &&
        is_element(child.operands[1]->operands[0].get())) {
        return rewrite_element(*child.operands[1]->operands[0]->jsx, context);
    }
    return rewrite_arm(child, context);
}

} // namespace tessera::compiler::jsx::shim
