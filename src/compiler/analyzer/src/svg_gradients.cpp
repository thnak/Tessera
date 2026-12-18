// SPDX-License-Identifier: MIT

// See svg_gradients.hpp. Paint-server gradients for the `<svg>` rewrite (issue #1159).

#include "svg_gradient_parse.hpp"
#include "svg_gradients.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

using namespace svg_gradient_detail;

bool convert_resolved(const NodeData& data, const std::string& id, SvgGradients& gradients,
                      DiagnosticSink& sink, Span span) {
    svg_gradient::Gradient gradient;
    gradient.kind = data.linear ? svg_gradient::Kind::linear : svg_gradient::Kind::radial;
    gradient.units = data.has_units ? data.units : svg_gradient::Units::object_bounding_box;
    gradient.spread = data.has_spread ? data.spread : svg_gradient::Spread::pad;
    gradient.transform = data.has_transform ? data.transform : svg_gradient::Transform{};
    const bool bbox = gradient.units == svg_gradient::Units::object_bounding_box;
    if (data.linear) {
        static constexpr double kBbox[4] = {0.0, 0.0, 1.0, 0.0};
        static constexpr const char* kNames[4] = {"x1", "y1", "x2", "y2"};
        for (std::size_t i = 0; i < 4U; ++i) {
            if (data.coords[i].has_value()) {
                if (!parse_coordinate(*data.coords[i], gradient.coords[i], sink, span, kNames[i])) {
                    return false;
                }
            } else if (bbox) {
                gradient.coords[i] = kBbox[i];
            } else if (i == 2U) {
                return fail(sink, "a `userSpaceOnUse` linear gradient needs a literal `x2`", span,
                            "write x2 as a plain number (percentages are unsupported)");
            } else {
                gradient.coords[i] = 0.0;
            }
        }
    } else {
        static constexpr const char* kNames[6] = {"cx", "cy", "r", "fx", "fy", "fr"};
        for (std::size_t i = 0; i < 3U; ++i) {
            if (data.coords[i].has_value()) {
                if (!parse_coordinate(*data.coords[i], gradient.coords[i], sink, span, kNames[i])) {
                    return false;
                }
            } else if (bbox) {
                gradient.coords[i] = 0.5;
            } else {
                return fail(sink,
                            "a `userSpaceOnUse` radial gradient needs literal `cx`, `cy` and `r`",
                            span, "write plain numbers (percentages are unsupported)");
            }
        }
        // fx/fy default to the resolved centre; fr defaults to zero.
        for (std::size_t i = 3U; i < 6U; ++i) {
            if (data.coords[i].has_value()) {
                if (!parse_coordinate(*data.coords[i], gradient.coords[i], sink, span, kNames[i])) {
                    return false;
                }
            } else {
                gradient.coords[i] = i == 5U ? 0.0 : gradient.coords[i - 3U];
            }
        }
        if (gradient.coords[2] < 0.0 || gradient.coords[5] < 0.0) {
            return fail(sink, "a radial gradient radius cannot be negative", span,
                        "write a non-negative radius");
        }
    }
    if (!data.has_stops || data.stops.empty()) {
        return fail(sink, "the gradient `#" + id + "` has no `<stop>`", span,
                    "add at least one `<stop offset=\"0\" stopColor=\"#000000\" />`");
    }
    gradient.stops = data.stops;
    gradients.emplace(id, std::move(gradient));
    return true;
}

struct Resolver {
    const std::map<std::string, const JsxNode*>& nodes;
    SvgGradients& gradients;
    DiagnosticSink& sink;
    std::map<std::string, NodeData> parsed;
    std::vector<std::string> active;

    bool parse(const std::string& id, const JsxNode& node) {
        if (parsed.contains(id)) {
            return true;
        }
        if (std::ranges::find(active, id) != active.end()) {
            return fail(sink, "gradient `href` inheritance of `#" + id + "` is cyclic", node.span,
                        "remove the cycle from `<defs>`");
        }
        if (active.size() >= kMaxSvgGradientHrefDepth) {
            return fail(sink,
                        "gradient `href` inheritance exceeds " +
                            std::to_string(kMaxSvgGradientHrefDepth) + " levels",
                        node.span, "flatten the gradient href chain");
        }
        NodeData own;
        if (!parse_gradient_node(node, own, sink)) {
            return false;
        }
        active.push_back(id);
        NodeData merged = own;
        if (own.href.has_value()) {
            const auto target = nodes.find(*own.href);
            if (target == nodes.end()) {
                active.pop_back();
                return fail(sink, "gradient `href=\"#" + *own.href + "\"` names no gradient",
                            node.span, "add id=\"" + *own.href + "\" to a gradient in `<defs>`");
            }
            if (is_radial(target->second->tag) == own.linear) {
                active.pop_back();
                return fail(
                    sink, "gradient `href` must reference a gradient of the same kind", node.span,
                    "reference a " + std::string(own.linear ? "linearGradient" : "radialGradient"));
            }
            if (!parse(*own.href, *target->second)) {
                active.pop_back();
                return false;
            }
            NodeData base = parsed.at(*own.href);
            if (!own.has_units && base.has_units) {
                merged.units = base.units;
                merged.has_units = true;
            }
            if (!own.has_spread && base.has_spread) {
                merged.spread = base.spread;
                merged.has_spread = true;
            }
            if (!own.has_transform && base.has_transform) {
                merged.transform = base.transform;
                merged.has_transform = true;
            }
            for (std::size_t i = 0; i < 6U; ++i) {
                if (!merged.coords[i].has_value() && base.coords[i].has_value()) {
                    merged.coords[i] = base.coords[i];
                }
            }
            if (!merged.has_stops && base.has_stops) {
                merged.stops = base.stops;
                merged.has_stops = true;
            }
        }
        active.pop_back();
        parsed.emplace(id, std::move(merged));
        return true;
    }
};

bool index_defs_gradients(const JsxNode& root, const SvgDefinitions& definitions,
                          std::map<std::string, const JsxNode*>& nodes, DiagnosticSink& sink) {
    if (root.kind == JsxKind::Element && root.tag == "defs") {
        for (const JsxPtr& child : root.children) {
            if (child == nullptr || child->kind != JsxKind::Element ||
                !is_gradient_tag(child->tag)) {
                continue;
            }
            std::string id;
            bool found_id = false;
            for (const JsxAttribute& attribute : child->attributes) {
                if (attribute.name != "id") {
                    continue;
                }
                if (attribute.kind == JsxAttrKind::Spread) {
                    continue;
                }
                const std::optional<std::string> value = literal(attribute);
                if (!value || value->empty()) {
                    return fail(sink,
                                "`id` of `<" + child->tag + ">` must be a non-empty string literal",
                                attribute.span, "write id=\"name\"");
                }
                id = *value;
                found_id = true;
                break;
            }
            if (!found_id) {
                return fail(sink, "`<" + child->tag + ">` needs a literal `id`", child->span,
                            "write id=\"name\" so fill/stroke can reference it");
            }
            if (definitions.contains(id) || nodes.contains(id)) {
                return fail(sink, "duplicate SVG id `" + id + "` in `<defs>`", child->span,
                            "give each definition a unique id");
            }
            if (nodes.size() >= kMaxSvgGradients) {
                return fail(sink,
                            "an `<svg>` defines more than " + std::to_string(kMaxSvgGradients) +
                                " gradients",
                            child->span, "split the icon or reuse gradients");
            }
            nodes.emplace(id, child.get());
        }
        return true;
    }
    if (root.kind == JsxKind::Element || root.kind == JsxKind::Fragment) {
        for (const JsxPtr& child : root.children) {
            if (child != nullptr && !index_defs_gradients(*child, definitions, nodes, sink)) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

bool is_svg_paint_url(std::string_view text) {
    if (text.size() < 7 || !text.starts_with("url(") || !text.ends_with(')')) {
        return false;
    }
    const std::string_view inner = trim(text.substr(4, text.size() - 5));
    if (inner.size() < 2 || inner[0] != '#') {
        return false;
    }
    return std::ranges::none_of(inner.substr(1), [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ')' || c == '(' || c == '#';
    });
}

bool index_svg_gradients(const JsxNode& svg_root, const SvgDefinitions& definitions,
                         SvgGradients& gradients, DiagnosticSink& sink) {
    std::map<std::string, const JsxNode*> nodes;
    if (!index_defs_gradients(svg_root, definitions, nodes, sink)) {
        return false;
    }
    Resolver resolver{nodes, gradients, sink, {}, {}};
    for (const auto& [id, node] : nodes) {
        if (!resolver.parse(id, *node)) {
            return false;
        }
    }
    gradients.clear();
    for (const auto& [id, data] : resolver.parsed) {
        const JsxNode* node = nodes.at(id);
        if (!convert_resolved(data, id, gradients, sink, node->span)) {
            return false;
        }
    }
    return true;
}

bool resolve_svg_paint_value(std::string_view attribute, const std::string& value,
                             const SvgGradients& gradients, bool& is_gradient, std::string& out,
                             Span span, DiagnosticSink& sink) {
    is_gradient = false;
    if (value.find("url(") == std::string::npos) {
        out = value;
        return true;
    }
    if (!is_svg_paint_url(value)) {
        return fail(sink, "an SVG paint server (`" + value + "`) is not supported", span,
                    "reference a gradient in `<defs>` as url(#id), or use a colour");
    }
    const std::string_view inner = trim(std::string_view(value).substr(4, value.size() - 5));
    const std::string id(inner.substr(1));
    const auto found = gradients.find(id);
    if (found == gradients.end()) {
        return fail(sink,
                    "`" + std::string(attribute) + "=\"url(#" + id +
                        ")\"` names no gradient in `<defs>`",
                    span, "add a linearGradient or radialGradient with id=\"" + id + "\"");
    }
    out = svg_gradient::format(found->second);
    is_gradient = true;
    return true;
}

} // namespace tessera::compiler::jsx::shim
