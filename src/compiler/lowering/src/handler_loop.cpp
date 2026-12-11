// SPDX-License-Identifier: MIT

// `for (const x of list) { ... }` in a handler body (ADR-111 item 1): one `ForEach` action whose
// body lowers by the `if`-branch rules. Split from handler_control.cpp (file-size limit).

#include "handler_control_internal.hpp"

namespace tessera::compiler::lowering::internal {

std::optional<ir::Action> lower_for_each_action(HookState& state, const jsx::Expr& statement,
                                                const jsx::Expr& arrow, ComponentNames& names) {
    if (statement.operands.size() != 2 || !statement.operands[0] || !statement.operands[1] ||
        statement.text.empty()) {
        fail_hook(state, "TESSERA_IR_MALFORMED", "a `for...of` needs an item, a list and a body",
                  statement.span);
        return std::nullopt;
    }
    ir::ExprPtr source = lower_component_expression(state, *statement.operands[0], names);
    if (state.error || !source) {
        return std::nullopt;
    }
    if (!ir::is_list_source(*source)) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "a handler loop walks a list reference or a `filter`/`slice`/`sort` of one",
                  statement.operands[0]->span,
                  "write `for (const row of rows)` or `for (const row of rows.filter(r => r.on))`");
        return std::nullopt;
    }
    // The item is an action local for the body only: the mark drops it after the loop.
    const std::size_t mark = names.local_count();
    names.add_local(statement.text);
    ir::Action action;
    action.kind = ir::ActionKind::ForEach;
    action.value = std::move(source);
    action.item = statement.text;
    action.then_actions = lower_branch(state, *statement.operands[1], arrow, names);
    names.truncate_locals(mark);
    if (state.error) {
        return std::nullopt;
    }
    return action;
}

} // namespace tessera::compiler::lowering::internal
