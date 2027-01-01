// SPDX-License-Identifier: MIT

// The `Path` leaf attributes of one rewritten paint run plus the fill-the-view style of a
// multi-paint layer (svg_rewrite.cpp, issue #1159). Split out when svg_rewrite.cpp reached the
// source-size limit; pure builders over the collected paint map.

#pragma once

#include "svg_shapes.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::jsx::shim {

using SvgPaint = std::map<std::string, std::string>;

// `d`, `viewBox`, the paint of the run (numbers where the schema wants numbers), then the
// opacity numbers when set.
[[nodiscard]] std::vector<JsxAttribute>
svg_path_attributes(const SvgPaint& paint, const std::string& d, const std::string& box, Span span);

// `style={{ position: "absolute", left: 0, top: 0, width: "100%", height: "100%" }}`.
[[nodiscard]] JsxAttribute svg_fill_style(Span span);

// `style={{ width, height }}` from the root `<svg>`'s attributes (either may be null); empty after
// a diagnostic for one that is not a plain number.
[[nodiscard]] std::optional<JsxAttribute> svg_size_style(const JsxAttribute* width,
                                                         const JsxAttribute* height, Span span,
                                                         DiagnosticSink& sink);

// Shared JSX value builders for the rewrite (svg_rewrite.cpp, svg_text.cpp).
[[nodiscard]] ExprPtr svg_number_expr(double value, Span span);
[[nodiscard]] ExprPtr svg_string_expr(std::string value, Span span);

// Ensures a multi-layer `<svg>` `View` is a positioned ancestor for its absolute layers (issue
// #1159): inserts `position: relative` first unless the author set a position. A non-object style
// literal is TESSERA_JSX_SUBSET_SVG.
[[nodiscard]] bool contain_svg_absolute_layers(Expr& style, Span span, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
