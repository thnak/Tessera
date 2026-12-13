// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/action.hpp"

#include <string_view>
#include <vector>

// Internal seam of the `<form onSubmit={(e) => ...}>` idiom (issue #1140 item 3). Not installed;
// only src/compiler/lowering includes it.
namespace tessera::compiler::lowering::internal {

// True when any lowered action (including a nested branch) reads the parameter `param`, as a
// `Ref` of the parameter itself or of a dotted field of it.
[[nodiscard]] bool actions_read_param(const std::vector<ir::Action>& actions,
                                      std::string_view param);

// True when any lowered action (including a nested branch) is a `PreventDefault` request.
[[nodiscard]] bool has_form_prevent_default_action(const std::vector<ir::Action>& actions);

// Removes every `PreventDefault` action (including nested ones): the call is a no-op on a form.
void drop_form_prevent_default_actions(std::vector<ir::Action>& actions);

} // namespace tessera::compiler::lowering::internal
