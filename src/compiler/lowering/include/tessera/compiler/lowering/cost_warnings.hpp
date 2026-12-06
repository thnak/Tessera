// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/lowering/node_lowering.hpp"

#include <cstddef>
#include <vector>

// Issue #1392: the cost warnings of a lowered module (docs/specs/compiler-diagnostics-v1.md section
// 3.2). A separate pass over the lowered IR, run by the driver with the project's limits, because
// the limits are project policy (`tessera.json` `ui.cost`) and lowering produces IR, not policy.
namespace tessera::compiler::lowering {

// The limits of the cost warnings. A limit of 0 turns that check off. The defaults are four 64-byte
// cache lines, and a record this wide is hard to read and to hash field by field whatever its size.
struct CostLimits {
    std::size_t record_bytes = 256;
    std::size_t record_fields = 24;
};

// TESSERA_IR_LARGE_RECORD for each record over a limit, then TESSERA_IR_LARGE_PROP_BY_VALUE for
// each prop or state slot of a component that holds one by value, in record-table and component
// order. Always warnings; never changes the IR or the generated C++.
[[nodiscard]] std::vector<LoweringWarning> cost_warnings(const LoweredModule& module,
                                                         const CostLimits& limits = {});

} // namespace tessera::compiler::lowering
