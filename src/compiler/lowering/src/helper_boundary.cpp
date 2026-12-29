// SPDX-License-Identifier: MIT

// The declared types of an inlined pure helper (ADR-128, docs/specs/pure-helpers-v1.md section 5).

#include "expression_lowering_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "tessera/compiler/ir/numeric_expr_type.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::lowering::internal {

// ADR-128: an inlined value crosses the type a helper declared for it. A function call would
// convert a number to the parameter or return type, so the conversion is written here; a value of
// another kind (or a fraction where an integer is declared) is rejected.
ir::ExprPtr cross_helper_boundary(LoweringState& state, ir::ExprPtr value,
                                  const jsx::HelperBoundary& boundary, jsx::Span span) {
    const std::optional<std::string> target =
        boundary.type ? lower_written_type(*boundary.type) : std::nullopt;
    const bool numeric = target && ir::is_numeric_type(*target);
    if (!target || (!numeric && *target != "string" && *target != "bool")) {
        return value;
    }
    std::string actual = static_type(state.context, *value);
    if (actual.empty()) {
        actual = ir::numeric_expr_type(
            *value, [&](const ir::Expr& ref) { return static_type(state.context, ref); });
    }
    // `float` and `double` are one TypeScript `number`: only an integer needs converting.
    if (actual == *target || (ir::is_floating_type(actual) && ir::is_floating_type(*target))) {
        return value;
    }
    const bool narrows = numeric && ir::is_floating_type(actual) && !ir::is_floating_type(*target);
    if (!actual.empty() && (narrows || numeric != ir::is_numeric_type(actual))) {
        fail(state, "TESSERA_REACT_HELPER_CALL",
             boundary.label + " is `" + *target + "`, not `" + actual + "`", span,
             "pass a value of the declared type");
        return nullptr;
    }
    if (!numeric) {
        return value;
    }
    // An integer literal in a floating position is the floating literal the author means.
    if (value->kind == ir::ExprKind::Literal && ir::is_floating_type(*target)) {
        if (const std::int64_t* integer = std::get_if<std::int64_t>(&value->literal)) {
            return ir::make_literal(static_cast<double>(*integer));
        }
    }
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(value));
    return ir::make_call(*target, std::move(args));
}

} // namespace tessera::compiler::lowering::internal
