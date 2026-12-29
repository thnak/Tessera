// SPDX-License-Identifier: MIT

// What a callback prop of a referenced component says about the handler bound to it.

#pragma once

#include "node_lowering_internal.hpp"

#include <optional>
#include <string_view>
#include <vector>

namespace tessera::compiler::lowering::internal {

// The declared type of prop `name` of the component `node` references: a project component, else a
// library component. Empty when it is not known (callback_param_inference.cpp).
[[nodiscard]] std::string_view callee_prop_type(const NodeState& state, const ir::Node& node,
                                                std::string_view name);

// The parameters of `arrow` on the callback prop `name` of `node`, with each un-annotated one typed
// from the prop's declared type (callback_param_inference.cpp). Nullopt when every parameter is
// annotated or the prop's type does not give one for each.
[[nodiscard]] std::optional<std::vector<ir::Param>> infer_callback_params(NodeState& state,
                                                                          const ir::Node& node,
                                                                          std::string_view name,
                                                                          const jsx::Expr& arrow);

} // namespace tessera::compiler::lowering::internal
