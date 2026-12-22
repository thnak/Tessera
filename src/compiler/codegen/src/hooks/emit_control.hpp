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

// ADR-151: `startViewTransition` hands the host a closure over the component. A component that
// requires the `ViewTransitionHost` owns a `ViewTransitionScope` member and cancels it in
// `unmount()`; any other component emits not one byte of this.
[[nodiscard]] bool uses_view_transitions(const ir::Component& component);
void emit_view_transition_fields(CppWriter& writer, const ir::Component& component);
void emit_view_transition_unmount(CppWriter& writer, const ir::Component& component);

} // namespace tessera::compiler::codegen::internal
