// SPDX-License-Identifier: MIT

// Attribute and `<stop>` parsing for SVG paint-server gradients (issue #1159).

#include "svg_geometry.hpp"
#include "svg_gradient_parse.hpp"
#include "svg_shapes.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim::svg_gradient_detail {
namespace {

bool blank_text(const JsxNode& node) {
    return std::ranges::all_of(node.text, [](unsigned char c) { return std::isspace(c) != 0; });
}

bool parse_hex_color(std::string_view text, std::uint8_t& r, std::uint8_t& g, std::uint8_t& b) {
    if (text.size() != 4 && text.size() != 7) {
        return false;
    }
    const auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        if (c >= 'A' && c <= 'F') {
            return c - 'A' + 10;
        }
        return -1;
    };
    if (text[0] != '#' || digit(text[1]) < 0) {
        return false;
    }
    const int a = digit(text[1]);
    if (text.size() == 4) {
        if (digit(text[2]) < 0 || digit(text[3]) < 0) {
            return false;
        }
        r = static_cast<std::uint8_t>(a * 17);
        g = static_cast<std::uint8_t>(digit(text[2]) * 17);
        b = static_cast<std::uint8_t>(digit(text[3]) * 17);
        return true;
    }
    const int b1 = digit(text[2]);
    const int c1 = digit(text[3]);
    const int d1 = digit(text[4]);
    const int e1 = digit(text[5]);
    const int f1 = digit(text[6]);
    if (b1 < 0 || c1 < 0 || d1 < 0 || e1 < 0 || f1 < 0) {
        return false;
    }
    r = static_cast<std::uint8_t>((a << 4) | b1);
    g = static_cast<std::uint8_t>((c1 << 4) | d1);
    b = static_cast<std::uint8_t>((e1 << 4) | f1);
    return true;
}

constexpr std::array<std::string_view, 6> kRadialCoordinateNames = {"cx", "cy", "r",
                                                                    "fx", "fy", "fr"};

// Maps an attribute name of a linear/radial gradient to its coordinate slot, or -1.
int coordinate_slot(bool linear, std::string_view name) {
    if (linear) {
        static constexpr std::array<std::string_view, 4> kLinear = {"x1", "y1", "x2", "y2"};
        for (std::size_t i = 0; i < kLinear.size(); ++i) {
            if (name == kLinear[i]) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
    for (std::size_t i = 0; i < kRadialCoordinateNames.size(); ++i) {
        if (name == kRadialCoordinateNames[i]) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool read_stop(const JsxNode& node, svg_gradient::Stop& stop, DiagnosticSink& sink) {
    stop = svg_gradient::Stop{};
    stop.a = 255;
    for (const JsxAttribute& attribute : node.attributes) {
        const std::string name = std::string(attribute.name);
        if (name != "offset" && name != "stopColor" && name != "stopOpacity") {
            if (attribute.kind == JsxAttrKind::Spread) {
                return fail(sink, "an attribute spread on `<stop>` is not supported",
                            attribute.span, "write the stop attributes out");
            }
            return fail(sink, "the attribute `" + name + "` of `<stop>` is not supported",
                        attribute.span,
                        "`<stop>` takes offset, stopColor and stopOpacity; use hex colours");
        }
        const std::optional<std::string> value = literal(attribute);
        if (!value) {
            return fail(sink, "`" + name + "` of `<stop>` must be a literal", attribute.span,
                        "write the value as a string or number literal");
        }
        if (name == "offset") {
            std::string_view text = trim(*value);
            double number = 0.0;
            const bool percent = text.ends_with('%');
            if (percent) {
                text.remove_suffix(1);
            }
            if (!svg::parse_number(text, number)) {
                return fail(sink, "`offset` of `<stop>` must be a plain number or percentage",
                            attribute.span, "write offset=\"0\" or offset=\"100%\"");
            }
            if (percent) {
                number /= 100.0;
            }
            if (number < 0.0 || number > 1.0) {
                return fail(sink, "`offset` of `<stop>` must be between 0 and 1 (0% and 100%)",
                            attribute.span, "keep offsets inside the gradient");
            }
            stop.offset = number;
        } else if (name == "stopColor") {
            std::uint8_t r = 0;
            std::uint8_t g = 0;
            std::uint8_t b = 0;
            if (!parse_hex_color(trim(*value), r, g, b)) {
                return fail(sink,
                            "`stopColor` of `<stop>` is `" + *value +
                                "`; only #rgb and #rrggbb hex colours are supported",
                            attribute.span, "write stopColor=\"#336699\"");
            }
            stop.r = r;
            stop.g = g;
            stop.b = b;
        } else {
            double number = 0.0;
            if (!svg::parse_number(*value, number)) {
                return fail(sink, "`stopOpacity` of `<stop>` must be a plain number",
                            attribute.span, "write a number between 0 and 1");
            }
            number = std::clamp(number, 0.0, 1.0);
            stop.a = static_cast<std::uint8_t>(std::lround(number * 255.0));
        }
    }
    for (const JsxPtr& child : node.children) {
        if (child == nullptr) {
            continue;
        }
        if (child->kind == JsxKind::Text && blank_text(*child)) {
            continue;
        }
        return fail(sink, "`<stop>` accepts no children or text", child->span,
                    "write `<stop offset=\"0\" stopColor=\"#000000\" />`");
    }
    return true;
}

} // namespace

bool parse_gradient_node(const JsxNode& node, NodeData& out, DiagnosticSink& sink) {
    out = NodeData{};
    out.linear = !is_radial(node.tag);
    const bool linear = out.linear;
    bool has_href = false;
    for (const JsxAttribute& attribute : node.attributes) {
        const std::string name = std::string(attribute.name);
        if (attribute.kind == JsxAttrKind::Spread) {
            return fail(sink, "an attribute spread on an SVG gradient is not supported",
                        attribute.span, "write the gradient attributes out");
        }
        if (name == "id" || name == "key") {
            continue;
        }
        const std::optional<std::string> value = literal(attribute);
        if (name == "href" || name == "xlinkHref") {
            if (has_href) {
                return fail(sink, "a gradient takes one of `href` or `xlinkHref`, not both",
                            attribute.span, "keep `href`");
            }
            if (!value || !value->starts_with('#') || value->size() < 2) {
                return fail(sink, "`" + name + "` of a gradient must be a literal `#id`",
                            attribute.span, "write href=\"#name\" naming another gradient");
            }
            out.href = value->substr(1);
            has_href = true;
            continue;
        }
        if (!value) {
            return fail(sink, "`" + name + "` of `<" + node.tag + ">` must be a literal",
                        attribute.span, "write the value as a string or number literal");
        }
        if (name == "gradientUnits") {
            if (*value == "objectBoundingBox") {
                out.units = svg_gradient::Units::object_bounding_box;
            } else if (*value == "userSpaceOnUse") {
                out.units = svg_gradient::Units::user_space_on_use;
            } else {
                return fail(sink, "`gradientUnits` of `<" + node.tag + ">` is `" + *value + "`",
                            attribute.span, "use objectBoundingBox or userSpaceOnUse");
            }
            out.has_units = true;
            continue;
        }
        if (name == "spreadMethod") {
            if (*value == "pad") {
                out.spread = svg_gradient::Spread::pad;
            } else if (*value == "reflect") {
                out.spread = svg_gradient::Spread::reflect;
            } else if (*value == "repeat") {
                out.spread = svg_gradient::Spread::repeat;
            } else {
                return fail(sink, "`spreadMethod` of `<" + node.tag + ">` is `" + *value + "`",
                            attribute.span, "use pad, reflect or repeat");
            }
            out.has_spread = true;
            continue;
        }
        if (name == "gradientTransform") {
            svg::Affine affine;
            if (!svg::parse_transform(*value, affine)) {
                return fail(sink,
                            "`gradientTransform` of `<" + node.tag +
                                ">` is not a valid transform list",
                            attribute.span, "write translate/scale/rotate/matrix functions");
            }
            out.transform.a = affine.a;
            out.transform.b = affine.b;
            out.transform.c = affine.c;
            out.transform.d = affine.d;
            out.transform.e = affine.e;
            out.transform.f = affine.f;
            out.has_transform = true;
            continue;
        }
        const int slot = coordinate_slot(linear, name);
        if (slot >= 0) {
            out.coords[static_cast<std::size_t>(slot)] = *value;
            continue;
        }
        return fail(sink, "the attribute `" + name + "` of `<" + node.tag + ">` is not supported",
                    attribute.span,
                    "gradients take coordinates, stops, href and gradientUnits/spreadMethod/"
                    "gradientTransform");
    }
    for (const JsxPtr& child : node.children) {
        if (child == nullptr) {
            continue;
        }
        if (child->kind == JsxKind::Text && blank_text(*child)) {
            continue;
        }
        if (child->kind == JsxKind::ExprContainer) {
            return fail(sink, "a dynamic child of `<" + node.tag + ">` is not supported",
                        child->span, "write the gradient stops out");
        }
        if (child->kind != JsxKind::Element || child->tag != "stop") {
            const std::string tag =
                child->kind == JsxKind::Element ? child->tag : std::string("text");
            return fail(sink, "the `<" + node.tag + ">` child `" + tag + "` is not supported",
                        child->span, "a gradient holds `<stop>` children only");
        }
        if (out.stops.size() >= svg_gradient::kMaxStops) {
            return fail(sink,
                        "a gradient has more than " + std::to_string(svg_gradient::kMaxStops) +
                            " stops",
                        child->span, "reduce the number of stops");
        }
        svg_gradient::Stop stop;
        if (!read_stop(*child, stop, sink)) {
            return false;
        }
        if (!out.stops.empty() && stop.offset < out.stops.back().offset) {
            return fail(sink, "`<stop>` offsets must be non-decreasing", child->span,
                        "order stops from 0 to 1");
        }
        out.stops.push_back(stop);
        out.has_stops = true;
    }
    return true;
}

bool parse_coordinate(const std::string& text, double& out, DiagnosticSink& sink, Span span,
                      std::string_view attribute) {
    std::string_view view = trim(text);
    if (view.ends_with('%')) {
        return fail(
            sink, "the percentage `" + std::string(attribute) + "` of a gradient is not supported",
            span, "use plain user-space or objectBoundingBox numbers");
    }
    if (!svg::parse_number(view, out)) {
        return fail(sink, "`" + std::string(attribute) + "` of a gradient must be a plain number",
                    span, "write a number without a unit");
    }
    return true;
}

} // namespace tessera::compiler::jsx::shim::svg_gradient_detail
