// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <optional>
#include <span>
#include <string>

namespace tessera::compiler::codegen::internal {

// Emits the body of an inline handler or preview: one line per action. `records` is the module's
// record type table (ADR-056 decision 1, #834): a `set` of a record-typed state splits its dirty
// bit into one per changed field. The default empty table keeps every record-free handler's bytes.
[[nodiscard]] std::optional<std::string> emit_actions(std::span<const ir::Action> actions,
                                                      const ir::Component& component,
                                                      std::span<const ir::Param> params,
                                                      std::span<const ir::RecordType> records,
                                                      std::string& error);

} // namespace tessera::compiler::codegen::internal
