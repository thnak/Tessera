// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <vector>

namespace tessera::compiler::codegen::internal {

// The handler parameters a handler body can read by name: scalar callback payloads (`v`) and the
// readable fields of every event payload record (`e.x`, `e.value`, `e.anchor`, ...).
[[nodiscard]] std::vector<LocalBinding> payload_field_locals(std::span<const ir::Param> params);

} // namespace tessera::compiler::codegen::internal
