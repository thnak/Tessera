// SPDX-License-Identifier: MIT

// Paint-server gradients for the `<svg>` rewrite (svg_rewrite.cpp, issue #1159): resolves
// `<linearGradient>`/`<radialGradient>` definitions (attributes, stops, href inheritance) into the
// canonical `svg_gradient` descriptor a `Path` carries. Reflections of unsupported forms are
// TESSERA_JSX_SUBSET_SVG diagnostics naming the element or attribute.
#pragma once

#include "svg_defs.hpp"
#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/svg_gradient.hpp"

#include <map>
#include <string>
#include <string_view>

namespace tessera::compiler::jsx::shim {

// Bound on gradient definitions and on the href template chain (ADR-127-style caps).
inline constexpr std::size_t kMaxSvgGradients = 64;
inline constexpr std::size_t kMaxSvgGradientHrefDepth = 16;

using SvgGradients = std::map<std::string, svg_gradient::Gradient>;

// Validates and resolves every gradient directly inside a `<defs>` of the svg subtree, checking its
// id against shape definition ids (`definitions`) and against other gradients. Duplicate/missing
// ids, malformed attributes, bad stops, href cycles and unsupported attributes are
// TESSERA_JSX_SUBSET_SVG errors.
[[nodiscard]] bool index_svg_gradients(const JsxNode& svg_root, const SvgDefinitions& definitions,
                                       SvgGradients& gradients, DiagnosticSink& sink);

// Resolves a `fill`/`stroke` value: a solid/`none`/`currentColor` string is returned unchanged in
// `value`; a `url(#id)` reference is replaced by the gradient's canonical descriptor and
// `is_gradient` becomes true. A malformed or dangling reference is a diagnostic and returns false.
[[nodiscard]] bool resolve_svg_paint_value(std::string_view attribute, const std::string& value,
                                           const SvgGradients& gradients, bool& is_gradient,
                                           std::string& out, Span span, DiagnosticSink& sink);

// True when `text` is the narrow `url(#id)` paint-server grammar (no external target, fallback
// colour or whitespace).
[[nodiscard]] bool is_svg_paint_url(std::string_view text);

} // namespace tessera::compiler::jsx::shim
