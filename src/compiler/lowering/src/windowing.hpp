// SPDX-License-Identifier: MIT

// ADR-087 amendment 1: which `.map` lists are windowed. Lowering marks every top-level list
// `windowing = "auto"` (or `"on"` / empty from the parent's `windowing` attribute); once the whole
// project is lowered, this pass clears the mark on a list whose rows cannot be windowed safely and
// says why in a `TESSERA_WINDOWING_INELIGIBLE` warning.

#pragma once

#include "node_lowering_internal.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"

#include <span>

namespace tessera::compiler::lowering::internal {

// `windowing="off|on|auto"` on an element: applied to every `.map` child already lowered into
// `node`. Reports a malformed value; false after reporting.
[[nodiscard]] bool apply_windowing_attribute(NodeState& state, const jsx::JsxNode& element,
                                             ir::Node& node);

// Runs after every component (library ones included) is in `module`. `sheets` are the project's
// stylesheets, global and module; their text is scanned for sibling-sensitive selectors.
void decide_windowing(LoweredModule& module, std::span<const StylesheetFile> sheets);

} // namespace tessera::compiler::lowering::internal
