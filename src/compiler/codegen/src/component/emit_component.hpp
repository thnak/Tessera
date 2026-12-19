// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Appends the one header-only `<Component>.g.hpp` of the ADR-040 generated base to `files`, or sets
// `error` and returns false. `options` carries the emission switches; the only one today is the
// `#line` map, which is off by default so the committed goldens stay byte-identical.
[[nodiscard]] bool emit_component(const ir::Component& component, const ir::IrModule& module,
                                  std::vector<GeneratedFile>& files, std::string& error,
                                  CodegenOptions options = {});

} // namespace tessera::compiler::codegen::internal
