// SPDX-License-Identifier: MIT

// The attribute reading of the SVG basic shapes for the `svg` rewrite (svg_rewrite.hpp): which
// attributes a shape owns, and its path data. Split from svg_rewrite.cpp, which folds the shapes.
#pragma once

#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::compiler::jsx::shim {

// The literal text of an attribute (a number is its shortest spelling), or nullopt for a dynamic
// value.
std::optional<std::string> literal(const JsxAttribute& attribute);

// True when `tag` is one of the seven basic shape elements.
[[nodiscard]] bool is_svg_shape_tag(std::string_view tag);

// True when `name` is a geometry attribute of the shape `tag`.
bool is_geometry_attribute(std::string_view tag, std::string_view name);

// The path data of a shape element, or nullopt after reporting what is missing or not a plain
// number.
std::optional<std::string> shape_path(const JsxNode& node, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
