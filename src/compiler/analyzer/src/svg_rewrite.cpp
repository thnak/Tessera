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

    // `<picture>` folds to its `<img>` (the fallback every picture carries), carrying the sources'
    // responsive candidates where the `Image` encoding can express them.
    //
    // One media-less `<source>` with a `srcSet`, over an `<img src>` fallback, is exactly the
    // existing `srcSet` + `src` shape: the candidates become the `Image`'s `srcSet` (one priority
    // group, all conditional on nothing) and the `<img src>` stays the last fallback. That is the
    // common `<picture>` and it lowers with no new IR. Everything else -- a source `media`
    // condition, a `type`, or several sources (which need one priority group each) -- needs the
    // structured `Image sources={[...]}` prop (#1299), so those keep the `<img>` and the warning.
    void convert_picture(JsxNode& picture) {
        JsxNode* image = nullptr;
        JsxNode* source = nullptr;
        bool more_than_one_group = false;
        for (JsxPtr& child : picture.children) {
            if (child->kind != JsxKind::Element) {
                continue;
            }
            if (child->tag == "img" && image == nullptr) {
                image = child.get();
            } else if (child->tag == "source") {
                if (source != nullptr) {
                    more_than_one_group = true; // a second source is a second priority group
                } else {
                    source = child.get();
                }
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
        // The one source that maps onto the flat `srcSet` form: no `media`, no `type`, and no
        // second source. Its `srcSet` and `sizes` move onto the `<img>`.
        std::string src_set;
        std::string sizes;
        bool foldable = source != nullptr && !more_than_one_group;
        if (foldable) {
            for (const JsxAttribute& attribute : source->attributes) {
                if (attribute.kind != JsxAttrKind::String) {
                    foldable = false; // a dynamic value cannot be copied as a literal
                    break;
                }
                if (attribute.name == "srcSet") {
                    src_set = attribute.string_value;
                } else if (attribute.name == "sizes") {
                    sizes = attribute.string_value;
                } else if (attribute.name == "media" || attribute.name == "type") {
                    foldable = false; // a condition or a format needs a priority group
                } else {
                    foldable = false; // an unknown source attribute: let the Image reject it
                }
            }
            foldable = foldable && !src_set.empty();
        }
        if (!foldable) {
            if (source != nullptr) {
                sink_.report(kPictureCode, Severity::Warning,
                             "`<source>` selection by `media`, `type` or several sources is not "
                             "lowered yet; the `<img>` is used",
                             picture.span, "write the image you want as the `<img src>`");
            }
            JsxNode keep = std::move(*image);
            picture = std::move(keep);
            return;
        }
        // Copy the source's `srcSet`/`sizes` onto the `<img>` (the fallback), which is what the
        // existing `Image` lowering and codegen already accept. An explicit `srcSet` on the `<img>`
        // wins over the source's; an author who wrote both meant the `<img>`'s.
        auto has_attribute = [](const JsxNode& node, std::string_view name) {
            return std::ranges::any_of(node.attributes,
                                       [&](const JsxAttribute& a) { return a.name == name; });
        };
        if (!has_attribute(*image, "srcSet")) {
            image->attributes.push_back(string_attribute("srcSet", src_set, source->span));
        }
        if (!sizes.empty() && !has_attribute(*image, "sizes")) {
            image->attributes.push_back(string_attribute("sizes", sizes, source->span));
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
            layer->attributes = path_attributes(group, *box, span);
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
            layer->attributes.push_back(fill_style(span));
        }
        std::vector<JsxAttribute> out;
        for (JsxAttribute* attribute : keep) {
            out.push_back(std::move(*attribute));
        }
        if (size) {
            out.push_back(std::move(*size));
        }
        svg_node.tag = "View";
        svg_node.self_closing = false;
        svg_node.children = std::move(layers);
        svg_node.attributes = std::move(out);
        svg_node.height = 2;
    }

    // The attributes of one `Path` leaf: data, box and the paint of its run.
    static std::vector<JsxAttribute> path_attributes(const Shape& shape, const std::string& box,
                                                     Span span) {
        std::vector<JsxAttribute> out;
        out.push_back(string_attribute("d", shape.d, span));
        out.push_back(string_attribute("viewBox", box, span));
        for (const std::string_view name : kPaintNames) {
            const auto found = shape.paint.find(std::string(name));
            if (found == shape.paint.end()) {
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
        return out;
    }

    // `style={{ position: "absolute", left: 0, top: 0, width: "100%", height: "100%" }}`.
    static JsxAttribute fill_style(Span span) {
        auto style = std::make_unique<Expr>();
        style->kind = ExprKind::Object;
        style->span = span;
        style->height = 2;
        const auto string_expr = [&](std::string text) {
            auto expr = std::make_unique<Expr>();
            expr->kind = ExprKind::String;
            expr->span = span;
            expr->text = std::move(text);
            return expr;
        };
        style->properties.push_back(
            ObjectProperty{"position", false, span, string_expr("absolute")});
        style->properties.push_back(ObjectProperty{"left", false, span, number_expr(0.0, span)});
        style->properties.push_back(ObjectProperty{"top", false, span, number_expr(0.0, span)});
        style->properties.push_back(ObjectProperty{"width", false, span, string_expr("100%")});
        style->properties.push_back(ObjectProperty{"height", false, span, string_expr("100%")});
        JsxAttribute attribute;
        attribute.name = "style";
        attribute.name_span = span;
        attribute.span = span;
        attribute.kind = JsxAttrKind::Expression;
        attribute.expr = std::move(style);
        return attribute;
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
