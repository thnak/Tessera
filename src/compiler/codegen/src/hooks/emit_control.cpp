// SPDX-License-Identifier: MIT

// Control-flow actions as C++ statements: `If` (ADR-066 item 2), `ForEach` (ADR-111 item 1) and
// the loop jumps / early return (issue #1533). Split from `emit_expr_actions.cpp` at the
// file-size limit, so the jumps live with the loop that consumes them.
// Split from `emit_expr_actions.cpp`, which reached the file-size limit.

#include "emit_control.hpp"
#include "emit_expr_actions.hpp"
#include "emit_payload_locals.hpp"
#include "expr/emit_expr.hpp"
#include "plan/emit_dynamic_plan_util.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

using plan_detail::list_element_type;
using plan_detail::loop_source_type;
using plan_detail::reserved_loop_local;

bool emit_jump_action(const ir::Action& action, std::string& body) {
    // Issue #1533: a loop jump is the real C++ jump of the generated `for`; the validator has
    // already placed it inside that loop (never in a try, never in an async body). An early
    // return jumps to the handler trailer label the sync emitter writes after the body, so the
    // effect flush and the schedule below it still run exactly once.
    if (action.kind == ir::ActionKind::Break) {
        body += "break;\n";
        return true;
    }
    if (action.kind == ir::ActionKind::Continue) {
        body += "continue;\n";
        return true;
    }
    if (action.kind == ir::ActionKind::Return) {
        body += "goto tessera_return;\n";
        return true;
    }
    return false;
}

bool emit_control_action(const ir::Action& action, const ir::Component& component,
                         std::span<const ir::Param> params, std::span<const ir::RecordType> records,
                         std::string& body, std::string& error) {
    if (action.kind == ir::ActionKind::If) {
        // The branches go through `emit_actions`, so nesting needs no special case. The guard is
        // the condition, which is why this runs before the guarded-statement path.
        if (!action.guard) {
            error = "an `if` action has no condition";
            return false;
        }
        const ExprEmission condition =
            emit_expr(*action.guard, component, payload_field_locals(params));
        if (!condition.error.empty()) {
            error = condition.error;
            return false;
        }
        std::optional<std::string> then_body =
            emit_actions(action.then_actions, component, params, records, error);
        if (!then_body) {
            return false;
        }
        body += "if (" + condition.text + ") {\n" + *then_body + "}";
        if (!action.else_actions.empty()) {
            std::optional<std::string> else_body =
                emit_actions(action.else_actions, component, params, records, error);
            if (!else_body) {
                return false;
            }
            body += " else {\n" + *else_body + "}";
        }
        body += "\n";
        return true;
    }
    // `for (const auto& item : <source>) { ... }`. The item's IR type comes from the declared
    // `list<T>` of the source's innermost ref, so the body reads it like any typed handler
    // parameter. A derived source (`filter`/`slice`) is a temporary the range-for keeps alive.
    if (!action.value || action.item.empty()) {
        error = "a `forEach` action needs a source and an item";
        return false;
    }
    if (reserved_loop_local(action.item)) {
        error = "the loop item `" + action.item +
                "` must not shadow generated code names (`node_*`, `tessera_*`, ...); rename it";
        return false;
    }
    const std::optional<std::string> source_type =
        loop_source_type(component, *action.value, records);
    const std::optional<std::string> element =
        source_type ? list_element_type(*source_type) : std::nullopt;
    if (!element) {
        error = "the loop source of a handler `for...of` has no declared `list<T>` type";
        return false;
    }
    const ExprEmission source = emit_expr(*action.value, component, payload_field_locals(params));
    if (!source.error.empty()) {
        error = source.error;
        return false;
    }
    std::vector<ir::Param> inner(params.begin(), params.end());
    inner.push_back(ir::Param{action.item, *element});
    std::optional<std::string> loop_body =
        emit_actions(action.then_actions, component, inner, records, error);
    if (!loop_body) {
        return false;
    }
    // A body that never reads the item is valid TSX, so the local must not warn.
    body += "for ([[maybe_unused]] const auto& " + action.item + " : " + source.text + ") {\n" +
            *loop_body + "}\n";
    return true;
}

} // namespace tessera::compiler::codegen::internal
