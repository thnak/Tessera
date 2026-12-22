// SPDX-License-Identifier: MIT
//
// A prop is written once only when its expression can never change. A catalog message depends on
// the locale epoch and a call may read anything, although both can have only literal operands.

#include "props/emit_props.hpp"
#include "tessera/testing/err_stream.hpp"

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

    if (!expr_is_constant(literal) || expr_is_constant(message) || expr_is_constant(call)) {
        tessera::testing::err() << "codegen_constant_expr: wrong constness\n";
        return 1;
    }
    return 0;
}
