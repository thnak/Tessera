// SPDX-License-Identifier: MIT

// ADR-140 section 3.1 (#1797): call expressions through function values in the interpreted tier
// (`props.render(item)`, `record.fn(item)`, `f(x)`, `helper(x)`), lowered to an IR `invoke`.

#include "expression_lowering_internal.hpp"

#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED";

} // namespace

ir::ExprPtr lower_function_invoke(LoweringState& state, const jsx::Expr& call,
                                  const jsx::Expr& callee) {
    ir::ExprPtr target = lower_expr(state, callee);
    if (!target) {
        return nullptr;
    }
    std::vector<ir::ExprPtr> args;
    args.reserve(call.operands.size() - 1);
    for (std::size_t i = 1; i < call.operands.size(); ++i) {
        if (!call.operands[i]) {
            fail(state, kMalformed, "a call argument is missing", call.span);
            return nullptr;
        }
        ir::ExprPtr arg = lower_expr(state, *call.operands[i]);
        if (!arg) {
            return nullptr;
        }
        args.push_back(std::move(arg));
    }
    return ir::make_invoke(std::move(target), std::move(args));
}

} // namespace tessera::compiler::lowering::internal
