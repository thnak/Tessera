// SPDX-License-Identifier: MIT

// The attributes of the tags that lower onto library components (html-aliases.md section 3.8,
// src/schema/src/library_lowering.cpp), split from component_lowering.cpp.
#pragma once

#include "node_lowering_internal.hpp"

#include <optional>
#include <string_view>

namespace tessera::compiler::lowering::internal {

// The component prop `attribute` becomes. Empty when it is dropped (`type` of an `input`);
// nullopt after reporting a rejected one.
[[nodiscard]] std::optional<std::string_view>
library_attribute_name(NodeState& state, const ElementInfo& info,
                       const jsx::JsxAttribute& attribute);

// What a lowered tag adds after its attributes: `controlled`, the summary of a `details`, and the
// name a `dialog` or a value-shaped control must have. Call only with `info.library` set.
[[nodiscard]] bool finish_library_attributes(NodeState& state, const jsx::JsxNode& element,
                                             const ElementInfo& info, ir::Node& node);

} // namespace tessera::compiler::lowering::internal
