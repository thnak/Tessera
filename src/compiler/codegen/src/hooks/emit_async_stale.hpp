// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <vector>

// ADR-124 decision 1.7: a run that was given a value which keys one of the component's resources is
// stale once that key differs. The generated coroutine holds the keys it read in `tessera_key_N`
// locals and two closures: `tessera_stale()` compares them with the members, and
// `tessera_keep_keys()` takes the members again after the run's own writes, which do not make it
// stale.
namespace tessera::compiler::codegen::internal {

// Emits the locals and closures for `resources` (indices into `component.resources`, not empty).
// The first keys are read through `scope`, the copies of the values the run was started with.
[[nodiscard]] bool emit_stale_prologue(CppWriter& writer, const ir::Component& component,
                                       std::span<const std::size_t> resources,
                                       std::span<const ir::Param> scope, std::string& error);

} // namespace tessera::compiler::codegen::internal
