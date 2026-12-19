// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <string>

namespace tessera::compiler::codegen::internal {

// `If` and `ForEach` actions as C++ statements appended to `body` (emit_control.cpp). Issue
// #1533: `emit_jump_action` is the `break`/`continue`/`return` spelling, true only for those
// kinds, so `emit_one_action` delegates to it.
[[nodiscard]] bool emit_jump_action(const ir::Action& action, std::string& body);

// `If` and `ForEach` actions as C++ statements appended to `body` (emit_control.cpp).
[[nodiscard]] bool emit_control_action(const ir::Action& action, const ir::Component& component,
                                       std::span<const ir::Param> params,
                                       std::span<const ir::RecordType> records, std::string& body,
                                       std::string& error);

} // namespace tessera::compiler::codegen::internal
