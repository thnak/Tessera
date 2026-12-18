// SPDX-License-Identifier: MIT

// Deep copy for the `dead-hooks` pass when it is switched off: the checks still run over a copy so
// the diagnostics do not depend on the switch, and the original module is left untouched.

#pragma once

#include "tessera/compiler/ir/module.hpp"

#include <vector>

namespace tessera::compiler::ir::optimize::internal {

[[nodiscard]] std::vector<Component> clone_components(const std::vector<Component>& components);
[[nodiscard]] std::vector<Binding> clone_bindings(const std::vector<Binding>& bindings);

} // namespace tessera::compiler::ir::optimize::internal
