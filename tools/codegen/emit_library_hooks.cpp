// SPDX-License-Identifier: MIT

// The hook-bearing half of the build-time library component IR writer (issue #1800): state cells,
// handlers and their actions, effects, refs, animated values, environment values, behaviors,
// services, resources, observables and mutations. The output rebuilds the same `ir::Component` the
// ordinary lowering produces, so an interpreted element of a registered component gets the compiled
// declaration instead of the package source (ADR-140 section 4).
//
// Every field the IR can carry has a generated form here; a construct this writer cannot spell is a
// failure with a named reason, never a silently dropped field (a partial declaration would be a
// component that behaves differently from its TSX).

#include "emit_library_actions.hpp"
#include "emit_library_components_internal.hpp"
#include "emit_library_hooks.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace ir = tessera::compiler::ir;

void span_lines(std::string& out, std::string_view target, const ir::SourceSpan& span) {
    const std::string prefix = "            " + std::string(target) + ".";
    out += prefix + "file = " + quoted(span.file) + ";\n";
    out += prefix + "offset = " + std::to_string(span.offset) + ";\n";
    out += prefix + "length = " + std::to_string(span.length) + ";\n";
    out += prefix + "line = " + std::to_string(span.line) + ";\n";
    out += prefix + "column = " + std::to_string(span.column) + ";\n";
    out += prefix + "end_line = " + std::to_string(span.end_line) + ";\n";
    out += prefix + "end_column = " + std::to_string(span.end_column) + ";\n";
}

void emit_strings(std::string& out, std::string_view member,
                  const std::vector<std::string>& values) {
    for (const std::string& value : values) {
        out += "            " + std::string(member) + ".push_back(" + quoted(value) + ");\n";
    }
}

} // namespace

bool emit_component_hooks(std::string& out, const ir::Component& component, std::string& error) {
    for (const ir::State& state : component.state) {
        out += "        {\n";
        out += "            ir::State state;\n";
        out += "            state.id = " + quoted(state.id) + ";\n";
        out += "            state.name = " + quoted(state.name) + ";\n";
        out += "            state.type = " + quoted(state.type) + ";\n";
        if (state.initial) {
            std::string initial;
            if (!expr_source(*state.initial, initial, error)) {
                error = "state `" + state.id + "` initial: " + error;
                return false;
            }
            out += "            state.initial = " + initial + ";\n";
        }
        for (const ir::DispatchCase& item : state.dispatch) {
            out += "            state.dispatch.push_back(ir::DispatchCase{" + quoted(item.action) +
                   ", " + quoted(item.handler) + "});\n";
        }
        if (!state.persist_key.empty()) {
            out += "            state.persist_key = " + quoted(state.persist_key) + ";\n";
        }
        if (state.persist_json) {
            out += "            state.persist_json = true;\n";
        }
        out += "            component.state.push_back(std::move(state));\n";
        out += "        }\n";
    }
    for (const ir::Handler& handler : component.handlers) {
        out += "        {\n";
        out += "            ir::Handler handler;\n";
        out += "            handler.id = " + quoted(handler.id) + ";\n";
        for (const ir::Param& param : handler.params) {
            out += "            handler.params.push_back(ir::Param{" + quoted(param.name) + ", " +
                   quoted(param.type) + "});\n";
        }
        if (!handler.actions.empty()) {
            std::string actions;
            if (!emit_action_list(actions, handler.actions, error)) {
                error = "handler `" + handler.id + "`: " + error;
                return false;
            }
            out += "            handler.actions = " + actions + ";\n";
        }
        span_lines(out, "handler.source", handler.source);
        emit_strings(out, "handler.captures", handler.captures);
        if (handler.async) {
            out += "            handler.async = true;\n";
        }
        out += "            component.handlers.push_back(std::move(handler));\n";
        out += "        }\n";
    }
    for (const ir::Effect& effect : component.effects) {
        out += "        {\n";
        out += "            ir::Effect effect;\n";
        out += "            effect.id = " + quoted(effect.id) + ";\n";
        emit_strings(out, "effect.deps", effect.deps);
        out += "            effect.handler = " + quoted(effect.handler) + ";\n";
        if (!effect.cleanup.empty()) {
            out += "            effect.cleanup = " + quoted(effect.cleanup) + ";\n";
        }
        span_lines(out, "effect.source", effect.source);
        if (effect.async) {
            out += "            effect.async = true;\n";
        }
        out += "            component.effects.push_back(std::move(effect));\n";
        out += "        }\n";
    }
    for (const ir::Ref& ref : component.refs) {
        out += "        {\n";
        out += "            ir::Ref ref;\n";
        out += "            ref.id = " + quoted(ref.id) + ";\n";
        out += "            ref.name = " + quoted(ref.name) + ";\n";
        out += "            ref.target = " + quoted(ref.target) + ";\n";
        emit_strings(out, "ref.aliases", ref.aliases);
        out += "            component.refs.push_back(std::move(ref));\n";
        out += "        }\n";
    }
    for (const ir::AnimatedValue& value : component.animated_values) {
        out += "        {\n";
        out += "            ir::AnimatedValue value;\n";
        out += "            value.id = " + quoted(value.id) + ";\n";
        out += "            value.name = " + quoted(value.name) + ";\n";
        out += "            value.type = " + quoted(value.type) + ";\n";
        if (value.initial) {
            std::string initial;
            if (!expr_source(*value.initial, initial, error)) {
                error = "animated value `" + value.id + "` initial: " + error;
                return false;
            }
            out += "            value.initial = " + initial + ";\n";
        }
        out += "            component.animated_values.push_back(std::move(value));\n";
        out += "        }\n";
    }
    for (const ir::Environment& env : component.environment) {
        out += "        {\n";
        out += "            ir::Environment env;\n";
        out += "            env.id = " + quoted(env.id) + ";\n";
        out += "            env.name = " + quoted(env.name) + ";\n";
        out += "            env.provider = " + quoted(env.provider) + ";\n";
        out += "            env.type = " + quoted(env.type) + ";\n";
        if (env.writable) {
            out += "            env.writable = true;\n";
        }
        span_lines(out, "env.source", env.source);
        out += "            component.environment.push_back(std::move(env));\n";
        out += "        }\n";
    }
    for (const ir::Behavior& behavior : component.behaviors) {
        out += "        {\n";
        out += "            ir::Behavior behavior;\n";
        out += "            behavior.id = " + quoted(behavior.id) + ";\n";
        out += "            behavior.hook = " + quoted(behavior.hook) + ";\n";
        out += "            behavior.behavior = " + quoted(behavior.behavior) + ";\n";
        emit_strings(out, "behavior.targets", behavior.targets);
        for (const ir::BehaviorArg& arg : behavior.args) {
            out += "            {\n";
            out += "                ir::BehaviorArg arg;\n";
            out += "                arg.name = " + quoted(arg.name) + ";\n";
            if (!arg.handler.empty()) {
                out += "                arg.handler = " + quoted(arg.handler) + ";\n";
            } else {
                std::string value;
                if (!expr_source(arg.expr, value, error)) {
                    error = "behavior `" + behavior.id + "` argument `" + arg.name + "`: " + error;
                    return false;
                }
                out += "                arg.expr = std::move(*" + value + ");\n";
            }
            out += "                behavior.args.push_back(std::move(arg));\n";
            out += "            }\n";
        }
        for (const ir::BehaviorOutput& output : behavior.outputs) {
            out += "            behavior.outputs.push_back(ir::BehaviorOutput{" +
                   quoted(output.name) + ", " + quoted(output.type) + "});\n";
        }
        if (behavior.exclusive) {
            out += "            behavior.exclusive = true;\n";
        }
        span_lines(out, "behavior.source", behavior.source);
        out += "            component.behaviors.push_back(std::move(behavior));\n";
        out += "        }\n";
    }
    for (const ir::Service& service : component.services) {
        out += "        {\n";
        out += "            ir::Service service;\n";
        out += "            service.id = " + quoted(service.id) + ";\n";
        out += "            service.name = " + quoted(service.name) + ";\n";
        out += "            service.type = " + quoted(service.type) + ";\n";
        out += "            service.header = " + quoted(service.header) + ";\n";
        span_lines(out, "service.source", service.source);
        if (!service.registry_id.empty()) {
            out += "            service.registry_id = " + quoted(service.registry_id) + ";\n";
        }
        out += "            component.services.push_back(std::move(service));\n";
        out += "        }\n";
    }
    for (const ir::Resource& resource : component.resources) {
        out += "        {\n";
        out += "            ir::Resource resource;\n";
        out += "            resource.id = " + quoted(resource.id) + ";\n";
        out += "            resource.service = " + quoted(resource.service) + ";\n";
        out += "            resource.method = " + quoted(resource.method) + ";\n";
        if (resource.suspend) {
            out += "            resource.suspend = true;\n";
        }
        if (!resource.type.empty()) {
            out += "            resource.type = " + quoted(resource.type) + ";\n";
        }
        {
            std::string key;
            if (!expr_source(resource.key, key, error)) {
                error = "resource `" + resource.id + "` key: " + error;
                return false;
            }
            out += "            resource.key = std::move(*" + key + ");\n";
        }
        span_lines(out, "resource.source", resource.source);
        out += "            component.resources.push_back(std::move(resource));\n";
        out += "        }\n";
    }
    for (const ir::Observable& observable : component.observables) {
        out += "        {\n";
        out += "            ir::Observable observable;\n";
        out += "            observable.id = " + quoted(observable.id) + ";\n";
        out += "            observable.service = " + quoted(observable.service) + ";\n";
        out += "            observable.member = " + quoted(observable.member) + ";\n";
        out += "            observable.type = " + quoted(observable.type) + ";\n";
        if (!observable.key.empty()) {
            out += "            observable.key = " + quoted(observable.key) + ";\n";
        }
        if (observable.keyed) {
            out += "            observable.keyed = true;\n";
        }
        span_lines(out, "observable.source", observable.source);
        out += "            component.observables.push_back(std::move(observable));\n";
        out += "        }\n";
    }
    for (const ir::Mutation& mutation : component.mutations) {
        out += "        {\n";
        out += "            ir::Mutation mutation;\n";
        out += "            mutation.id = " + quoted(mutation.id) + ";\n";
        out += "            mutation.service = " + quoted(mutation.service) + ";\n";
        out += "            mutation.method = " + quoted(mutation.method) + ";\n";
        emit_strings(out, "mutation.params", mutation.params);
        out += "            mutation.pending_state = " + quoted(mutation.pending_state) + ";\n";
        out += "            mutation.failed_state = " + quoted(mutation.failed_state) + ";\n";
        out += "            mutation.error_state = " + quoted(mutation.error_state) + ";\n";
        if (!mutation.on_success.empty()) {
            out += "            mutation.on_success = " + quoted(mutation.on_success) + ";\n";
        }
        if (!mutation.on_error.empty()) {
            out += "            mutation.on_error = " + quoted(mutation.on_error) + ";\n";
        }
        emit_strings(out, "mutation.invalidates", mutation.invalidates);
        span_lines(out, "mutation.source", mutation.source);
        out += "            component.mutations.push_back(std::move(mutation));\n";
        out += "        }\n";
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
