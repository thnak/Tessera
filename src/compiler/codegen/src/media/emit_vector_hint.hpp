// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "core/dynamic_path_attribute.hpp"
#include "emit_vector_stroke.hpp"

#include <string>
#include <string_view>

// The `Path` paint props a standalone SVG document cannot express: a `var()` `fill` or `stroke`
// (there is no stylesheet in the document), `strokeDasharray` and `strokeDashoffset` (the document
// decoder does not read dashes). Each becomes an inline "presentation attribute" declaration of the
// node,
// `-attr-<property>`, which the style pass applies below every stylesheet rule
// (`apply_attribute_declarations` in scene_style.cpp).
namespace tessera::compiler::codegen::internal {

// True when `value` is one `var(...)` reference, with or without a fallback.
[[nodiscard]] bool is_var_paint(std::string_view value);

// False with an `error` for a `var()` inside another value (`rgb(var(--r), 0, 0)`), which has no
// form in the document or the attribute declaration.
[[nodiscard]] bool check_var_paint(const ir::Node& node, std::string_view prop,
                                   std::string_view value, std::string& error);

// Replaces a `var()` `paint` with the document's opaque stand-in, so that the decoded shape has a
// paint with the node's width, cap and join to recolour, and writes its CSS into `css`.
void lift_var_paint(std::string& paint, std::string_view missing, std::string_view opacity,
                    std::string_view paint_opacity, std::string& css);

// The CSS colour of a `var()` paint. A reference without a fallback gets what a browser paints for
// an undefined one (`missing`), and the opacities, which a colour override would replace, are
// mixed into the colour.
[[nodiscard]] std::string var_paint_css(std::string_view value, std::string_view missing,
                                        std::string_view opacity, std::string_view paint_opacity);

// The dash props of a `Path` with literal values. An expression is not here: it is applied at run
// time as a dynamic style declaration (`dynamic_path_attribute`).
struct PathDash {
    std::string array_css;    // `strokeDasharray`; empty when unset, `none` or dynamic
    std::string offset_css;   // `strokeDashoffset`; empty when unset or dynamic
    double path_length = 0.0; // `pathLength`; 0 when unset
};

// False with an `error` for a literal the property does not take, a non-literal `pathLength`, or
// a `pathLength` on a `d` with arcs (the run time cannot measure them).
[[nodiscard]] bool read_path_dash(const ir::Node& node, PathDash& dash, std::string& error);

// Writes the `-attr-*` declarations and the `pathLength` of one `Path` node into `build()`.
void emit_path_hints(CppWriter& writer, std::string_view variable, std::string_view fill_css,
                     std::string_view stroke_css, const PathDash& dash, std::string_view data);

} // namespace tessera::compiler::codegen::internal
