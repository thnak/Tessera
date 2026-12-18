// SPDX-License-Identifier: MIT

// See svg_defs.hpp. The `<defs>` indexing and `<use>` reference parsing of the `<svg>` rewrite.

#include "svg_defs.hpp"
#include "svg_geometry.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kCode = "TESSERA_JSX_SUBSET_SVG";

bool fail(DiagnosticSink& sink, const std::string& message, Span span, const std::string& fix) {
    sink.error(kCode, message, span, fix);
    return false;
}

bool blank_text(const JsxNode& node) {
    return std::ranges::all_of(node.text, [](unsigned char c) { return std::isspace(c) != 0; });
}

bool index_definition_node(const JsxNode& node, SvgDefinitions& definitions, DiagnosticSink& sink) {
    if (node.kind == JsxKind::Text) {
        return blank_text(node) || fail(sink, "text inside an `<svg>` is not supported", node.span,
                                        "remove it; `<text>` has no `Path` form");
    }
    if (node.kind == JsxKind::ExprContainer) {
        return node.expr == nullptr || fail(sink, "a dynamic child of an `<svg>` is not supported",
                                            node.span, "write the shapes out; a `Path` is static");
    }
    if (node.kind == JsxKind::Fragment) {
        for (const JsxPtr& child : node.children) {
            if (child && !index_definition_node(*child, definitions, sink)) {
                return false;
            }
        }
        return true;
    }
    if (node.kind != JsxKind::Element) {
        return true;
    }
    const std::string& tag = node.tag;
    if (tag == "defs") {
        return fail(sink, "a nested `<defs>` is not supported", node.span,
                    "keep one `<defs>` inside the `<svg>`");
    }
    // Gradient definitions are indexed and resolved by `index_svg_gradients` (svg_gradients.cpp);
    // their `<stop>` children are not `<defs>` shapes and are skipped here.
    if (tag == "linearGradient" || tag == "radialGradient") {
        return true;
    }
    if (!is_svg_shape_tag(tag) && tag != "g" && tag != "use") {
        return fail(sink, "the SVG element `<" + tag + ">` is not supported", node.span,
                    "`<defs>` holds shapes, groups, `<use>` and gradients");
    }
    for (const JsxAttribute& attribute : node.attributes) {
        if (attribute.name != "id" || attribute.kind == JsxAttrKind::Spread) {
            continue;
        }
        const std::optional<std::string> value = literal(attribute);
        if (!value || value->empty()) {
            return fail(sink, "`id` on an SVG element must be a non-empty string literal",
                        attribute.span, "write id=\"name\"");
        }
        if (definitions.contains(*value)) {
            return fail(sink, "duplicate SVG id `" + *value + "` in `<defs>`", node.span,
                        "give each definition a unique id");
        }
        definitions.emplace(*value, &node);
        break;
    }
    if (tag != "g") {
        return true;
    }
    for (const JsxPtr& child : node.children) {
        if (child && !index_definition_node(*child, definitions, sink)) {
            return false;
        }
    }
    return true;
}

} // namespace

bool index_svg_definitions(const JsxNode& svg_root, SvgDefinitions& definitions,
                           DiagnosticSink& sink) {
    if (svg_root.kind == JsxKind::Element && svg_root.tag == "defs") {
        for (const JsxAttribute& attribute : svg_root.attributes) {
            if (attribute.kind == JsxAttrKind::Spread) {
                return fail(sink, "an attribute spread on an SVG element is not supported",
                            attribute.span, "write the attributes out");
            }
            if (attribute.name != "key" && attribute.name != "id") {
                return fail(sink, "`<defs>` takes only `key` and `id`", attribute.span,
                            "move paint, transform and geometry to its definitions");
            }
        }
        for (const JsxPtr& child : svg_root.children) {
            if (child && !index_definition_node(*child, definitions, sink)) {
                return false;
            }
        }
        return true;
    }
    if (svg_root.kind == JsxKind::Element || svg_root.kind == JsxKind::Fragment) {
        for (const JsxPtr& child : svg_root.children) {
            if (child && !index_svg_definitions(*child, definitions, sink)) {
                return false;
            }
        }
    }
    return true;
}

bool read_svg_use(const JsxNode& node, std::string& id, double& x, double& y,
                  DiagnosticSink& sink) {
    const JsxAttribute* href = nullptr;
    for (const JsxAttribute& attribute : node.attributes) {
        if (attribute.name != "href" && attribute.name != "xlinkHref") {
            continue;
        }
        if (href != nullptr) {
            return fail(sink, "a `<use>` takes one of `href` or `xlinkHref`, not both",
                        attribute.span, "keep `href`");
        }
        href = &attribute;
    }
    if (href == nullptr) {
        return fail(sink, "`<use>` needs a literal `href` naming a `#id` in `<defs>`", node.span,
                    "write href=\"#name\"");
    }
    const std::optional<std::string> value = literal(*href);
    if (!value || !value->starts_with('#') || value->size() < 2) {
        return fail(sink, "`<use>` needs a literal `href` of the form `#id`", href->span,
                    "write href=\"#name\" naming a definition in `<defs>`");
    }
    id = value->substr(1);
    for (const JsxAttribute& attribute : node.attributes) {
        if (attribute.name != "x" && attribute.name != "y") {
            continue;
        }
        const std::optional<std::string> text = literal(attribute);
        double number = 0.0;
        if (!text || !svg::parse_number(*text, number)) {
            return fail(sink,
                        "`" + std::string(attribute.name) + "` of `<use>` must be a plain number",
                        attribute.span, "write a number without a unit");
        }
        (attribute.name == "x" ? x : y) = number;
    }
    return true;
}

} // namespace tessera::compiler::jsx::shim
