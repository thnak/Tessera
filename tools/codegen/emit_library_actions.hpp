// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/action.hpp"

#include <string>
#include <vector>

// The action encoder of the build-time library component IR writer (issue #1800). Split from the
// declaration writer so each translation unit stays inside the file-size limit.
namespace tessera::compiler::codegen::cli::internal {

// The C++ expression that rebuilds one `std::vector<ir::Action>` (an inline lambda). False with
// `error` set when an action has no generated form.
[[nodiscard]] bool emit_action_list(std::string& out, const std::vector<ir::Action>& actions,
                                    std::string& error);

} // namespace tessera::compiler::codegen::cli::internal
