// SPDX-License-Identifier: MIT

// Binding one callback prop of a component instance to the handler the caller wrote.

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

// Appends the binding of `target`'s callback prop `name` to `instance`; false with `error` set.
[[nodiscard]] bool collect_callback(const ir::IrModule& module, const ir::Component& owner,
                                    const ir::Component& target, std::string_view name,
                                    std::string_view target_id, ComponentInstance& instance,
                                    std::string& error);

} // namespace tessera::compiler::codegen::internal
