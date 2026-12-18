// SPDX-License-Identifier: MIT

// `<text>` inside an `<svg>` (svg_rewrite.cpp, issue #1159): the conservative host-`Text` subset.
// A text element becomes a `Text` child with an absolute box placed in the element's pixel space,
// an inline style for the supported presentation attributes and `baselineOffset={0}` so paint puts
// the alphabetic baseline at SVG's `y`. Unsupported attributes/children are named
// TESSERA_JSX_SUBSET_SVG errors instead of approximations.
#pragma once

#include "svg_geometry.hpp"
#include "svg_path_attrs.hpp"
#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"

#include <array>

namespace tessera::compiler::jsx::shim {

// The resolved viewport mapping from viewBox user units to the element's pixel box (the default
// preserveAspectRatio="xMidYMid meet"). `ready` is false until literal positive width/height and a
// positive viewBox are known; a text element then reports the named diagnostic.
struct SvgTextViewport {
    bool ready = false;
    double min_x = 0.0;
    double min_y = 0.0;
    double min_width = 0.0;
    double min_height = 0.0;
    double scale = 1.0;
    double offset_x = 0.0;
    double offset_y = 0.0;
};

// Computes the viewport mapping from the parsed viewBox and the root `width`/`height` attributes.
// Silent: a missing or invalid attribute leaves `ready` false and the text conversion reports it.
[[nodiscard]] SvgTextViewport read_svg_text_viewport(const std::array<double, 4>& view_box,
                                                     const JsxAttribute* width,
                                                     const JsxAttribute* height);

// Converts one `<text>` element into a host `Text` JSX node. `out` stays null when the conversion
// fails (a diagnostic has been reported).
[[nodiscard]] bool convert_svg_text(const JsxNode& node, const SvgPaint& inherited,
                                    const svg::Affine& inherited_transform,
                                    const SvgTextViewport& viewport, JsxPtr& out,
                                    DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
