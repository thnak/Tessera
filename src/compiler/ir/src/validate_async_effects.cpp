// SPDX-License-Identifier: MIT

// Async effects (ADR-104 decision 2, docs/specs/ir-v1.md section 2.1). An `await` action is a step
// boundary of the task an async effect becomes, so it may appear only at the top level of the
// handler of an effect marked `async`, never in an `if` branch, a timer callback or an ordinary
// handler. An async effect is an inline one (a native region cannot hold an `await`) and has no
// cleanup: the run is cancelled for it. The per-action shape is checked in `validate_actions.cpp`.

#include "validate_internal.hpp"

#include <string>
#include <unordered_set>

namespace tessera::compiler::ir {
namespace {

bool has_await(const std::vector<Action>& actions) {
    for (const Action& action : actions) {
        if (action.kind == ActionKind::Await || has_await(action.then_actions) ||
            has_await(action.else_actions)) {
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
        for (const Action& action : handler->actions) {
            if (action.kind != ActionKind::If) {
                continue;
            }
            if (has_await(action.then_actions) || has_await(action.else_actions)) {
                context.report("TESSERA_IR_UNSUPPORTED",
                               "an `await` of async effect `" + effect.id +
                                   "` is inside an `if`; a step boundary is top level only",
                               effect.source);
            }
        }
    }
    for (const Handler& handler : component.handlers) {
        if (async_handlers.count(handler.id) == 0 && has_await(handler.actions)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "handler `" + handler.id +
                               "` awaits, which only the body of an async effect may do",
                           component.source);
        }
    }
}

} // namespace tessera::compiler::ir
