// SPDX-License-Identifier: MIT

// ADR-087 amendment 1: the `windowing` attribute of a parent element. Which lists end up windowed
// is decided later, by the `windowing` pass of the optimize stage (ADR-097, optimize_stage.hpp).

#pragma once

#include "node_lowering_internal.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"

namespace tessera::compiler::lowering::internal {

// `windowing="off|on|auto"` on an element: applied to every `.map` child already lowered into
// `node`. Reports a malformed value; false after reporting.
[[nodiscard]] bool apply_windowing_attribute(NodeState& state, const jsx::JsxNode& element,
                                             ir::Node& node);

} // namespace tessera::compiler::lowering::internal
