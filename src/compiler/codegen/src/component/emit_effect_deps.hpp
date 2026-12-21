// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <cstddef>
#include <string>

namespace tessera::compiler::codegen::internal {

// Emits `dep_hash_<index>(const Component&)` for one effect (emit_effect_deps.cpp): every
// dependency (state, prop, animated value, behavior, observable or observable field, resource
// field) folded into one 64-bit hash, a record through its generated `hash_value`. False with
// `error` set when a dependency has no generated form.
[[nodiscard]] bool emit_dep_hash(CppWriter& writer, const ir::Component& component,
                                 const ir::IrModule& module, std::size_t index,
                                 const ir::Effect& effect, std::string& error);

} // namespace tessera::compiler::codegen::internal
