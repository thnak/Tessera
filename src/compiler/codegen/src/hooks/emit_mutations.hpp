// SPDX-License-Identifier: MIT

// ADR-115 (issue #1525): the C++ of a component's `mutations` (`useMutation`). One
// `tessera::ui::pending::MutationCell` member per mutation guards double submit; the pending,
// failed and error values are ordinary state cells the lowering added, so reads, dirty bits and
// effect dependencies need nothing here. A `mutate` action sets pending, writes the arguments as a
// canonical `ResourceKey` and starts the call through the service (a `MutationProvider`); the
// generated `mut_<name>_finish` clears pending, sets the failure state and runs the declared
// handlers and invalidations. A component with no mutation emits not one byte of this.

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

[[nodiscard]] bool uses_mutations(const ir::Component& component);

// The includes the generated base needs when the component has mutations.
[[nodiscard]] std::vector<std::string> mutation_headers(const ir::Component& component);

// `mut_save_` for `mut::save`: the cell member; the completion method is `<stem>finish`.
[[nodiscard]] std::string mutation_stem(const ir::Mutation& mutation);

void emit_mutation_fields(CppWriter& writer, const ir::Component& component);
void emit_mutation_declarations(CppWriter& writer, const ir::Component& component);
// The `mut_<name>_finish` definitions. False with `error` set for an undeclared service or handler.
[[nodiscard]] bool emit_mutation_sources(CppWriter& writer, const ir::Component& component,
                                         std::string& error);

// Appends the C++ of one `mutate` action to `body`.
[[nodiscard]] bool emit_mutate_action(const ir::Action& action, const ir::Component& component,
                                      std::span<const ir::Param> params, std::string& body,
                                      std::string& error);

} // namespace tessera::compiler::codegen::internal
