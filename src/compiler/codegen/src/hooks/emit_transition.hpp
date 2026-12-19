// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

// True when the component owns a transition mark: a marked action or a `useTransition`.
[[nodiscard]] bool has_transition_surface(const ir::Component& component);

// Emits `run_marked_set()`: the call of the transition-marked handler, without a scene event.
// `fake_resource` keeps the spike's unused-member guard for a component with no marked handler.
[[nodiscard]] bool emit_run_marked_set(CppWriter& writer, const ir::Component& component,
                                       bool fake_resource, std::string& error);

} // namespace tessera::compiler::codegen::internal
