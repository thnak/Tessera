// SPDX-License-Identifier: MIT

#pragma once

#include "node_lowering_internal.hpp"

namespace tessera::compiler::lowering::internal {

// The finished attribute set of one `<Lottie>` (a no-op for every other element): the conflicting
// playback props, `autoPlay` to `defaultPlaying` and `label` to `aria-label`. False after
// reporting.
[[nodiscard]] bool apply_lottie_node(NodeState& state, const jsx::JsxNode& element,
                                     const ElementInfo& info, ir::Node& node);

} // namespace tessera::compiler::lowering::internal
