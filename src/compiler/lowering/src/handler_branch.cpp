// SPDX-License-Identifier: MIT

// The statements of one `if`/`else` branch (split from handler_control.cpp when it reached the
// 500-line hard limit), including the async task-local forms a try body may hold (issue #1524).

#include "handler_control_internal.hpp"

#include <optional>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {

// The statements of one `if`/`else` branch. A branch is a `Block` (the parser wraps a bare
// statement in one), except an `else if`, which nests an `If` directly; both shapes are handled
// here.
std::vector<ir::Action> lower_branch(HookState& state, const jsx::Expr& branch,
                                     const jsx::Expr& arrow, ComponentNames& names) {
    std::vector<ir::Action> actions;
    const std::size_t task_mark = state.task_locals.size();
    struct TaskScopeGuard {
        HookState& state;
        std::size_t mark;
        ~TaskScopeGuard() {
            state.task_locals.resize(mark);
        }
    } task_guard{state, task_mark};
    if (branch.kind == jsx::ExprKind::If) {
        std::optional<ir::Action> nested = lower_if_action(state, branch, arrow, names);
        if (state.error || !nested) {
            return actions;
        }
        actions.push_back(std::move(*nested));
        return actions;
    }
    if (branch.kind != jsx::ExprKind::Block) {
        fail_hook(state, "TESSERA_IR_MALFORMED", "an `if` branch is a block", branch.span);
        return actions;
    }
    for (const jsx::ExprPtr& statement : branch.operands) {
        if (!statement) {
            fail_hook(state, "TESSERA_IR_MALFORMED", "a branch statement is missing", branch.span);
            return actions;
        }
        if (statement->kind == jsx::ExprKind::If) {
            std::optional<ir::Action> nested = lower_if_action(state, *statement, arrow, names);
            if (state.error || !nested) {
                return actions;
            }
            actions.push_back(std::move(*nested));
            continue;
        }
        // Issue #1524: the forms of an async effect's try body.
        if (statement->kind == jsx::ExprKind::Try) {
            std::optional<ir::Action> nested = lower_try_action(state, *statement, arrow, names);
            if (state.error || !nested) {
                return actions;
            }
            actions.push_back(std::move(*nested));
            continue;
        }
        if (statement->kind == jsx::ExprKind::Unary && statement->text == "await") {
            std::optional<ir::Action> step = lower_await_statement(state, *statement, names);
            if (!step) {
                return actions;
            }
            actions.push_back(std::move(*step));
            continue;
        }
        if (statement->kind == jsx::ExprKind::Const && statement->operands.size() == 1 &&
            statement->operands[0] && lower_await_const(state, *statement, names, actions)) {
            if (state.error) {
                return actions;
            }
            continue;
        }
        if (statement->kind == jsx::ExprKind::Const &&
            lower_task_const(state, *statement, names, actions)) {
            if (state.error) {
                return actions;
            }
            continue;
        }
        if (statement->kind == jsx::ExprKind::ForOf) {
            std::optional<ir::Action> loop = lower_for_each_action(state, *statement, arrow, names);
            if (state.error || !loop) {
                return actions;
            }
            actions.push_back(std::move(*loop));
            continue;
        }
        if (statement->kind == jsx::ExprKind::Const) {
            if (statement->operands.size() != 1 || !statement->operands[0]) {
                fail_hook(state, "TESSERA_IR_MALFORMED", "a branch local needs one initializer",
                          statement->span);
                return actions;
            }
            names.add_const_local(statement->text, statement->operands[0].get(),
                                  statement->type_annotation
                                      ? lower_written_type(*statement->type_annotation)
                                      : std::nullopt);
            continue;
        }
        // Issue #1533: an early `return;` is a `Return` action; the statements after it in this
        // branch are unreachable, exactly as in TSX and in the generated C++.
        if (statement->kind == jsx::ExprKind::Return) {
            std::optional<ir::Action> early = lower_return_action(state, *statement);
            if (state.error || !early) {
                return actions;
            }
            actions.push_back(std::move(*early));
            continue;
        }
        // Issue #1533: `break;`/`continue;` bind the innermost enclosing loop.
        if (statement->kind == jsx::ExprKind::BreakContinue) {
            std::optional<ir::Action> jump = lower_jump_action(state, *statement);
            if (state.error || !jump) {
                return actions;
            }
            actions.push_back(std::move(*jump));
            continue;
        }
        // Issue #1705: a ternary of two calls, or a `!`-negated single call, in a branch is the
        // same conditional statement the body path accepts (`lower_conditional_call`).
        if (std::optional<ir::Action> conditional =
                lower_conditional_call(state, *statement, arrow, names);
            conditional || state.error) {
            if (!conditional) {
                return actions;
            }
            actions.push_back(std::move(*conditional));
            continue;
        }
        // `guard && call(...)`: the call runs only when the pure guard holds (issue #236), the
        // same guard form the body path accepts (`lower_statements`).
        ir::ExprPtr guard;
        const jsx::Expr* call_statement = statement.get();
        if (statement->kind == jsx::ExprKind::Binary && statement->text == "&&" &&
            statement->operands.size() == 2 && statement->operands[0] && statement->operands[1]) {
            guard = lower_component_expression(state, *statement->operands[0], names);
            if (state.error || !guard) {
                return actions;
            }
            call_statement = statement->operands[1].get();
        }
        // A setter, `.set`, `focus`/`blur` or callback call: the same rules as the body.
        std::optional<ir::Action> action = lower_call_action(state, *call_statement, arrow, names);
        if (!action && !state.error) {
            // A statement with no action form would otherwise end the branch without a word.
            fail_hook(
                state, "TESSERA_IR_UNSUPPORTED",
                "a statement of an `if` branch is a setter call, an animated-value `.set(...)` "
                "call, `focus`/`blur`, a callback or service call, a conditional call, or a "
                "nested `if`",
                statement->span);
        }
        if (state.error || !action) {
            return actions;
        }
        action->guard = std::move(guard);
        actions.push_back(std::move(*action));
    }
    return actions;
}

} // namespace tessera::compiler::lowering::internal
