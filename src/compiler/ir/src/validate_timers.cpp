// SPDX-License-Identifier: MIT

// Timer ownership (ADR-104, docs/specs/ir-v1.md section 2.1). A timer is started by a
// `startTimer` action of an effect's handler and belongs to that effect: its cleanup, a change of
// its dependencies and unmount cancel it. So a timer action may only appear in the handler (or
// cleanup) of an effect, every call site is started once, and a `clearTimer` names a call site the
// same effect started. The per-action shape (prefix, kind, callback) is checked in
// `validate_actions.cpp`.

#include "validate_internal.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>

namespace tessera::compiler::ir {
namespace {

bool is_timer_action(const Action& action) {
    return action.kind == ActionKind::StartTimer || action.kind == ActionKind::ClearTimer;
}

bool has_timer_action(const std::vector<Action>& actions) {
    for (const Action& action : actions) {
        bool nested = false;
        for_each_child_list(action, [&](const std::vector<Action>& list) {
            nested = nested || has_timer_action(list);
        });
        if (is_timer_action(action) || nested) {
            return true;
        }
    }
    return false;
}

const Handler* find_handler(const Component& component, const std::string& id) {
    for (const Handler& handler : component.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

} // namespace

void validate_timer_use(ValidationContext& context, const Component& component) {
    std::unordered_set<std::string> effect_handlers;
    std::unordered_set<std::string> started_anywhere;
    for (const Effect& effect : component.effects) {
        effect_handlers.insert(effect.handler);
        effect_handlers.insert(effect.cleanup);
        std::unordered_set<std::string> started;
        if (const Handler* handler = find_handler(component, effect.handler)) {
            for (const Action& action : handler->actions) {
                if (action.kind != ActionKind::StartTimer) {
                    continue;
                }
                started.insert(action.target);
                if (!started_anywhere.insert(action.target).second) {
                    context.report("TESSERA_IR_DUPLICATE_ID",
                                   "timer call site `" + action.target + "` is started twice",
                                   effect.source);
                }
            }
        }
        for (const std::string& id : {effect.handler, effect.cleanup}) {
            const Handler* handler = find_handler(component, id);
            if (handler == nullptr) {
                continue;
            }
            for (const Action& action : handler->actions) {
                if (action.kind == ActionKind::ClearTimer && started.count(action.target) == 0) {
                    context.report("TESSERA_IR_UNRESOLVED",
                                   "`clearTimer` names `" + action.target +
                                       "`, which this effect did not start",
                                   effect.source);
                }
            }
        }
    }
    for (const Handler& handler : component.handlers) {
        if (effect_handlers.count(handler.id) == 0 && has_timer_action(handler.actions)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "handler `" + handler.id +
                               "` starts or clears a timer, which only an effect body may do",
                           component.source);
        }
    }
}

// Issue #1611: a `startTimer` of method `now` (`useNow`) names the float state cell it writes in
// `result` and has no callback.
void validate_clock_timer(ValidationContext& context, const ComponentScope& scope,
                          const Action& action, const SourceSpan& where) {
    if (!action.callback.empty() || action.latest_callback) {
        context.report("TESSERA_IR_MALFORMED", "a `now` timer runs no callback", where);
    }
    const State* cell = nullptr;
    if (scope.component != nullptr) {
        for (const State& state : scope.component->state) {
            if (state.id == action.result) {
                cell = &state;
            }
        }
    }
    if (cell == nullptr) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "the `now` timer writes `" + action.result + "`, which is not a state cell",
                       where);
    } else if (!is_floating_type(cell->type)) {
        context.report("TESSERA_IR_MALFORMED",
                       "the `now` timer writes milliseconds into `" + action.result +
                           "`, which must be a `float` state cell",
                       where);
    }
}

} // namespace tessera::compiler::ir
