// SPDX-License-Identifier: MIT

// Expressions, actions, source spans and nodes to JSON.

#include "ir_json_internal.hpp"
#include "tessera/compiler/ir/ir_json.hpp"

#include <utility>

namespace tessera::compiler::ir {
namespace {

JsonValue literal_to_json(const LiteralValue& literal) {
    if (const auto* flag = std::get_if<bool>(&literal)) {
        return JsonValue::boolean(*flag);
    }
    if (const auto* integer = std::get_if<std::int64_t>(&literal)) {
        return JsonValue::integer(*integer);
    }
    if (const auto* number = std::get_if<double>(&literal)) {
        return JsonValue::number(*number);
    }
    if (const auto* text = std::get_if<std::string>(&literal)) {
        return JsonValue::string(*text);
    }
    return JsonValue{};
}

const Expr* operand(const Expr& expr, std::size_t index) {
    return index < expr.operands.size() ? expr.operands[index].get() : nullptr;
}

} // namespace

JsonValue expr_to_json(const Expr* expr) {
    if (expr == nullptr) {
        return JsonValue{};
    }
    JsonValue json = JsonValue::object();
    switch (expr->kind) {
    case ExprKind::Literal:
        json.set("kind", JsonValue::string("literal"));
        json.set("value", literal_to_json(expr->literal));
        break;
    case ExprKind::Ref:
        json.set("kind", JsonValue::string("ref"));
        json.set("id", JsonValue::string(expr->id));
        break;
    case ExprKind::Binary:
        json.set("kind", JsonValue::string("binary"));
        json.set("op", JsonValue::string(expr->op));
        json.set("left", expr_to_json(operand(*expr, 0)));
        json.set("right", expr_to_json(operand(*expr, 1)));
        break;
    case ExprKind::Unary:
        json.set("kind", JsonValue::string("unary"));
        json.set("op", JsonValue::string(expr->op));
        json.set("value", expr_to_json(operand(*expr, 0)));
        break;
    case ExprKind::Conditional:
        json.set("kind", JsonValue::string("conditional"));
        json.set("test", expr_to_json(operand(*expr, 0)));
        json.set("then", expr_to_json(operand(*expr, 1)));
        json.set("else", expr_to_json(operand(*expr, 2)));
        break;
    case ExprKind::Template: {
        json.set("kind", JsonValue::string("template"));
        JsonValue parts = JsonValue::array();
        for (const auto& part : expr->parts) {
            parts.push(part.expr ? expr_to_json(part.expr.get()) : JsonValue::string(part.text));
        }
        json.set("parts", std::move(parts));
        break;
    }
    case ExprKind::Call: {
        json.set("kind", JsonValue::string("call"));
        json.set("callee", JsonValue::string(expr->id));
        JsonValue args = JsonValue::array();
        for (const auto& arg : expr->operands) {
            args.push(expr_to_json(arg.get()));
        }
        json.set("args", std::move(args));
        break;
    }
    case ExprKind::Array: {
        json.set("kind", JsonValue::string("array"));
        JsonValue items = JsonValue::array();
        for (const auto& item : expr->operands) {
            items.push(expr_to_json(item.get()));
        }
        json.set("items", std::move(items));
        break;
    }
    case ExprKind::Record: {
        // Section 4.3: `fields` lists the written members in member order; an omitted optional
        // member is simply absent.
        json.set("kind", JsonValue::string("record"));
        json.set("type", JsonValue::string(expr->type));
        JsonValue fields = JsonValue::array();
        for (const auto& field : expr->fields) {
            JsonValue item = JsonValue::object();
            item.set("name", JsonValue::string(field.name));
            item.set("value", expr_to_json(field.value.get()));
            fields.push(std::move(item));
        }
        json.set("fields", std::move(fields));
        break;
    }
    case ExprKind::OptionalField:
        // ADR-066 item 1: `a?.b`. `field` is the member name, `value` the optional base.
        json.set("kind", JsonValue::string("optionalField"));
        json.set("field", JsonValue::string(expr->id));
        json.set("value", expr_to_json(operand(*expr, 0)));
        break;
    case ExprKind::Coalesce:
        // ADR-066 item 1: `a ?? b`. `value` is the optional, `fallback` the alternative.
        json.set("kind", JsonValue::string("coalesce"));
        json.set("value", expr_to_json(operand(*expr, 0)));
        json.set("fallback", expr_to_json(operand(*expr, 1)));
        break;
    case ExprKind::ListFilter:
        // ADR-066 item 3: `list.filter(item => <bool>)`. `item` is the name the predicate binds.
        json.set("kind", JsonValue::string("listFilter"));
        json.set("item", JsonValue::string(expr->id));
        json.set("list", expr_to_json(operand(*expr, 0)));
        json.set("predicate", expr_to_json(operand(*expr, 1)));
        break;
    case ExprKind::ListSlice: {
        // ADR-066 item 3: `list.slice(start, end)`. `bounds` is in source order, so one bound is
        // `slice(start)` and two are `slice(start, end)`.
        json.set("kind", JsonValue::string("listSlice"));
        json.set("list", expr_to_json(operand(*expr, 0)));
        JsonValue bounds = JsonValue::array();
        for (std::size_t i = 1; i < expr->operands.size(); ++i) {
            bounds.push(expr_to_json(operand(*expr, i)));
        }
        json.set("bounds", std::move(bounds));
        break;
    }
    case ExprKind::Message: {
        // Issue #1046: `id` is the catalog message id, `args` the named placeholder values in
        // written order.
        json.set("kind", JsonValue::string("message"));
        json.set("id", JsonValue::string(expr->id));
        JsonValue args = JsonValue::array();
        for (const auto& field : expr->fields) {
            JsonValue item = JsonValue::object();
            item.set("name", JsonValue::string(field.name));
            item.set("value", expr_to_json(field.value.get()));
            args.push(std::move(item));
        }
        json.set("args", std::move(args));
        break;
    }
    case ExprKind::RecordUpdate: {
        // ADR-066 item 3: `{ ...record, field: value }`. `base` is the record's ref id and `fields`
        // the written members, in member order.
        json.set("kind", JsonValue::string("recordUpdate"));
        json.set("type", JsonValue::string(expr->type));
        json.set("base", JsonValue::string(expr->id));
        JsonValue fields = JsonValue::array();
        for (const auto& field : expr->fields) {
            JsonValue item = JsonValue::object();
            item.set("name", JsonValue::string(field.name));
            item.set("value", expr_to_json(field.value.get()));
            fields.push(std::move(item));
        }
        json.set("fields", std::move(fields));
        break;
    }
    }
    return json;
}

JsonValue value_to_json(const Expr* expr) {
    if (expr != nullptr && expr->kind == ExprKind::Literal) {
        return literal_to_json(expr->literal);
    }
    return expr_to_json(expr);
}

JsonValue to_json(const SourceSpan& span) {
    JsonValue json = JsonValue::object();
    json.set("file", JsonValue::string(span.file));
    json.set("offset", JsonValue::integer(span.offset));
    json.set("length", JsonValue::integer(span.length));
    json.set("line", JsonValue::integer(span.line));
    json.set("column", JsonValue::integer(span.column));
    json.set("endLine", JsonValue::integer(span.end_line));
    json.set("endColumn", JsonValue::integer(span.end_column));
    return json;
}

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
        } else if (action.kind == ActionKind::CallProp) {
            kind = "callProp";
        } else if (action.kind == ActionKind::If) {
            kind = "if";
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
        // ADR-100: a stop-propagation action carries nothing but its optional guard.
        if (action.kind == ActionKind::StopPropagation) {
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
                json.set("callback", JsonValue::string(action.callback));
            }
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
        // ADR-104 decision 2: an await names what it waits on and the delay.
        if (action.kind == ActionKind::Await) {
            json.set("await", JsonValue::string(action.method));
            if (action.method == "call") {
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
        if (action.kind == ActionKind::CallService || action.kind == ActionKind::Mutate) {
            json.set("target", JsonValue::string(action.target));
            if (action.kind == ActionKind::CallService) {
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
        json.set("target", JsonValue::string(action.target));
        if (action.guard) {
            json.set("guard", expr_to_json(action.guard.get()));
        }
        if (action.value) {
            json.set("value", expr_to_json(action.value.get()));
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
        list.push(std::move(json));
    }
    return list;
}

JsonValue params_to_json(const std::vector<Param>& params) {
    JsonValue list = JsonValue::array();
    for (const auto& param : params) {
        JsonValue json = JsonValue::object();
        json.set("name", JsonValue::string(param.name));
        json.set("type", JsonValue::string(param.type));
        list.push(std::move(json));
    }
    return list;
}

JsonValue to_json(const Node& node) {
    JsonValue json = JsonValue::object();
    json.set("kind", JsonValue::string(std::string(node_kind_name(node.kind))));
    json.set("id", JsonValue::string(node.id));
    json.set("uiId", JsonValue::string(node.ui_id));
    json.set("source", to_json(node.source));
    if (!node.automation_id.empty()) {
        json.set("automationId", JsonValue::string(node.automation_id));
    }
    if (!node.element.empty()) {
        json.set("element", JsonValue::string(node.element));
    }
    if (!node.component.empty()) {
        json.set("component", JsonValue::string(node.component));
    }
    if (!node.mount.empty()) {
        json.set("mount", JsonValue::string(node.mount));
    }
    if (node.key) {
        json.set("key", value_to_json(node.key.get()));
    }
    const auto write_map = [&](const char* name, const std::map<std::string, ExprPtr>& map) {
        if (map.empty()) {
            return;
        }
        JsonValue object = JsonValue::object();
        for (const auto& [key, value] : map) {
            object.set(key, value_to_json(value.get()));
        }
        json.set(name, std::move(object));
    };
    write_map("props", node.props);
    write_map("style", node.style);
    if (!node.events.empty()) {
        JsonValue events = JsonValue::object();
        for (const auto& [name, target] : node.events) {
            events.set(name, JsonValue::string(target));
        }
        json.set("events", std::move(events));
    }
    if (node.text) {
        json.set("text", expr_to_json(node.text.get()));
    }
    if (!node.provider.empty()) {
        // ADR-066 item 5 (issue #802): a `<Ctx.Provider>` node names the context and carries the
        // provider's value expression.
        json.set("provider", JsonValue::string(node.provider));
        if (node.provider_value) {
            json.set("providerValue", expr_to_json(node.provider_value.get()));
        }
    }
    if (!node.children.empty()) {
        JsonValue children = JsonValue::array();
        for (const auto& child : node.children) {
            children.push(to_json(child));
        }
        json.set("children", std::move(children));
    }
    if (node.condition) {
        json.set("condition", expr_to_json(node.condition.get()));
    }
    if (node.loop) {
        JsonValue loop = JsonValue::object();
        loop.set("kind", JsonValue::string("loop"));
        loop.set("item", JsonValue::string(node.loop->item));
        if (!node.loop->index.empty()) {
            loop.set("index", JsonValue::string(node.loop->index));
        }
        if (!node.loop->windowing.empty()) {
            loop.set("windowing", JsonValue::string(node.loop->windowing));
        }
        loop.set("source", expr_to_json(node.loop->source.get()));
        json.set("loop", std::move(loop));
    }
    if (node.fallback) {
        json.set("fallback", to_json(*node.fallback));
    }
    if (node.item_template) {
        json.set("itemTemplate", to_json(*node.item_template));
    }
    if (!node.image_sources.empty()) {
        // ADR-092 (#1299): a structured responsive source list, omitted when empty so a module
        // without `<picture>` writes the bytes it wrote before. Each group is one priority step;
        // its candidates are the files that compete by density within it.
        JsonValue groups = JsonValue::array();
        for (const ImageSourceGroup& group : node.image_sources) {
            JsonValue entry = JsonValue::object();
            if (!group.media.empty()) {
                entry.set("media", JsonValue::string(group.media));
            }
            if (!group.sizes.empty()) {
                entry.set("sizes", JsonValue::string(group.sizes));
            }
            if (!group.type.empty()) {
                entry.set("type", JsonValue::string(group.type));
            }
            JsonValue candidates = JsonValue::array();
            for (const ImageSourceFile& file : group.candidates) {
                JsonValue candidate = JsonValue::object();
                candidate.set("src", JsonValue::string(file.src));
                if (file.x > 0.0f) {
                    candidate.set("x", JsonValue::number(file.x));
                }
                if (file.w != 0) {
                    candidate.set("w", JsonValue::integer(file.w));
                }
                candidates.push(std::move(candidate));
            }
            entry.set("candidates", std::move(candidates));
            groups.push(std::move(entry));
        }
        json.set("sources", std::move(groups));
    }
    return json;
}

} // namespace tessera::compiler::ir
