// SPDX-License-Identifier: MIT

// ADR-140 section 2 (#1796): calls that are dynamic features, lowered only for the interpreted
// tier: a module-scope user type guard (`isDog(value)`) and `Array.isArray(value)`.

#include "expression_lowering_internal.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kUnsupported = "TESSERA_IR_UNSUPPORTED";
constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED";

} // namespace

std::optional<ir::ExprPtr> lower_dynamic_call(LoweringState& state, const jsx::Expr& expr,
                                              const jsx::Expr& callee) {
    // A module-scope user type guard helper is called as a predicate. The guard body is lowered
    // once per call with its parameter bound to the call argument.
    if (callee.kind == jsx::ExprKind::Identifier && state.context.tier == jsx::Tier::Interpreted &&
        state.context.type_guards != nullptr) {
        for (const TypeGuardBinding& guard : *state.context.type_guards) {
            if (guard.name != callee.text) {
                continue;
            }
            if (expr.operands.size() != 2 || !expr.operands[1] || guard.predicate == nullptr) {
                fail(state, kMalformed,
                     "the type guard `" + guard.name + "` takes exactly one argument", expr.span);
                return ir::ExprPtr{};
            }
            ir::ExprPtr value = lower_expr(state, *expr.operands[1]);
            if (!value) {
                return ir::ExprPtr{};
            }
            const std::size_t saved_scope = state.scope.size();
            state.scope.push_back(guard.param);
            ir::ExprPtr predicate = lower_expr(state, *guard.predicate);
            state.scope.resize(saved_scope);
            if (!predicate) {
                return ir::ExprPtr{};
            }
            return ir::make_type_guard(guard.param, std::move(value), std::move(predicate));
        }
    }
    // `Array.isArray(value)` is the array narrowing predicate.
    if (callee.kind == jsx::ExprKind::Member && callee.text == "isArray" &&
        callee.operands.size() == 1 && callee.operands[0] &&
        callee.operands[0]->kind == jsx::ExprKind::Identifier &&
        callee.operands[0]->text == "Array") {
        if (state.context.tier != jsx::Tier::Interpreted) {
            fail(state, kUnsupported,
                 "`Array.isArray` is a dynamic feature and is interpreted tier only", callee.span,
                 "compile the unit for the interpreted tier (ADR-140)");
            return ir::ExprPtr{};
        }
        if (expr.operands.size() != 2 || !expr.operands[1]) {
            fail(state, kMalformed, "`Array.isArray(...)` takes exactly one argument", expr.span);
            return ir::ExprPtr{};
        }
        ir::ExprPtr value = lower_expr(state, *expr.operands[1]);
        if (!value) {
            return ir::ExprPtr{};
        }
        std::vector<ir::ExprPtr> args;
        args.push_back(std::move(value));
        return ir::make_call("isArray", std::move(args));
    }
    return std::nullopt;
}

} // namespace tessera::compiler::lowering::internal
