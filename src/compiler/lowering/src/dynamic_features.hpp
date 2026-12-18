// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/lowering/node_lowering.hpp"

#include <span>

namespace tessera::compiler::lowering::internal {

// ADR-140 section 1 (#1796): gather every source unit's dynamic features (parser and analysis
// facts) into the module's sorted unique `dynamicFeatures` list.
void collect_dynamic_features(LoweredModule& module, std::span<const ModuleSource> sources);

} // namespace tessera::compiler::lowering::internal
