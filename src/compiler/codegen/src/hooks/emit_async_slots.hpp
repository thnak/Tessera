// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

inline constexpr const char* kAsyncHost = "std::get<tessera::appfw::AsyncEffectHost*>(services_)";

// The `AsyncEffectSlot` member of an async event handler.
[[nodiscard]] std::string handler_slot_name(const ir::Handler& handler);

} // namespace tessera::compiler::codegen::internal
