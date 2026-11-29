// SPDX-License-Identifier: MIT

// See svg_rewrite.hpp. The shape geometry is svg_geometry.cpp.

#include "svg_geometry.hpp"
#include "svg_rewrite.hpp"
#include "svg_shapes.hpp"

#include <algorithm>
#include <array>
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
constexpr std::string_view kPictureCode = "TESSERA_JSX_PICTURE_SOURCE";

using Paint = std::map<std::string, std::string>;

constexpr std::array<std::string_view, 6> kPaintNames = {
    "fill", "stroke", "strokeWidth", "strokeLinecap", "strokeLinejoin", "fillRule"};

// Attributes a `Path` has no way to carry. Each is named in the diagnostic.
constexpr std::array<std::string_view, 15> kUnsupportedAttrs = {"transform",
                                                                "opacity",
                                                                "fillOpacity",
                                                                "strokeOpacity",
                                                                "strokeDasharray",
                                                                "strokeDashoffset",
                                                                "strokeMiterlimit",
                                                                "clipPath",
                                                                "clipRule",
                                                                "mask",
                                                                "filter",
                                                                "vectorEffect",
                                                                "preserveAspectRatio",
                                                                "pathLength",
                                                                "markerEnd"};

constexpr std::array<std::string_view, 7> kShapeTags = {"path", "rect",     "circle", "ellipse",
                                                        "line", "polyline", "polygon"};

bool is_one_of(std::string_view name, const auto& names) {
    return std::ranges::find(names, name) != names.end();
}

JsxAttribute string_attribute(std::string name, std::string value, Span span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::String;
    attribute.string_value = std::move(value);
    return attribute;
}

ExprPtr number_expr(double value, Span span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Number;
    expr->span = span;
    expr->number = value;
    expr->text = svg::format_number(value);
    return expr;
}

JsxAttribute number_attribute(std::string name, double value, Span span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::Expression;
    attribute.expr = number_expr(value, span);
    return attribute;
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
            convert_picture(node);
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
        if (value.jsx) {
            jsx(*value.jsx);
        }
    }

private:
    bool fail(const std::string& message, Span span, const std::string& fix) {
        sink_.error(kCode, message, span, fix);
        return false;
    }

    // `<picture>` keeps its `img`: the fallback every picture carries. Source selection by media
    // query or type has no Image form yet, so the sources are dropped with a warning.
    void convert_picture(JsxNode& picture) {
        JsxNode* image = nullptr;
        bool dropped = false;
        for (JsxPtr& child : picture.children) {
            if (child->kind != JsxKind::Element) {
                continue;
            }
            if (child->tag == "img" && image == nullptr) {
                image = child.get();
            } else if (child->tag == "source") {
                dropped = true;
            } else {
                sink_.error(kCode, "`<picture>` holds only `<source>` and one `<img>`", child->span,
                            "keep the `<img>` fallback and remove `<" + child->tag + ">`");
                return;
            }
        }
        if (image == nullptr) {
            sink_.error(kCode, "`<picture>` needs an `<img>` fallback", picture.span,
                        "add `<img src alt />` inside the picture");
            return;
        }
        if (dropped) {
            sink_.report(kPictureCode, Severity::Warning,
                         "`<source>` selection is not implemented; the `<img>` is used",
                         picture.span, "write the image you want as the `<img src>`");
        }
        JsxNode keep = std::move(*image);
        picture = std::move(keep);
    }

    bool read_paint(const JsxNode& node, Paint& paint) {
        bool ok = true;
        for (const JsxAttribute& attribute : node.attributes) {
            const std::string name = std::string(attribute.name);
            if (!is_one_of(name, kPaintNames)) {
                continue;
            }
            const std::optional<std::string> value = literal(attribute);
            if (!value) {
                ok = fail("`" + attribute.name + "` of an SVG element must be a literal",
                          attribute.span, "write the value as a string or number literal");
                continue;
            }
            if (value->starts_with("url(")) {
                ok = fail("an SVG paint server (`" + *value + "`) is not supported", attribute.span,
                          "use a color; gradients are not available on `Path`");
                continue;
            }
            if (name == "strokeWidth") {
                double width = 0.0;
                if (!svg::parse_number(*value, width)) {
                    ok = fail("`strokeWidth` must be a plain number", attribute.span,
                              "write a number without a unit");
                    continue;
                }
                paint[name] = svg::format_number(width);
            } else {
                paint[name] = *value;
            }
        }
        return ok;
    }

    bool check_attributes(const JsxNode& node, bool allow_all) {
        bool ok = true;
        for (const JsxAttribute& attribute : node.attributes) {
            const std::string name = std::string(attribute.name);
            if (attribute.kind == JsxAttrKind::Spread) {
                ok = fail("an attribute spread on an SVG element is not supported", attribute.span,
                          "write the attributes out");
            } else if (is_one_of(name, kUnsupportedAttrs)) {
                ok = fail(
                    "the SVG attribute `" + attribute.name + "` is not supported", attribute.span,
                    "`Path` carries fill, stroke and the geometry only; bake the effect into the "
                    "path data");
            } else if (!allow_all && !is_one_of(name, kPaintNames) && name != "id" &&
                       name != "key" && !is_geometry_attribute(node.tag, name)) {
                ok = fail("the attribute `" + attribute.name + "` of `<" + node.tag +
                              ">` is not supported",
                          attribute.span, "move it to the `<svg>` element or remove it");
            }
        }
        return ok;
    }

    bool collect(JsxNode& node, const Paint& inherited, std::vector<Shape>& shapes) {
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
            return collect_children(node, inherited, shapes);
        }
        if (node.tag == "g") {
            Paint paint = inherited;
            const bool ok = check_attributes(node, false) && read_paint(node, paint);
            return ok && collect_children(node, paint, shapes);
        }
        if (!is_one_of(node.tag, kShapeTags)) {
            return fail("the SVG element `<" + node.tag + ">` is not supported", node.span,
                        "`<svg>` takes path, rect, circle, ellipse, line, polyline, polygon and g; "
                        "bake anything else into the path data");
        }
        Paint paint = inherited;
        if (!check_attributes(node, false) || !read_paint(node, paint)) {
            return false;
        }
        const std::optional<std::string> d = shape_path(node, sink_);
        if (!d) {
            return false;
        }
        shapes.push_back(Shape{*d, std::move(paint)});
        return true;
    }

    bool collect_children(JsxNode& node, const Paint& paint, std::vector<Shape>& shapes) {
        bool ok = true;
        for (JsxPtr& child : node.children) {
            if (child && !collect(*child, paint, shapes)) {
                ok = false;
            }
        }
        return ok;
    }

    void convert_svg(JsxNode& svg_node) {
        Paint root;
        const JsxAttribute* view_box = nullptr;
        const JsxAttribute* width = nullptr;
        const JsxAttribute* height = nullptr;
        bool has_style = false;
        std::vector<JsxAttribute*> keep;
        bool ok = check_attributes(svg_node, true) && read_paint(svg_node, root);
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
            } else if (!is_one_of(name, kPaintNames)) {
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
            if (child && !collect(*child, root, shapes)) {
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
        std::string d = shapes.front().d;
        for (std::size_t i = 1; i < shapes.size(); ++i) {
            if (shapes[i].paint != shapes.front().paint) {
                fail("the shapes of this `<svg>` have different fill or stroke", svg_node.span,
                     "a `Path` has one paint: write one `<svg>` per paint");
                return;
            }
            d += " " + shapes[i].d;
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
        std::vector<JsxAttribute> out;
        out.push_back(string_attribute("d", std::move(d), span));
        out.push_back(string_attribute("viewBox", *box, span));
        for (const std::string_view name : kPaintNames) {
            const auto found = shapes.front().paint.find(std::string(name));
            if (found == shapes.front().paint.end()) {
                continue;
            }
            if (name == "strokeWidth") {
                double value = 0.0;
                svg::parse_number(found->second, value);
                out.push_back(number_attribute("strokeWidth", value, span));
            } else {
                out.push_back(string_attribute(std::string(name), found->second, span));
            }
        }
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
    }

    DiagnosticSink& sink_;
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
