// SPDX-License-Identifier: MIT

// `for (const x of list) { ... }` in a handler body (ADR-111 item 1): one `ForEach` action whose
// body lowers by the `if`-branch rules. Split from handler_control.cpp (file-size limit). Issue
// #1533 adds the loop jumps and the early return that live in the same bodies.

#include "expression_lowering_internal.hpp"
#include "handler_control_internal.hpp"

#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kJumpHint =
    "write the jump inside `for (const item of list) { ... }` in a sync handler";

} // namespace

// A `break`/`continue` statement (issue #1533). The parser already bound the jump to a loop; the
// lowering repeats the placement rules the IR validator owns, so a hand-built analysis reaches
// the same named rejection: no jump in an async handler or effect (the step splitter owns those
// bodies), none at loop depth zero.
std::optional<ir::Action> lower_jump_action(HookState& state, const jsx::Expr& statement) {
    const std::string& word = statement.text;
    if (state.in_async_effect || state.in_async_handler) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "a `" + word +
                      "` cannot cross an async step boundary: the generated coroutine is split "
                      "at its awaits",
                  statement.span, std::string(kJumpHint));
        return std::nullopt;
    }
    if (state.loop_depth == 0) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "a `" + word +
                      "` is only supported inside a handler loop: `for (const item of list) { "
                      "... }`",
                  statement.span, std::string(kJumpHint));
        return std::nullopt;
    }
    ir::Action action;
    action.kind = word == "break" ? ir::ActionKind::Break : ir::ActionKind::Continue;
    return action;
}

// A bare `return;` (issue #1533) as the `Return` action. Statements after it in the same list
// are unreachable in TSX exactly as in the IR and the generated C++, so they lower normally and
// never run; the old truncation is gone because a `return` inside a loop body must still reach
// the handler end, which a truncated list cannot say. A valued return stays the preview body's
// final return (section 9.3) and is rejected here; an async body rejects by name.
std::optional<ir::Action> lower_return_action(HookState& state, const jsx::Expr& statement) {
    if (statement.kind != jsx::ExprKind::Return) {
        return std::nullopt;
    }
    if (!statement.operands.empty()) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`return <value>` is only allowed as the last statement of a preview body",
                  statement.span, "write `return;` to leave the handler early");
        return std::nullopt;
    }
    if (state.in_async_effect || state.in_async_handler) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`return;` cannot cross an async step boundary: the generated coroutine is "
                  "split at its awaits",
                  statement.span, "leave the handler by guarding the statements after it");
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Return;
    return action;
}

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
    source = wrap_map_loop_source(*statement.operands[0], std::move(source), names);
    if (!ir::is_list_source(*source)) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "a handler loop walks a list reference or a derived list (a `filter`/`slice`/"
                  "`sort`/`map` chain, a spread, a Set or `Object.keys`) of one",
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
    // Issue #1533: the body lowers one loop deeper, so its jumps bind this loop.
    ++state.loop_depth;
    action.then_actions = lower_branch(state, *statement.operands[1], arrow, names);
    --state.loop_depth;
    names.truncate_locals(mark);
    if (state.error) {
        return std::nullopt;
    }
    return action;
}

} // namespace tessera::compiler::lowering::internal
