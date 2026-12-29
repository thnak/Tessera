// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/action.hpp"

#include <string_view>
#include <vector>

namespace tessera::compiler::eval {

// The evaluator has no record value for an event payload, so a handler with a payload parameter
// does not run. The exception is a parameter declared only for `e.stopPropagation()`, as in the
// library Button: true when the body stops propagation and never reads `param`.
[[nodiscard]] bool runs_without_payload(const std::vector<ir::Action>& actions,
                                        std::string_view param);

} // namespace tessera::compiler::eval
