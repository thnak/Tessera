// SPDX-License-Identifier: MIT

// The `Path` leaf attributes of one rewritten paint run plus the fill-the-view style of a
// multi-paint layer (svg_rewrite.cpp, issue #1159). Split out when svg_rewrite.cpp reached the
// source-size limit; pure builders over the collected paint map.

#pragma once

#include "svg_shapes.hpp"

#include <map>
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

} // namespace tessera::compiler::jsx::shim
