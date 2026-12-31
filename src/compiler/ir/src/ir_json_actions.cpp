// SPDX-License-Identifier: MIT

// Actions to JSON. Split from ir_json_node.cpp, which reached the 500-line limit; the subject is
// the handler action list, not the expressions and nodes around it.

#include "ir_json_internal.hpp"
#include "tessera/compiler/ir/ir_json.hpp"

#include <utility>

namespace tessera::compiler::ir {

JsonValue actions_to_json(const std::vector<Action>& actions) {
    JsonValue list = JsonValue::array();
    for (const auto& action : actions) {
        JsonValue json = JsonValue::object();
        const char* kind = "animSet";
        if (action.kind == ActionKind::Set) {
            kind = "set";
        } else if (action.kind == ActionKind::Focus) {
            kind = "focus";
        } else if (action.kind == ActionKind::Blur) {
            kind = "blur";
        } else if (action.kind == ActionKind::ScrollIntoView) {
            kind = "scrollIntoView";
        } else if (action.kind == ActionKind::ScrollTo) {
            kind = "scrollTo";
        } else if (action.kind == ActionKind::ScrollBy) {
            kind = "scrollBy";
        } else if (action.kind == ActionKind::PreventDefault) {
            kind = "preventDefault";
        } else if (action.kind == ActionKind::OverlayFocusFirst) {
            kind = "overlayFocusFirst";
        } else if (action.kind == ActionKind::CallProp) {
            kind = "callProp";
        } else if (action.kind == ActionKind::If) {
            kind = "if";
        } else if (action.kind == ActionKind::ForEach) {
            kind = "forEach";
        } else if (action.kind == ActionKind::Dispatch) {
            kind = "dispatch";
        } else if (action.kind == ActionKind::CallService) {
            kind = "callService";
        } else if (action.kind == ActionKind::StopPropagation) {
            kind = "stopPropagation";
        } else if (action.kind == ActionKind::StartTimer) {
            kind = "startTimer";
        } else if (action.kind == ActionKind::ClearTimer) {
            kind = "clearTimer";
        } else if (action.kind == ActionKind::Await) {
            kind = "await";
        } else if (action.kind == ActionKind::Try) {
            kind = "try";
        } else if (action.kind == ActionKind::Mutate) {
            kind = "mutate";
        } else if (action.kind == ActionKind::FieldArray) {
            kind = "fieldArray";
        } else if (action.kind == ActionKind::Join) {
            kind = "join";
        } else if (action.kind == ActionKind::Break) {
            kind = "break";
        } else if (action.kind == ActionKind::Continue) {
            kind = "continue";
        } else if (action.kind == ActionKind::Return) {
            kind = "return";
        } else if (action.kind == ActionKind::CallContext) {
            kind = "callContext";
        } else if (action.kind == ActionKind::CreateTask) {
            kind = "createTask";
        } else if (action.kind == ActionKind::ViewTransition) {
            kind = "viewTransition";
        }
        json.set("kind", JsonValue::string(kind));
        // ADR-066 item 4: a `dispatch({ type: "x" })` names the reducer state and the `type`
        // literal; it carries no value, because the action payload is not part of the limited form.
        if (action.kind == ActionKind::Dispatch) {
            json.set("target", JsonValue::string(action.target));
            json.set("action", JsonValue::string(action.action));
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            list.push(std::move(json));
            continue;
        }
        // Issue #1533: a loop jump or an early return carries nothing but its optional guard
        // (`break`/`continue` only; a `return` never has one).
        if (action.kind == ActionKind::Break || action.kind == ActionKind::Continue ||
            action.kind == ActionKind::Return) {
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            list.push(std::move(json));
            continue;
        }
        // ADR-100: a stop-propagation (and issue #1327's prevent-default) action carries nothing
        // but its optional guard.
        if (action.kind == ActionKind::StopPropagation ||
            action.kind == ActionKind::PreventDefault) {
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            list.push(std::move(json));
            continue;
        }
        // ADR-104: a timer start names its call site, the timer kind, the delay and the callback
        // handler; a clear names only the call site.
        if (action.kind == ActionKind::StartTimer || action.kind == ActionKind::ClearTimer) {
            json.set("target", JsonValue::string(action.target));
            if (action.kind == ActionKind::StartTimer) {
                json.set("timer", JsonValue::string(action.method));
                json.set("delayMs", value_to_json(action.value.get()));
                // Issue #1611: a `now` timer writes a state cell instead of running a handler.
                if (action.method == "now") {
                    json.set("state", JsonValue::string(action.result));
                } else {
                    json.set("callback", JsonValue::string(action.callback));
                }
                if (action.keep_alive) {
                    json.set("keepAlive", JsonValue::boolean(true));
                }
                if (action.latest_callback) {
                    json.set("latest", JsonValue::boolean(true));
                }
            }
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            list.push(std::move(json));
            continue;
        }
        // Issue #1612: a context-handler call names its environment target and pure arguments.
        if (action.kind == ActionKind::CallContext) {
            json.set("target", JsonValue::string(action.target));
            JsonValue args = JsonValue::array();
            for (const ExprPtr& arg : action.args) {
                args.push(expr_to_json(arg.get()));
            }
            json.set("args", std::move(args));
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            list.push(std::move(json));
            continue;
        }
        // ADR-151: a view transition names its effect options (only the ones written) and the
        // update actions the host runs inside the transition.
        if (action.kind == ActionKind::ViewTransition) {
            if (!action.method.empty()) {
                json.set("effect", JsonValue::string(action.method));
            }
            if (!action.target.empty()) {
                json.set("origin", JsonValue::string(action.target));
            }
            if (action.duration_ms) {
                json.set("durationMs", JsonValue::number(*action.duration_ms));
            }
            if (!action.easing.empty()) {
                json.set("easing", JsonValue::string(action.easing));
            }
            if (!action.callee.empty()) {
                json.set("reducedMotion", JsonValue::string(action.callee));
            }
            json.set("update", actions_to_json(action.then_actions));
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            list.push(std::move(json));
            continue;
        }
        // ADR-104 decision 2: a try names its three bodies and the catch variable.
        if (action.kind == ActionKind::Try) {
            json.set("try", actions_to_json(action.then_actions));
            if (action.has_catch) {
                json.set("catch", actions_to_json(action.catch_actions));
                if (!action.result.empty()) {
                    json.set("catchVar", JsonValue::string(action.result));
                }
            }
            if (!action.finally_actions.empty()) {
                json.set("finally", actions_to_json(action.finally_actions));
            }
            list.push(std::move(json));
            continue;
        }
        // ADR-124 slice 6: a join names its method, its children (awaited calls) and the winner
        // of a race.
        if (action.kind == ActionKind::Join) {
            json.set("join", JsonValue::string(action.method));
            json.set("children", actions_to_json(action.then_actions));
            if (!action.result.empty()) {
                json.set("result", JsonValue::string(action.result));
                json.set("resultType", JsonValue::string(action.result_type));
            }
            if (action.idempotent) {
                json.set("idempotent", JsonValue::boolean(true));
            }
            list.push(std::move(json));
            continue;
        }
        // Issue #1524: a task local names the async service call that creates it.
        if (action.kind == ActionKind::CreateTask) {
            json.set("target", JsonValue::string(action.target));
            json.set("callee", JsonValue::string(action.callee));
            JsonValue args = JsonValue::array();
            for (const ExprPtr& arg : action.args) {
                args.push(value_to_json(arg.get()));
            }
            json.set("args", std::move(args));
            json.set("result", JsonValue::string(action.result));
            json.set("resultType", JsonValue::string(action.result_type));
            list.push(std::move(json));
            continue;
        }
        // ADR-104 decision 2: an await names what it waits on and the delay.
        if (action.kind == ActionKind::Await) {
            json.set("await", JsonValue::string(action.method));
            if (action.method == "task") {
                json.set("target", JsonValue::string(action.target));
                if (!action.result.empty()) {
                    json.set("result", JsonValue::string(action.result));
                    json.set("resultType", JsonValue::string(action.result_type));
                }
                if (action.idempotent) {
                    json.set("idempotent", JsonValue::boolean(true));
                }
            } else if (action.method == "fetch") {
                // ADR-075: the request (URL parts then header values in `args`) and the body read.
                json.set("target", JsonValue::string(action.target));
                json.set("callee", JsonValue::string(action.callee));
                JsonValue args = JsonValue::array();
                for (const ExprPtr& arg : action.args) {
                    args.push(value_to_json(arg.get()));
                }
                json.set("args", std::move(args));
                if (!action.headers.empty()) {
                    JsonValue headers = JsonValue::array();
                    for (const std::string& header : action.headers) {
                        headers.push(JsonValue::string(header));
                    }
                    json.set("headers", std::move(headers));
                }
                if (action.value) {
                    json.set("body", value_to_json(action.value.get()));
                }
                json.set("read", JsonValue::string(action.item));
                if (!action.result.empty()) {
                    json.set("result", JsonValue::string(action.result));
                }
                json.set("resultType", JsonValue::string(action.result_type));
                if (action.idempotent) {
                    json.set("idempotent", JsonValue::boolean(true));
                }
            } else if (action.method == "call") {
                // The typed service call of issue #1524: the requirement, the manifest method, its
                // arguments, and the local (with its type) the awaited value is bound to.
                json.set("target", JsonValue::string(action.target));
                json.set("callee", JsonValue::string(action.callee));
                JsonValue args = JsonValue::array();
                for (const ExprPtr& arg : action.args) {
                    args.push(value_to_json(arg.get()));
                }
                json.set("args", std::move(args));
                if (!action.result.empty()) {
                    json.set("result", JsonValue::string(action.result));
                    json.set("resultType", JsonValue::string(action.result_type));
                }
                if (action.idempotent) {
                    json.set("idempotent", JsonValue::boolean(true));
                }
            } else {
                json.set("delayMs", value_to_json(action.value.get()));
            }
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            list.push(std::move(json));
            continue;
        }
        // ADR-050 section 3.1 item 4: a service call names the requirement, the manifest method and
        // its arguments in call order. `args` is always written, so a no-argument call is explicit.
        if (action.kind == ActionKind::ScrollTo || action.kind == ActionKind::ScrollBy) {
            json.set("target", JsonValue::string(action.target));
            JsonValue args = JsonValue::array();
            for (const ExprPtr& arg : action.args) {
                args.push(value_to_json(arg.get()));
            }
            json.set("args", std::move(args));
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            list.push(std::move(json));
            continue;
        }
        if (action.kind == ActionKind::CallService || action.kind == ActionKind::Mutate ||
            action.kind == ActionKind::FieldArray) {
            json.set("target", JsonValue::string(action.target));
            if (action.kind != ActionKind::Mutate) {
                json.set("method", JsonValue::string(action.method));
            }
            JsonValue args = JsonValue::array();
            for (const ExprPtr& arg : action.args) {
                args.push(value_to_json(arg.get()));
            }
            json.set("args", std::move(args));
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            list.push(std::move(json));
            continue;
        }
        // ADR-066 item 2: an `If` action has no target and no value; its `guard` is the condition
        // and its two lists are the branches. `then` is always written, `else` only when present,
        // so a bare `if` stays as small as it can be.
        if (action.kind == ActionKind::If) {
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            json.set("then", actions_to_json(action.then_actions));
            if (!action.else_actions.empty()) {
                json.set("else", actions_to_json(action.else_actions));
            }
            list.push(std::move(json));
            continue;
        }
        // ADR-111 item 1: a `forEach` has no target; `item` names the loop local, `list` is the
        // source and `then` the body.
        if (action.kind == ActionKind::ForEach) {
            if (action.guard) {
                json.set("guard", expr_to_json(action.guard.get()));
            }
            json.set("item", JsonValue::string(action.item));
            json.set("list", expr_to_json(action.value.get()));
            json.set("then", actions_to_json(action.then_actions));
            list.push(std::move(json));
            continue;
        }
        json.set("target", JsonValue::string(action.target));
        if (action.guard) {
            json.set("guard", expr_to_json(action.guard.get()));
        }
        if (action.value) {
            json.set("value", expr_to_json(action.value.get()));
        }
        // ADR-162: a callback prop of two or more parameters carries `args`, as `callContext` does.
        if (action.kind == ActionKind::CallProp && !action.args.empty()) {
            JsonValue args = JsonValue::array();
            for (const ExprPtr& arg : action.args) {
                args.push(expr_to_json(arg.get()));
            }
            json.set("args", std::move(args));
        }
        if (action.kind == ActionKind::AnimSet && !action.animate) {
            json.set("animate", JsonValue::boolean(false));
        }
        if (action.kind == ActionKind::AnimSet && action.duration_ms.has_value()) {
            json.set("durationMs", JsonValue::number(*action.duration_ms));
        }
        if (action.kind == ActionKind::AnimSet && !action.easing.empty()) {
            json.set("easing", JsonValue::string(action.easing));
        }
        if (action.kind == ActionKind::AnimSet && action.spring.has_value()) {
            JsonValue spring = JsonValue::object();
            spring.set("stiffness", JsonValue::number(action.spring->stiffness));
            spring.set("damping", JsonValue::number(action.spring->damping));
            spring.set("mass", JsonValue::number(action.spring->mass));
            json.set("spring", std::move(spring));
        }
        if (action.kind == ActionKind::AnimSet && !action.on_complete.empty()) {
            json.set("onComplete", JsonValue::string(action.on_complete));
        }
        // ADR-067 item 4: written only when set, so every action without a transition mark keeps
        // the bytes it wrote before.
        if (action.transition) {
            json.set("transition", JsonValue::boolean(true));
        }
        // The functional updater `setN(v => v + 1)`: the parameter its value reads.
        if (action.kind == ActionKind::Set && !action.item.empty()) {
            json.set("updater", JsonValue::string(action.item));
        }
        list.push(std::move(json));
    }
    return list;
}

} // namespace tessera::compiler::ir
