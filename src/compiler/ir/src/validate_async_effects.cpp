// SPDX-License-Identifier: MIT

// Async effects (ADR-104 decision 2, docs/specs/ir-v1.md section 2.1). An `await` action is a step
// boundary of the task an async effect becomes, so it may appear only at the top level of the
// handler of an effect marked `async`, never in an `if` branch, a timer callback or an ordinary
// handler. An async effect is an inline one (a native region cannot hold an `await`) and has no
// cleanup: the run is cancelled for it. The per-action shape is checked in `validate_actions.cpp`.
// ADR-124 adds the async *handler* (`Handler::async`, an `async` arrow or a promise chain): the
// same step rules, plus a bound of 8 steps and 8 slots and the error route.

#include "validate_internal.hpp"

#include <algorithm>
#include <string>
#include <unordered_set>

namespace tessera::compiler::ir {
namespace {

bool has_await(const std::vector<Action>& actions) {
    for (const Action& action : actions) {
        bool nested = false;
        for_each_child_list(
            action, [&](const std::vector<Action>& list) { nested = nested || has_await(list); });
        if (action.kind == ActionKind::Await || nested) {
            return true;
        }
    }
    return false;
}

bool has_try(const std::vector<Action>& actions) {
    for (const Action& action : actions) {
        bool nested = false;
        for_each_child_list(
            action, [&](const std::vector<Action>& list) { nested = nested || has_try(list); });
        if (action.kind == ActionKind::Try || nested) {
            return true;
        }
    }
    return false;
}

// A step boundary may be at the top level or in the try body of a `Try` (C++ forbids `co_await`
// in a handler, so a catch or finally body is straight-line setter code, and an `if` branch is
// not split at awaits). Returns true when some `await` sits elsewhere.
bool misplaced_await(const std::vector<Action>& actions) {
    for (const Action& action : actions) {
        if (action.kind == ActionKind::Join) {
            continue; // its children are the one step, started together (ADR-124 slice 6)
        }
        if (action.kind == ActionKind::Try) {
            if (misplaced_await(action.then_actions) || has_await(action.catch_actions) ||
                has_await(action.finally_actions)) {
                return true;
            }
        } else if (has_await(action.then_actions) || has_await(action.else_actions)) {
            return true;
        }
    }
    return false;
}

std::size_t count_awaits(const std::vector<Action>& actions) {
    std::size_t total = 0;
    for (const Action& action : actions) {
        total += action.kind == ActionKind::Await || action.kind == ActionKind::Join ? 1 : 0;
        if (action.kind == ActionKind::Join) {
            continue; // one step, whatever the number of children
        }
        for_each_child_list(action,
                            [&](const std::vector<Action>& list) { total += count_awaits(list); });
    }
    return total;
}

bool is_handler_value(const Handler& handler, const std::string& name) {
    return std::ranges::any_of(handler.params,
                               [&name](const Param& param) { return param.name == name; }) ||
           std::ranges::find(handler.captures, name) != handler.captures.end();
}

void validate_async_names(ValidationContext& context, const Handler& handler,
                          const std::vector<Action>& actions, const SourceSpan& where) {
    for (const Action& action : actions) {
        if (action.kind == ActionKind::PreventDefault ||
            action.kind == ActionKind::StopPropagation) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "async handler `" + handler.id +
                               "` cannot prevent or stop an event it runs after",
                           where);
        }
        const bool binds = action.kind == ActionKind::Await || action.kind == ActionKind::Join ||
                           action.kind == ActionKind::CreateTask || action.kind == ActionKind::Try;
        if (binds && !action.result.empty() && is_handler_value(handler, action.result)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "async handler `" + handler.id + "` binds `" + action.result +
                               "`, which names one of its parameters",
                           where);
        }
        for_each_child_list(action, [&](const std::vector<Action>& list) {
            validate_async_names(context, handler, list, where);
        });
    }
}

// ADR-124 decision 5.2: an awaited service call (a step that can fail) outside every `try` that
// has a `catch` has no error route. A `try` with only a `finally` does not route.
bool unrouted_await(const std::vector<Action>& actions, bool routed) {
    return std::ranges::any_of(actions, [&](const Action& action) {
        if (action.kind == ActionKind::Await && action.method != "sleep" && !routed) {
            return true;
        }
        // A join rejects when a child fails, except `allSettled`, which turns failures into values.
        if (action.kind == ActionKind::Join) {
            return action.method != "allSettled" && !routed;
        }
        if (action.kind == ActionKind::Try) {
            return unrouted_await(action.then_actions, routed || action.has_catch);
        }
        return unrouted_await(action.then_actions, routed) ||
               unrouted_await(action.else_actions, routed);
    });
}

namespace {

struct TaskLocalInfo {
    std::string name;
    std::string type;
    bool consumed = false;
};

// Every `CreateTask` in a list that may not hold one (an `if` branch, catch, finally, etc.):
// ADR-104 decision 2 keeps a task local at the top level of an async body or its try body.
void reject_task_creation(ValidationContext& context, const std::vector<Action>& actions,
                          const SourceSpan& where, bool report) {
    for (const Action& action : actions) {
        if (action.kind == ActionKind::CreateTask) {
            if (report) {
                context.report("TESSERA_IR_UNSUPPORTED",
                               "a task local is only at the top level of an async effect or "
                               "handler or in a try body",
                               where);
            }
            return;
        }
        for_each_child_list(action, [&](const std::vector<Action>& list) {
            reject_task_creation(context, list, where, report);
        });
    }
}

// Validates the task locals of one action list and awaits on them. `scope` holds the locals
// visible from enclosing lists; locals created in this list are consumed here or in a nested try,
// and every one must be awaited exactly once (a Task is single-consumer).
void validate_task_actions(ValidationContext& context, const std::vector<Action>& actions,
                           std::vector<TaskLocalInfo>& scope, const SourceSpan& where,
                           bool report_placement) {
    const std::size_t base = scope.size();
    for (const Action& action : actions) {
        if (action.kind == ActionKind::CreateTask) {
            for (const TaskLocalInfo& local : scope) {
                if (local.name == action.result) {
                    context.report("TESSERA_IR_MALFORMED",
                                   "task local `" + action.result +
                                       "` shadows a task already in scope",
                                   where);
                    break;
                }
            }
            scope.push_back(TaskLocalInfo{action.result, action.result_type, false});
            continue;
        }
        if (action.kind == ActionKind::Await && action.method == "task") {
            TaskLocalInfo* local = nullptr;
            for (auto it = scope.rbegin(); it != scope.rend(); ++it) {
                if (it->name == action.target) {
                    local = &*it;
                    break;
                }
            }
            if (local == nullptr) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "await target `" + action.target + "` is not a declared task local",
                               where);
            } else if (local->consumed) {
                context.report("TESSERA_IR_MALFORMED",
                               "task local `" + action.target + "` is awaited more than once",
                               where);
            } else {
                local->consumed = true;
                if (local->type == "void") {
                    if (!action.result.empty()) {
                        context.report("TESSERA_IR_MALFORMED",
                                       "`" + action.result + "` has no value: task `" +
                                           action.target + "` returns no value",
                                       where);
                    }
                } else if (!action.result.empty() && !local->type.empty() &&
                           action.result_type != local->type) {
                    context.report("TESSERA_IR_MALFORMED",
                                   "awaited task `" + action.target + "` is typed `" + local->type +
                                       "`, not `" + action.result_type + "`",
                                   where);
                }
            }
            continue;
        }
        if (action.kind == ActionKind::Try) {
            validate_task_actions(context, action.then_actions, scope, where, report_placement);
            reject_task_creation(context, action.catch_actions, where, report_placement);
            reject_task_creation(context, action.finally_actions, where, report_placement);
            continue;
        }
        for_each_child_list(action, [&](const std::vector<Action>& list) {
            reject_task_creation(context, list, where, report_placement);
        });
    }
    for (std::size_t i = base; i < scope.size(); ++i) {
        if (!scope[i].consumed) {
            context.report("TESSERA_IR_MALFORMED",
                           "task local `" + scope[i].name +
                               "` is never awaited; a task must be awaited once",
                           where);
        }
    }
    scope.resize(base);
}

} // namespace

bool has_create_task(const std::vector<Action>& actions) {
    for (const Action& action : actions) {
        if (action.kind == ActionKind::CreateTask) {
            return true;
        }
        bool nested = false;
        for_each_child_list(action, [&](const std::vector<Action>& list) {
            nested = nested || has_create_task(list);
        });
        if (nested) {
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

void validate_async_use(ValidationContext& context, const Component& component) {
    std::unordered_set<std::string> async_handlers;
    for (const Effect& effect : component.effects) {
        if (!effect.async) {
            continue;
        }
        async_handlers.insert(effect.handler);
        if (effect.handler.rfind("handler::", 0) != 0) {
            context.report("TESSERA_IR_MALFORMED",
                           "async effect `" + effect.id + "` must run an inline handler",
                           effect.source);
        }
        if (!effect.cleanup.empty()) {
            context.report("TESSERA_IR_MALFORMED",
                           "async effect `" + effect.id + "` has no cleanup: its run is cancelled",
                           effect.source);
        }
        const Handler* handler = find_handler(component, effect.handler);
        if (handler == nullptr) {
            continue;
        }
        const bool misplaced = misplaced_await(handler->actions);
        if (misplaced) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "an `await` of async effect `" + effect.id +
                               "` is inside an `if`, a catch or a finally; a step boundary is top "
                               "level or in a try body",
                           effect.source);
        }
        std::vector<TaskLocalInfo> tasks;
        validate_task_actions(context, handler->actions, tasks, effect.source, !misplaced);
    }
    std::size_t slots = 0;
    for (const Handler& handler : component.handlers) {
        if (async_handlers.contains(handler.id)) {
            continue;
        }
        const bool steps = has_await(handler.actions) || has_try(handler.actions) ||
                           has_create_task(handler.actions);
        if (!handler.async) {
            if (steps) {
                context.report("TESSERA_IR_UNSUPPORTED",
                               "handler `" + handler.id +
                                   "` awaits or uses try but is not marked `async`; only an async "
                                   "handler or the body of an async effect may",
                               component.source);
            }
            continue;
        }
        // ADR-124 (async handlers and chains): the handler is a task with one slot of its
        // component.
        ++slots;
        if (!has_await(handler.actions)) {
            context.report("TESSERA_IR_MALFORMED",
                           "handler `" + handler.id + "` is marked `async` but awaits nothing",
                           component.source);
        }
        // The run keeps its own copies of the parameters and captures, so no step local may take
        // their names, and the event they came from is gone before its first step.
        validate_async_names(context, handler, handler.actions, component.source);
        const bool misplaced = misplaced_await(handler.actions);
        if (misplaced) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "an `await` of async handler `" + handler.id +
                               "` is inside an `if`, a catch or a finally; a step boundary is top "
                               "level or in a try body",
                           component.source);
        }
        std::vector<TaskLocalInfo> tasks;
        validate_task_actions(context, handler.actions, tasks, component.source, !misplaced);
        if (count_awaits(handler.actions) > 8) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "async handler `" + handler.id + "` has more than 8 steps (ADR-124)",
                           component.source);
        }
        if (unrouted_await(handler.actions, false)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "async handler `" + handler.id +
                               "` awaits a service call outside a `try` with a `catch`: a failing "
                               "step needs an error route (ADR-124 decision 5)",
                           component.source);
        }
    }
    if (slots > 8) {
        context.report("TESSERA_IR_UNSUPPORTED",
                       "component has " + std::to_string(slots) +
                           " async handlers; the limit is 8 (ADR-124)",
                       component.source);
    }
}

} // namespace tessera::compiler::ir
