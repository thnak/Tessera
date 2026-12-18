// SPDX-License-Identifier: MIT

// See svg_rewrite.hpp. The shape geometry is svg_geometry.cpp; the attribute rules are
// svg_attributes.cpp.

#include "svg_attributes.hpp"
#include "svg_defs.hpp"
#include "svg_geometry.hpp"
#include "svg_path_attrs.hpp"
#include "svg_picture.hpp"
#include "svg_rewrite.hpp"
#include "svg_shapes.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kCode = "TESSERA_JSX_SUBSET_SVG";

using Paint = SvgPaint;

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

struct Shape {
    std::string d;
    Paint paint;
};

class SvgRewriter {
public:
    explicit SvgRewriter(DiagnosticSink& sink)
        : sink_(sink) {}

    void jsx(JsxNode& node) {
        if (node.kind == JsxKind::Element && node.tag == "svg") {
            convert_svg(node);
            return;
        }
        if (node.kind == JsxKind::Element && node.tag == "picture") {
            convert_picture(node, sink_);
        }
        for (JsxAttribute& attribute : node.attributes) {
            if (attribute.expr) {
                expr(*attribute.expr);
            }
        }
        for (JsxPtr& child : node.children) {
            if (child) {
                jsx(*child);
            }
        }
        if (node.expr) {
            expr(*node.expr);
        }
    }

    void expr(Expr& value) {
        for (ExprPtr& operand : value.operands) {
            if (operand) {
                expr(*operand);
            }
        }
        for (ObjectProperty& property : value.properties) {
            if (property.value) {
                expr(*property.value);
            }
        }
        if (value.spread_base) {
            expr(*value.spread_base);
        }
        for (ExprPtr& key : value.computed_keys) {
            if (key) {
                expr(*key);
            }
        }
        if (value.jsx) {
            jsx(*value.jsx);
        }
    }

private:
    bool fail(const std::string& message, Span span, const std::string& fix) {
        sink_.error(kCode, message, span, fix);
        return false;
    }

    // A multi-paint svg's Path layers are position:absolute; the View holding them must be a
    // positioned ancestor or their 100% box resolves against the window/viewport instead of the
    // icon (#1159). Inserts `position: relative` first unless the author set a position.
    bool contain_absolute_layers(Expr& style, Span span) {
        if (style.kind != ExprKind::Object || style.spread_base != nullptr ||
            !style.computed_keys.empty()) {
            return fail("the `style` of a multi-paint `<svg>` must be a plain object literal", span,
                        "write style={{ width: 24, height: 24 }}");
        }
        const bool has_position =
            std::ranges::any_of(style.properties, [](const ObjectProperty& property) {
                return property.key == "position";
            });
        if (!has_position) {
            style.properties.insert(
                style.properties.begin(),
                ObjectProperty{"position", false, span, string_expr("relative", span)});
        }
        return true;
    }

    bool collect(const JsxNode& node, const Paint& inherited,
                 const svg::Affine& inherited_transform, std::vector<Shape>& shapes) {
        if (shape_limit_hit_) {
            return false;
        }
        if (node.kind == JsxKind::Text) {
            const bool blank = std::ranges::all_of(
                node.text, [](unsigned char c) { return std::isspace(c) != 0; });
            return blank || fail("text inside an `<svg>` is not supported", node.span,
                                 "remove it; `<text>` has no `Path` form");
        }
        if (node.kind == JsxKind::ExprContainer) {
            return node.expr == nullptr ||
                   fail("a dynamic child of an `<svg>` is not supported", node.span,
                        "write the shapes out; a `Path` is static");
        }
        if (node.kind == JsxKind::Fragment) {
            return collect_children(node, inherited, inherited_transform, shapes);
        }
        if (node.tag == "defs") {
            return true; // definitions are indexed before collecting and never draw directly
        }
        if (node.tag == "g") {
            Paint paint = inherited;
            svg::Affine own;
            const bool ok = check_svg_attributes(node, false, sink_) &&
                            read_svg_paint(node, paint, sink_) &&
                            read_svg_transform(node, own, sink_);
            if (!ok) {
                return false;
            }
            // A group's transform applies to its children after their own (SVG list order).
            return collect_children(node, paint, svg::compose(inherited_transform, own), shapes);
        }
        if (node.tag == "use") {
            Paint paint = inherited;
            svg::Affine own;
            if (!check_svg_attributes(node, false, sink_) || !read_svg_paint(node, paint, sink_) ||
                !read_svg_transform(node, own, sink_)) {
                return false;
            }
            std::string id;
            double x = 0.0;
            double y = 0.0;
            if (!read_svg_use(node, id, x, y, sink_)) {
                return false;
            }
            const auto found = definitions_.find(id);
            if (found == definitions_.end()) {
                return fail("`<use href=\"#" + id + "\">` names no definition in `<defs>`",
                            node.span, "add id=\"" + id + "\" to a shape or group in `<defs>`");
            }
            const JsxNode& target = *found->second;
            if (std::ranges::find(active_uses_, &target) != active_uses_.end()) {
                return fail("`<use href=\"#" + id + "\">` refers to its own definition cyclically",
                            node.span, "remove the cycle from `<defs>`");
            }
            if (use_depth_ >= kMaxSvgUseDepth) {
                return fail("nested `<use>` references exceed " + std::to_string(kMaxSvgUseDepth) +
                                " levels",
                            node.span, "flatten the definitions");
            }
            // `x`/`y` translate inside the use's own transform (SVG's appended translate).
            const svg::Affine translated{1.0, 0.0, 0.0, 1.0, x, y};
            const svg::Affine effective =
                svg::compose(svg::compose(inherited_transform, own), translated);
            active_uses_.push_back(&target);
            ++use_depth_;
            const bool ok = collect(target, paint, effective, shapes);
            --use_depth_;
            active_uses_.pop_back();
            return ok;
        }
        if (!is_svg_shape_tag(node.tag)) {
            return fail("the SVG element `<" + node.tag + ">` is not supported", node.span,
                        "`<svg>` takes path, rect, circle, ellipse, line, polyline, polygon, g, "
                        "`<defs>`/`<use>`; bake anything else into the path data");
        }
        Paint paint = inherited;
        svg::Affine own;
        if (!check_svg_attributes(node, false, sink_) || !read_svg_paint(node, paint, sink_) ||
            !read_svg_transform(node, own, sink_)) {
            return false;
        }
        const std::optional<std::string> d = shape_path(node, sink_);
        if (!d) {
            return false;
        }
        const svg::Affine effective = svg::compose(inherited_transform, own);
        std::string baked = *d;
        if (!effective.is_identity()) {
            baked = svg::bake_transform(*d, effective);
            if (baked.empty()) {
                return fail("the path data of an SVG element cannot be transformed", node.span,
                            "use absolute commands the baker understands");
            }
        }
        if (shapes.size() >= kMaxSvgShapes) {
            shape_limit_hit_ = true;
            return fail("an `<svg>` expands to more than " + std::to_string(kMaxSvgShapes) +
                            " shapes",
                        node.span, "reduce the `<use>` expansion or split the icon");
        }
        shapes.push_back(Shape{std::move(baked), std::move(paint)});
        return true;
    }

    bool collect_children(const JsxNode& node, const Paint& paint, const svg::Affine& transform,
                          std::vector<Shape>& shapes) {
        bool ok = true;
        for (const JsxPtr& child : node.children) {
            if (child && !collect(*child, paint, transform, shapes)) {
                ok = false;
            }
        }
        return ok;
    }

    void convert_svg(JsxNode& svg_node) {
        Paint root;
        svg::Affine root_transform;
        definitions_.clear();
        active_uses_.clear();
        use_depth_ = 0;
        shape_limit_hit_ = false;
        const JsxAttribute* view_box = nullptr;
        const JsxAttribute* width = nullptr;
        const JsxAttribute* height = nullptr;
        bool has_style = false;
        std::vector<JsxAttribute*> keep;
        bool ok = check_svg_attributes(svg_node, true, sink_) &&
                  read_svg_paint(svg_node, root, sink_) &&
                  read_svg_transform(svg_node, root_transform, sink_);
        if (!index_svg_definitions(svg_node, definitions_, sink_)) {
            return; // no definition table: collecting `<use>` would only cascade diagnostics
        }
        for (JsxAttribute& attribute : svg_node.attributes) {
            const std::string name = std::string(attribute.name);
            if (name == "viewBox") {
                view_box = &attribute;
            } else if (name == "width") {
                width = &attribute;
            } else if (name == "height") {
                height = &attribute;
            } else if (name == "xmlns" || name.starts_with("xmlns:") || name == "xmlnsXlink" ||
                       name == "version" || name == "focusable") {
                continue; // SVG-document plumbing with no meaning on a Path
            } else if (!is_svg_paint_attribute(name) && !is_svg_opacity_attribute(name) &&
                       name != "transform") {
                has_style = has_style || name == "style";
                keep.push_back(&attribute);
            }
        }
        std::optional<std::string> box;
        if (view_box != nullptr) {
            box = literal(*view_box);
        }
        std::vector<double> numbers;
        if (!box || !svg::parse_number_list(*box, numbers) || numbers.size() != 4) {
            ok = fail("`<svg>` needs a literal `viewBox` of four numbers", svg_node.span,
                      "add viewBox=\"0 0 24 24\" (the icon's coordinate box)");
        }
        std::vector<Shape> shapes;
        for (JsxPtr& child : svg_node.children) {
            if (child && !collect(*child, root, root_transform, shapes)) {
                ok = false;
            }
        }
        if (ok && shapes.empty()) {
            ok = fail("`<svg>` has no shape", svg_node.span, "add a `<path>` or another shape");
        }
        if (!ok) {
            return;
        }
        // SVG paints black when no fill is given; a Path would paint nothing.
        for (Shape& shape : shapes) {
            shape.paint.try_emplace("fill", "#000000");
        }
        // Consecutive shapes of one paint share a `Path`; a change of paint starts the next one, so
        // the paint order of the source is the stacking order of the leaves.
        std::vector<Shape> groups;
        for (Shape& shape : shapes) {
            if (!groups.empty() && groups.back().paint == shape.paint) {
                groups.back().d += " " + shape.d;
            } else {
                groups.push_back(std::move(shape));
            }
        }
        const Span span = svg_node.span;
        std::optional<JsxAttribute> size;
        if (width != nullptr || height != nullptr) {
            if (has_style) {
                fail("`width`/`height` and `style` cannot both be on an `<svg>`", span,
                     "put the size in the `style` object");
                return;
            }
            auto style = std::make_unique<Expr>();
            style->kind = ExprKind::Object;
            style->span = span;
            style->height = 2;
            for (const auto& [name, attribute] :
                 {std::pair<const char*, const JsxAttribute*>{"width", width},
                  std::pair<const char*, const JsxAttribute*>{"height", height}}) {
                if (attribute == nullptr) {
                    continue;
                }
                const std::optional<std::string> text = literal(*attribute);
                double value = 0.0;
                if (!text || !svg::parse_number(*text, value)) {
                    fail("`" + std::string(name) + "` of `<svg>` must be a plain number",
                         attribute->span, "write a number of dp, or size it with className");
                    return;
                }
                style->properties.push_back(
                    ObjectProperty{name, false, attribute->span, number_expr(value, span)});
            }
            JsxAttribute attribute;
            attribute.name = "style";
            attribute.name_span = span;
            attribute.span = span;
            attribute.kind = JsxAttrKind::Expression;
            attribute.expr = std::move(style);
            size = std::move(attribute);
        }
        const bool has_class = std::ranges::any_of(
            keep, [](const JsxAttribute* attribute) { return attribute->name == "className"; });
        if (groups.size() > 1 && width == nullptr && height == nullptr && !has_style &&
            !has_class) {
            fail("an `<svg>` of several paints needs a size", span,
                 "add width and height, a style or a className: the paint layers fill that box");
            return;
        }
        std::vector<JsxPtr> layers;
        for (const Shape& group : groups) {
            auto layer = std::make_unique<JsxNode>();
            layer->kind = JsxKind::Element;
            layer->span = span;
            layer->tag_span = span;
            layer->tag = "Path";
            layer->self_closing = true;
            layer->height = 1;
            layer->attributes = svg_path_attributes(group.paint, group.d, *box, span);
            layers.push_back(std::move(layer));
        }
        if (layers.size() == 1) {
            // One paint: the svg is the Path, so className, style and the rest stay on it.
            std::vector<JsxAttribute> out = std::move(layers.front()->attributes);
            for (JsxAttribute* attribute : keep) {
                out.push_back(std::move(*attribute));
            }
            if (size) {
                out.push_back(std::move(*size));
            }
            svg_node.tag = "Path";
            svg_node.self_closing = true;
            svg_node.children.clear();
            svg_node.attributes = std::move(out);
            svg_node.height = 1;
            return;
        }
        // Several paints: a `Path` has one, so the svg becomes a `View` holding one `Path` per
        // paint run. Each layer fills the view and the shared viewBox scales them alike.
        for (JsxPtr& layer : layers) {
            layer->attributes.push_back(svg_fill_style(span));
        }
        std::vector<JsxAttribute> out;
        for (JsxAttribute* attribute : keep) {
            out.push_back(std::move(*attribute));
        }
        if (size) {
            out.push_back(std::move(*size));
        }
        JsxAttribute* style_attribute = nullptr;
        for (JsxAttribute& attribute : out) {
            if (attribute.name == "style") {
                style_attribute = &attribute;
                break;
            }
        }
        if (style_attribute == nullptr) {
            auto style = std::make_unique<Expr>();
            style->kind = ExprKind::Object;
            style->span = span;
            style->height = 2;
            if (!contain_absolute_layers(*style, span)) {
                return;
            }
            JsxAttribute attribute;
            attribute.name = "style";
            attribute.name_span = span;
            attribute.span = span;
            attribute.kind = JsxAttrKind::Expression;
            attribute.expr = std::move(style);
            out.push_back(std::move(attribute));
        } else if (style_attribute->expr == nullptr ||
                   !contain_absolute_layers(*style_attribute->expr, span)) {
            return;
        }
        svg_node.tag = "View";
        svg_node.self_closing = false;
        svg_node.children = std::move(layers);
        svg_node.attributes = std::move(out);
        svg_node.height = 2;
    }

    DiagnosticSink& sink_;
    SvgDefinitions definitions_;
    std::vector<const JsxNode*> active_uses_;
    std::size_t use_depth_ = 0;
    bool shape_limit_hit_ = false;
};

} // namespace

void rewrite_svg(Module& module, DiagnosticSink& sink) {
    SvgRewriter rewriter(sink);
    for (ModuleItem& item : module.items) {
        if (item.returned) {
            rewriter.jsx(*item.returned);
        }
        for (Statement& statement : item.body) {
            if (statement.init) {
                rewriter.expr(*statement.init);
            }
        }
        if (item.init) {
            rewriter.expr(*item.init);
        }
    }
}

} // namespace tessera::compiler::jsx::shim
