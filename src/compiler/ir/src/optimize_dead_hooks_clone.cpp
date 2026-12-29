// SPDX-License-Identifier: MIT

#include "optimize_dead_hooks_clone.hpp"

#include <memory>
#include <utility>
#include <vector>

namespace tessera::compiler::ir::optimize::internal {
namespace {

ExprPtr clone_expr(const Expr& in);
Node clone_node(const Node& in);

ExprPtr clone_expr_ptr(const ExprPtr& in) {
    return in ? clone_expr(*in) : nullptr;
}

Expr clone_expr_value(const Expr& in) {
    return std::move(*clone_expr(in));
}

Action clone_action(const Action& in) {
    Action out;
    out.kind = in.kind;
    out.target = in.target;
    out.value = clone_expr_ptr(in.value);
    out.animate = in.animate;
    out.action = in.action;
    out.duration_ms = in.duration_ms;
    out.easing = in.easing;
    out.spring = in.spring;
    out.on_complete = in.on_complete;
    out.guard = clone_expr_ptr(in.guard);
    out.transition = in.transition;
    for (const Action& nested : in.then_actions) {
        out.then_actions.push_back(clone_action(nested));
    }
    for (const Action& nested : in.else_actions) {
        out.else_actions.push_back(clone_action(nested));
    }
    out.method = in.method;
    for (const ExprPtr& arg : in.args) {
        out.args.push_back(clone_expr_ptr(arg));
    }
    out.callback = in.callback;
    out.callee = in.callee;
    out.result = in.result;
    out.result_type = in.result_type;
    for (const Action& nested : in.catch_actions) {
        out.catch_actions.push_back(clone_action(nested));
    }
    for (const Action& nested : in.finally_actions) {
        out.finally_actions.push_back(clone_action(nested));
    }
    out.has_catch = in.has_catch;
    out.idempotent = in.idempotent;
    out.item = in.item;
    out.keep_alive = in.keep_alive;
    out.latest_callback = in.latest_callback;
    return out;
}

ExprPtr clone_expr(const Expr& in) {
    auto out = std::make_unique<Expr>();
    out->kind = in.kind;
    out->literal = in.literal;
    out->id = in.id;
    out->id2 = in.id2;
    out->op = in.op;
    out->params = in.params;
    for (const ExprPtr& operand : in.operands) {
        out->operands.push_back(clone_expr_ptr(operand));
    }
    for (const TemplatePart& part : in.parts) {
        out->parts.push_back(TemplatePart{part.text, clone_expr_ptr(part.expr)});
    }
    out->type = in.type;
    out->present = in.present;
    for (const RecordField& field : in.fields) {
        out->fields.push_back(RecordField{field.name, clone_expr_ptr(field.value)});
    }
    if (in.element) {
        out->element = std::make_shared<Node>(clone_node(*in.element));
    }
    return out;
}

Node clone_node(const Node& in) {
    Node out;
    out.kind = in.kind;
    out.id = in.id;
    out.ui_id = in.ui_id;
    out.automation_id = in.automation_id;
    out.source = in.source;
    out.element = in.element;
    out.component = in.component;
    out.component_expr = clone_expr_ptr(in.component_expr);
    out.dynamic_expr = clone_expr_ptr(in.dynamic_expr);
    for (const ExprPtr& spread : in.spread_props) {
        out.spread_props.push_back(clone_expr_ptr(spread));
    }
    out.mount = in.mount;
    out.lazy = in.lazy;
    out.key = clone_expr_ptr(in.key);
    for (const auto& [name, value] : in.props) {
        out.props.emplace(name, clone_expr_ptr(value));
    }
    for (const auto& [name, value] : in.style) {
        out.style.emplace(name, clone_expr_ptr(value));
    }
    out.events = in.events;
    out.text = clone_expr_ptr(in.text);
    out.provider = in.provider;
    out.provider_value = clone_expr_ptr(in.provider_value);
    out.name = in.name;
    out.slot = in.slot;
    out.slot_index = clone_expr_ptr(in.slot_index);
    for (const Node& child : in.children) {
        out.children.push_back(clone_node(child));
    }
    out.condition = clone_expr_ptr(in.condition);
    if (in.loop) {
        Loop loop;
        loop.item = in.loop->item;
        loop.index = in.loop->index;
        loop.source = clone_expr_ptr(in.loop->source);
        loop.windowing = in.loop->windowing;
        out.loop = std::move(loop);
    }
    out.presence = in.presence;
    if (in.fallback) {
        out.fallback = std::make_unique<Node>(clone_node(*in.fallback));
    }
    if (in.item_template) {
        out.item_template = std::make_unique<Node>(clone_node(*in.item_template));
    }
    out.image_sources = in.image_sources;
    out.media_sources = in.media_sources;
    return out;
}

std::vector<Action> clone_actions(const std::vector<Action>& in) {
    std::vector<Action> out;
    out.reserve(in.size());
    for (const Action& action : in) {
        out.push_back(clone_action(action));
    }
    return out;
}

Component clone_component(const Component& in) {
    Component out;
    out.id = in.id;
    out.component_id = in.component_id;
    out.name = in.name;
    out.source = in.source;
    for (const Prop& prop : in.props) {
        out.props.push_back(
            Prop{prop.name, prop.type, clone_expr_ptr(prop.default_value), prop.optional});
    }
    for (const State& state : in.state) {
        State copy;
        copy.id = state.id;
        copy.name = state.name;
        copy.type = state.type;
        copy.initial = clone_expr_ptr(state.initial);
        copy.dispatch = state.dispatch;
        copy.persist_key = state.persist_key;
        copy.persist_json = state.persist_json;
        out.state.push_back(std::move(copy));
    }
    for (const Handler& handler : in.handlers) {
        Handler copy;
        copy.id = handler.id;
        copy.params = handler.params;
        copy.actions = clone_actions(handler.actions);
        copy.source = handler.source;
        copy.captures = handler.captures;
        copy.async = handler.async;
        out.handlers.push_back(std::move(copy));
    }
    out.effects = in.effects;
    out.refs = in.refs;
    for (const AnimatedValue& value : in.animated_values) {
        AnimatedValue copy;
        copy.id = value.id;
        copy.name = value.name;
        copy.type = value.type;
        copy.initial = clone_expr_ptr(value.initial);
        out.animated_values.push_back(std::move(copy));
    }
    for (const Environment& env : in.environment) {
        Environment copy;
        copy.id = env.id;
        copy.name = env.name;
        copy.provider = env.provider;
        copy.type = env.type;
        copy.writable = env.writable;
        copy.argument = clone_expr_value(env.argument);
        copy.source = env.source;
        out.environment.push_back(std::move(copy));
    }
    for (const Behavior& behavior : in.behaviors) {
        Behavior copy;
        copy.id = behavior.id;
        copy.hook = behavior.hook;
        copy.behavior = behavior.behavior;
        copy.targets = behavior.targets;
        for (const BehaviorArg& arg : behavior.args) {
            copy.args.push_back(BehaviorArg{arg.name, clone_expr_value(arg.expr), arg.handler});
        }
        copy.outputs = behavior.outputs;
        copy.exclusive = behavior.exclusive;
        copy.source = behavior.source;
        out.behaviors.push_back(std::move(copy));
    }
    out.services = in.services;
    for (const Resource& resource : in.resources) {
        Resource copy;
        copy.id = resource.id;
        copy.service = resource.service;
        copy.method = resource.method;
        copy.suspend = resource.suspend;
        copy.type = resource.type;
        copy.key = clone_expr_value(resource.key);
        copy.source = resource.source;
        out.resources.push_back(std::move(copy));
    }
    out.observables = in.observables;
    out.mutations = in.mutations;
    out.root = clone_node(in.root);
    return out;
}

Binding clone_binding(const Binding& in) {
    Binding out;
    out.id = in.id;
    out.component = in.component;
    out.kind = in.kind;
    out.source = in.source;
    out.region = in.region;
    out.params = in.params;
    out.return_type = in.return_type;
    if (in.preview) {
        Preview preview;
        preview.actions = clone_actions(in.preview->actions);
        preview.return_value = clone_expr_ptr(in.preview->return_value);
        out.preview = std::move(preview);
    }
    return out;
}

} // namespace

std::vector<Component> clone_components(const std::vector<Component>& components) {
    std::vector<Component> out;
    out.reserve(components.size());
    for (const Component& component : components) {
        out.push_back(clone_component(component));
    }
    return out;
}

std::vector<Binding> clone_bindings(const std::vector<Binding>& bindings) {
    std::vector<Binding> out;
    out.reserve(bindings.size());
    for (const Binding& binding : bindings) {
        out.push_back(clone_binding(binding));
    }
    return out;
}

} // namespace tessera::compiler::ir::optimize::internal
