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

// ADR-124 decision 5.2: an awaited service call (a step that can fail) outside every `try` that
// has a `catch` has no error route. A `try` with only a `finally` does not route.
bool unrouted_await(const std::vector<Action>& actions, bool routed) {
    return std::ranges::any_of(actions, [&](const Action& action) {
        if (action.kind == ActionKind::Await && action.method == "call" && !routed) {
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
        if (misplaced_await(handler->actions)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "an `await` of async effect `" + effect.id +
                               "` is inside an `if`, a catch or a finally; a step boundary is top "
                               "level or in a try body",
                           effect.source);
        }
    }
    std::size_t slots = 0;
    for (const Handler& handler : component.handlers) {
        if (async_handlers.contains(handler.id)) {
            continue;
        }
        const bool steps = has_await(handler.actions) || has_try(handler.actions);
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
        if (!handler.params.empty() || !handler.captures.empty()) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "async handler `" + handler.id +
                               "` takes no parameters and reads no list-template locals in V1",
                           component.source);
        }
        if (misplaced_await(handler.actions)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "an `await` of async handler `" + handler.id +
                               "` is inside an `if`, a catch or a finally; a step boundary is top "
                               "level or in a try body",
                           component.source);
        }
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
