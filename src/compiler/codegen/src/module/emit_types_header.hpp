// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <optional>
#include <string>
#include <string_view>

// ADR-051 slice 4: the generated C++ form of the module's record type table
// (docs/specs/ir-v1-expr.md section 10). One aggregate `struct` per record, in `types` order, in
// the per-module `<module>_types.hpp`.
namespace tessera::compiler::codegen::internal {

// Emits `<module>_types.hpp`. False with `error` set when a member type has no C++ form (the IR
// validator rejects that shape first, so this is a defence against a hand-built module).
[[nodiscard]] bool emit_types_header(const ir::IrModule& module, GeneratedFile& file,
                                     std::string& error);

} // namespace tessera::compiler::codegen::internal
