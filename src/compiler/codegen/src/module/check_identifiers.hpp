// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/module.hpp"

#include <string>

// Issue #1533: a TypeScript name may be a C++ keyword (`long`, `short`, `template`), and the
// generated base spells state, props, record fields and list items as the author wrote them.
namespace tessera::compiler::codegen::internal {

// The diagnostic of the first such name, or empty when every emitted name is a C++ identifier.
[[nodiscard]] std::string keyword_identifier(const ir::IrModule& module);

} // namespace tessera::compiler::codegen::internal
