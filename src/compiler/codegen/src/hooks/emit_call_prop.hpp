// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// A `callProp` action as C++ statements appended to `body` (issue #286); false with `error` set.
[[nodiscard]] bool emit_call_prop(const ir::Action& action, const ir::Component& component,
                                  std::span<const ir::Param> params, std::string& body,
                                  std::string& error);

// Emits `<Name>::apply_props()`: one assignment per value prop and one lambda per callback prop for
// every component instance the component owns, in instance order. Returns false with `error` when a
// prop value has no C++ form. Nothing is emitted when no instance has prop bindings.
// The lambda that adapts a bound callback prop of a child instance to the caller's handler: no
// payload, a scalar (#1069) or a payload record. False with `error` set for a payload with no C++
// record.
[[nodiscard]] bool emit_callback_lambda(CppWriter& writer, const std::string& member,
                                        const PropBinding& binding, std::string& error,
                                        const std::vector<std::string>& capture_values = {});

} // namespace tessera::compiler::codegen::internal
