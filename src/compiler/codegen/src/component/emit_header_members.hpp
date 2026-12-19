// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

// The value members of a generated component struct: props, state cells, refs and animated values
// (`emit_header_members.cpp`). False with `error` set when a type has no C++ form.
[[nodiscard]] bool emit_value_members(CppWriter& writer, const ir::Component& component,
                                      const ir::IrModule& module, std::string& error);

} // namespace tessera::compiler::codegen::internal
