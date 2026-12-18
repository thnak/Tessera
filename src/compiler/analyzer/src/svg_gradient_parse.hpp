// SPDX-License-Identifier: MIT

// Shared internals of SVG gradient parsing (svg_gradients.cpp / svg_gradient_parse.cpp,
// issue #1159). Not a public header.
#pragma once

#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/svg_gradient.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim::svg_gradient_detail {

inline constexpr std::string_view kCode = "TESSERA_JSX_SUBSET_SVG";

inline bool fail(DiagnosticSink& sink, const std::string& message, Span span,
                 const std::string& fix) {
    sink.error(kCode, message, span, fix);
    return false;
}

inline std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\n' ||
                             text.front() == '\r')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n' ||
                             text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

inline bool is_gradient_tag(std::string_view tag) {
    return tag == "linearGradient" || tag == "radialGradient";
}

inline bool is_radial(std::string_view tag) {
    return tag == "radialGradient";
}

struct NodeData {
    bool linear = true;
    bool has_units = false;
    svg_gradient::Units units = svg_gradient::Units::object_bounding_box;
    bool has_spread = false;
    svg_gradient::Spread spread = svg_gradient::Spread::pad;
    bool has_transform = false;
    svg_gradient::Transform transform;
    std::optional<std::string> coords[6];
    std::optional<std::string> href;
    bool has_stops = false;
    std::vector<svg_gradient::Stop> stops;
};

[[nodiscard]] bool parse_gradient_node(const JsxNode& node, NodeData& out, DiagnosticSink& sink);
[[nodiscard]] bool parse_coordinate(const std::string& text, double& out, DiagnosticSink& sink,
                                    Span span, std::string_view attribute);

} // namespace tessera::compiler::jsx::shim::svg_gradient_detail
