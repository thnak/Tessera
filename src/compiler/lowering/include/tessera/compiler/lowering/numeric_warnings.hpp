// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/lowering/node_lowering.hpp"

#include <vector>

// Issue #1887 slice 5: the numeric warnings of a lowered module
// (docs/specs/compiler-diagnostics-v1.md section 3.5). The TypeScript author does not see C++
// promotion, so a construct whose C++ meaning differs from the TSX reading is reported at the TSX
// level, with the fix in the message.
namespace tessera::compiler::lowering {

// TESSERA_NUM_SIGN_MIX, TESSERA_NUM_NARROWING, TESSERA_NUM_UNSIGNED_WRAP,
// TESSERA_NUM_FLOAT_EQUALITY, TESSERA_NUM_FLOAT_INDEX and TESSERA_NUM_FLOAT_INT_COMPARE, in
// component, then handler/node, then expression order. Always warnings; never changes the IR or the
// generated C++. An operand whose type is not known (ir::numeric_expr_type returns "") never
// produces one. The span is the nearest one the IR keeps: the handler for an action, the node for a
// binding or prop expression.
[[nodiscard]] std::vector<LoweringWarning> numeric_warnings(const LoweredModule& module);

} // namespace tessera::compiler::lowering
