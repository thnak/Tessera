// SPDX-License-Identifier: MIT

// The attribute reading of the `<svg>` rewrite (svg_rewrite.cpp, issue #1159): paint, opacity and
// transform attributes, and the allowed-attribute check shared by the root, groups and shapes.
// Split from svg_rewrite.cpp so the defs/use expansion keeps the rewrite file under the source-size
// limit. A feature `Path` cannot carry is a TESSERA_JSX_SUBSET_SVG diagnostic naming it.
#pragma once

#include "svg_geometry.hpp"
#include "svg_gradients.hpp"
#include "svg_path_attrs.hpp"
#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"

#include <array>
#include <string_view>
#include <vector>

namespace tessera::compiler::jsx::shim {

// The paint attributes a `Path` carries into its synthesized document. The three opacities are
// not in this list: they ride the same map but are emitted as number attributes (issue #1159),
// and `transform` is baked into the path data instead of carried.
inline constexpr std::array<std::string_view, 8> kSvgPaintNames = {
    "fill",           "stroke",   "strokeWidth",     "strokeLinecap",
    "strokeLinejoin", "fillRule", "strokeDasharray", "strokeDashoffset"};

// The opacity attributes, inherited like paint (issue #1159).
inline constexpr std::array<std::string_view, 3> kSvgOpacityNames = {"opacity", "fillOpacity",
                                                                     "strokeOpacity"};

// The synthetic Path props a `url(#id)` paint reference resolves to (#1159): canonical gradient
// descriptor strings consumed by codegen (svg_gradient.hpp).
inline constexpr std::array<std::string_view, 2> kSvgGradientProps = {"fillGradient",
                                                                      "strokeGradient"};

// True when `name` is one of the paint or opacity attributes above.
[[nodiscard]] bool is_svg_paint_attribute(std::string_view name);
[[nodiscard]] bool is_svg_opacity_attribute(std::string_view name);

// Reads the paint and opacity attributes of one element into `paint` (overriding the inherited
// values). A `url(#id)` paint reference resolves against `gradients` (fills `fillGradient` /
// `strokeGradient` instead of the solid attribute); unsupported paint forms, a non-literal, a
// dangling reference or a non-numeric stroke width/opacity are TESSERA_JSX_SUBSET_SVG diagnostics.
[[nodiscard]] bool read_svg_paint(const JsxNode& node, const SvgGradients& gradients,
                                  SvgPaint& paint, DiagnosticSink& sink);

// True for a `strokeDasharray`/`strokeDashoffset` written as an expression: the one paint a
// `Path` takes at run time.
[[nodiscard]] bool is_svg_dynamic_dash(const JsxAttribute& attribute);

// Copies what only this shape's `Path` may carry, a dynamic dash attribute and `pathLength`, into
// `out`, and drops an inherited literal of the same name from `paint`. False after a diagnostic for
// a non-literal `pathLength`.
[[nodiscard]] bool read_svg_own(const JsxNode& node, SvgPaint& paint,
                                std::vector<JsxAttribute>& out, DiagnosticSink& sink);

// Puts a shape's own literal `className` into `paint`, so that the shape starts its own paint run.
// False after a diagnostic for a non-literal one.
[[nodiscard]] bool read_svg_class(const JsxNode& node, SvgPaint& paint, DiagnosticSink& sink);

// For an `<svg>` that collapses into one `Path`: joins the root's `className` onto the class the
// shape left in `out`. False when `root` is not a class or the shape had none, so the caller moves
// the attribute itself. A dynamic root class next to a shape class is a diagnostic.
[[nodiscard]] bool merge_svg_class(const JsxAttribute& root, std::vector<JsxAttribute>& out,
                                   DiagnosticSink& sink);

// Reads the element's own `transform` list into `out` (identity when absent). False after a
// diagnostic for a malformed list.
[[nodiscard]] bool read_svg_transform(const JsxNode& node, svg::Affine& out, DiagnosticSink& sink);

// Checks the attributes of an `<svg>` descendant. `allow_all` is the root rule: unknown attributes
// stay on the `Path`; descendants accept only paint, opacity, transform, id/key and their own
// geometry. Spreads and the attributes `Path` cannot carry are always rejected.
[[nodiscard]] bool check_svg_attributes(const JsxNode& node, bool allow_all, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
