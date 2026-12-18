// SPDX-License-Identifier: MIT

// `<defs>`/`<use>` indexing and reference parsing for the `<svg>` rewrite (svg_rewrite.cpp, issue
// #1159): definitions are indexed before any shape is collected, so `<use>` may reference a
// definition written later in the source. Split from svg_rewrite.cpp for the source-size limit.
#pragma once

#include "svg_shapes.hpp"
#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"

#include <cstddef>
#include <map>
#include <string>

namespace tessera::compiler::jsx::shim {

// The safety caps of `<defs>`/`<use>` expansion (ADR-127): a cyclic or exponential reference graph
// stops with a named TESSERA_JSX_SUBSET_SVG error instead of recursing or growing without bound.
inline constexpr std::size_t kMaxSvgUseDepth = 32;
inline constexpr std::size_t kMaxSvgShapes = 4096;

// Definition id -> the element inside `<defs>` it names. Pointee nodes are borrowed from the AST.
using SvgDefinitions = std::map<std::string, const JsxNode*>;

// Finds every `<defs>` in the svg subtree, validates that it holds only shapes, groups and
// `<use>`, and indexes each element's literal `id`. Duplicate ids, nested `<defs>` and a
// non-literal id are TESSERA_JSX_SUBSET_SVG diagnostics.
[[nodiscard]] bool index_svg_definitions(const JsxNode& svg_root, SvgDefinitions& definitions,
                                         DiagnosticSink& sink);

// Reads a `<use>`'s `href`/`xlinkHref` reference (`#id`) and optional `x`/`y` numbers into `id`,
// `x`, `y`. Missing, malformed or conflicting references are TESSERA_JSX_SUBSET_SVG diagnostics.
[[nodiscard]] bool read_svg_use(const JsxNode& node, std::string& id, double& x, double& y,
                                DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
