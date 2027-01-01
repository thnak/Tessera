// SPDX-License-Identifier: MIT

// The dynamic children of an inline `<svg>` (svg_rewrite.cpp, html-aliases.md section 5.1): a keyed
// `.map` or a conditional whose elements are shapes. Each element is rewritten in place to a `Path`
// layer of its own that fills the svg and shares its `viewBox`, so the list and conditional rules
// of the subset apply to it unchanged.

#pragma once

#include "svg_geometry.hpp"
#include "svg_gradients.hpp"
#include "svg_path_attrs.hpp"
#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"

#include <string>

namespace tessera::compiler::jsx::shim {

// What the enclosing `<svg>`/`<g>` hands to a dynamic child.
struct SvgDynamicContext {
    const SvgPaint& paint;
    const svg::Affine& transform;
    const std::string& view_box;
    const SvgGradients& gradients;
    DiagnosticSink& sink;
};

// Rewrites every element `child` renders. `child` is a `{...}` container of an `<svg>`; false after
// a diagnostic, also for an expression that is neither a `.map` nor a conditional of elements.
[[nodiscard]] bool rewrite_svg_dynamic_child(Expr& child, const SvgDynamicContext& context);

} // namespace tessera::compiler::jsx::shim
