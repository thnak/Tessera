// SPDX-License-Identifier: MIT
//
// A prop is written once only when its expression can never change. A catalog message depends on
// the locale epoch and a call may read anything, although both can have only literal operands, and
// a template is as constant as the expressions it substitutes.

#include "props/emit_props.hpp"
#include "tessera/testing/err_stream.hpp"

#include <utility>
#include <vector>

int main() {
    namespace ir = tessera::compiler::ir;
    using tessera::compiler::codegen::internal::expr_is_constant;

    ir::Expr literal;
    literal.kind = ir::ExprKind::Literal;
    ir::Expr message;
    message.kind = ir::ExprKind::Message;
    message.id = "bar.menu";
    ir::Expr call;
    call.kind = ir::ExprKind::Call;

    std::vector<ir::TemplatePart> fixed_parts;
    fixed_parts.push_back(ir::text_part("3 pages"));
    const ir::ExprPtr fixed_text = ir::make_template(std::move(fixed_parts));
    std::vector<ir::TemplatePart> live_parts;
    live_parts.push_back(ir::expr_part(ir::make_ref("state::pages")));
    live_parts.push_back(ir::text_part(" pages"));
    const ir::ExprPtr live_text = ir::make_template(std::move(live_parts));

    if (!expr_is_constant(*fixed_text) || expr_is_constant(*live_text)) {
        tessera::testing::err() << "codegen_constant_expr: wrong constness of a template\n";
        return 1;
    }
    if (!expr_is_constant(literal) || expr_is_constant(message) || expr_is_constant(call)) {
        tessera::testing::err() << "codegen_constant_expr: wrong constness\n";
        return 1;
    }
    return 0;
}
