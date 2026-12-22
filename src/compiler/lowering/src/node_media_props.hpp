// SPDX-License-Identifier: MIT

#pragma once

#include "node_lowering_internal.hpp"

// The props of `Video` and `AudioPlayer` that are not one plain value (#1301).
namespace tessera::compiler::lowering::internal {

// `sources={[{ src, type }]}` into `Node::media_sources`. False after reporting.
[[nodiscard]] bool lower_media_sources(NodeState& state, const jsx::JsxAttribute& attribute,
                                       ir::Node& node);

// The finished attribute set of one media element (a no-op for every other element): the required
// source and label, the controlled/uncontrolled pairs, `label` to `aria-label` and the class of the
// library chrome. False after reporting.
[[nodiscard]] bool apply_media_node(NodeState& state, const jsx::JsxNode& element,
                                    const ElementInfo& info, ir::Node& node);

} // namespace tessera::compiler::lowering::internal
