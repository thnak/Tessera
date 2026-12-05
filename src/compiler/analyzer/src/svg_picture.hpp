// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"

// The `<picture>` half of the ADR-059 group F rewrite (docs/specs/jsx-intrinsics-v1/html-aliases.md
// section 5.1, issue #1299). Split from svg_rewrite.cpp, which is at its size budget and owns the
// `<svg>`-to-`Path` folding: a picture is a different element with its own rules, and the two only
// share the sink and the AST.
namespace tessera::compiler::jsx::shim {

// Rewrites `picture` in place to the node it stands for: its `<img>` fallback, carrying one
// media-less `<source srcSet sizes>` as the `img`'s own `srcSet`/`sizes` when the shape permits it.
// Every other shape keeps the `<img>` and reports `TESSERA_JSX_PICTURE_SOURCE`; a malformed picture
// (no `<img>`, an unexpected child) is a `TESSERA_JSX_SUBSET_SVG` error.
void convert_picture(JsxNode& picture, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
