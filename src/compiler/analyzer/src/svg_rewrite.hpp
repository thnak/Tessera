// SPDX-License-Identifier: MIT

// The `svg` and `picture` rewrite of the front end (docs/specs/jsx-intrinsics-v1/html-aliases.md
// section 5.1, ADR-059 group F, issue #545). A ported icon is an `<svg viewBox>` of basic shapes;
// the subset has one vector element, `Path`, so the pass folds the shapes into one `Path` before
// the rules run, and the IR never sees an `svg`:
//
//   <svg viewBox="0 0 24 24" stroke="currentColor" fill="none" width={24} height={24}>
//     <path d="M4 4h16" /> <circle cx="12" cy="12" r="3" />
//   </svg>
//     ->  <Path d="M4 4h16 M9 12A3 3 0 1 0 15 12A3 3 0 1 0 9 12Z" viewBox="0 0 24 24" fill="none"
//               stroke="currentColor" style={{ width: 24, height: 24 }} />
//
// A keyed `.map` or a conditional of shapes inside it becomes `Path` layers of their own
// (svg_dynamic.hpp).
//
// Transform and opacity bake onto the Path or its synthesized document, and `<defs>`/`<use>`
// expands definitions at rewrite time (bounded by ADR-127 caps). A feature a `Path` cannot carry
// (gradients/paint servers, text, dash offsets, clip/mask/filter) is a `TESSERA_JSX_SUBSET_SVG`
// error naming it, never a silent drop. `picture` keeps its `img` and structured sources.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::shim {

void rewrite_svg(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
