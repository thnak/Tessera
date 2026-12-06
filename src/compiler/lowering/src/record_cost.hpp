// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/types.hpp"
#include "tessera/compiler/lowering/cost_warnings.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"

#include <cstddef>
#include <span>
#include <vector>

// Issue #1392: the cost diagnostics of a record. A record is generated as one C++ aggregate that
// props, state and reducer slots hold by value, so its size is the price of every copy and of every
// hash guard pass (ADR-051). The estimate is the size of the generated aggregate on a 64-bit target
// without padding, and the member count is the number of scalar leaves after flattening nested
// records; both are deliberately cheap to compute from the IR alone (lowering links no codegen).
// The public entry point is `cost_warnings` of cost_warnings.hpp; the pieces below are its parts.
namespace tessera::compiler::lowering::internal {

struct RecordCost {
    std::size_t bytes = 0;
    std::size_t members = 0; // scalar leaves, nested records flattened
};

// The cost of `record`, resolving nested records through `table`. A name the table does not hold or
// a nesting deeper than a record can legally reach (the validator rejects cycles) counts as one
// member of pointer size, so a malformed table never loops.
[[nodiscard]] RecordCost estimate_record_cost(const ir::RecordType& record,
                                              std::span<const ir::RecordType> table);

// True when a record of this cost is over a limit; a limit of 0 is off.
[[nodiscard]] bool is_large(const RecordCost& cost, const CostLimits& limits);

// One warning (TESSERA_IR_LARGE_RECORD) per record over a limit, in table order.
[[nodiscard]] std::vector<LoweringWarning>
large_record_warnings(std::span<const ir::RecordType> table, const CostLimits& limits);

// One warning (TESSERA_IR_LARGE_PROP_BY_VALUE) per prop or state slot of a component whose type is
// a large record (optional<Record> included; list<Record> is a vector header, so it is not by
// value). The span is the component's: a prop and a state slot carry none of their own in the IR.
[[nodiscard]] std::vector<LoweringWarning> large_by_value_warnings(const LoweredModule& module,
                                                                   const CostLimits& limits);

} // namespace tessera::compiler::lowering::internal
