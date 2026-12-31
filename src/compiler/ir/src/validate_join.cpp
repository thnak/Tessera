// SPDX-License-Identifier: MIT

// `join` actions (ADR-124 slice 6, docs/specs/ir-v1.md section 2.1): `Promise.all` / `race` /
// `allSettled` over 2 to 8 awaited service calls. Where a join may appear (top level or a try body,
// with an error route unless `allSettled`) is the per-component rule of `validate_async_use`.

#include "validate_internal.hpp"

#include <algorithm>
#include <string>

namespace tessera::compiler::ir {

void validate_join(ValidationContext& context, const ComponentScope& scope, LocalNames& visible,
                   const Action& action, const SourceSpan& where) {
    const bool race = action.method == "race";
    if (!race && action.method != "all" && action.method != "allSettled") {
        context.report("TESSERA_IR_MALFORMED", "a `join` action is `all`, `race` or `allSettled`",
                       where);
    }
    if (!action.target.empty() || action.value || action.guard) {
        context.report("TESSERA_IR_MALFORMED",
                       "a `join` action carries only its method, children and result", where);
    }
    if (action.then_actions.size() < 2 || action.then_actions.size() > 8) {
        context.report("TESSERA_IR_MALFORMED", "a `join` has 2 to 8 children (ADR-124 decision 6)",
                       where);
    }
    bool bound_child = false;
    bool not_a_call = false;
    bool bad_race = false;
    bool bad_void = false;
    for (const Action& child : action.then_actions) {
        not_a_call = not_a_call || child.kind != ActionKind::Await ||
                     (child.method != "call" && child.method != "fetch");
        const bool void_child = child.result_type.empty() || child.result_type == "void";
        bound_child = bound_child || !child.result.empty();
        bad_race =
            bad_race || (race && (!child.result.empty() ||
                                  child.result_type != action.then_actions.front().result_type));
        bad_void = bad_void || (void_child && (action.method != "all" || !child.result.empty()));
    }
    if (not_a_call) {
        context.report("TESSERA_IR_MALFORMED",
                       "every child of a `join` is an awaited service call or `fetch`", where);
    }
    if (bad_race) {
        context.report("TESSERA_IR_MALFORMED",
                       "the children of a `race` bind nothing and share one result type", where);
    }
    if (bad_void) {
        context.report("TESSERA_IR_MALFORMED",
                       "only a `join` of `all` may have a child that returns no value, and "
                       "it cannot be bound",
                       where);
    }
    if (!race && !action.result.empty()) {
        context.report("TESSERA_IR_MALFORMED",
                       "only a `race` has a result of its own; `all` and `allSettled` "
                       "bind their children",
                       where);
    }
    if (bound_child && !race && std::ranges::any_of(action.then_actions, [](const Action& child) {
            return child.result.empty();
        })) {
        context.report("TESSERA_IR_MALFORMED", "a destructured `join` names every child", where);
    }
    validate_actions(context, scope, visible, action.then_actions, where);
    for (const Action& child : action.then_actions) {
        if (!child.result.empty()) {
            visible.push_back(child.result);
        }
    }
    if (!action.result.empty()) {
        if (action.result_type.empty()) {
            context.report("TESSERA_IR_MALFORMED",
                           "a race result `" + action.result + "` has no type", where);
        }
        visible.push_back(action.result);
    }
}

} // namespace tessera::compiler::ir
