// SPDX-License-Identifier: MIT

// Module, component and binding to JSON.

#include "ir_json_internal.hpp"
#include "tessera/compiler/ir/ir_json.hpp"

#include <utility>

namespace tessera::compiler::ir {
namespace {

JsonValue string_array(const std::vector<std::string>& values) {
    JsonValue list = JsonValue::array();
    for (const auto& value : values) {
        list.push(JsonValue::string(value));
    }
    return list;
}

void add_if_not_empty(JsonValue& json, const char* key, JsonValue list) {
    const auto* items = list.as_array();
    if (items != nullptr && !items->empty()) {
        json.set(key, std::move(list));
    }
}

JsonValue typed_entry(const std::string& id, const std::string& name, const std::string& type,
                      const Expr* initial) {
    JsonValue json = JsonValue::object();
    json.set("id", JsonValue::string(id));
    json.set("name", JsonValue::string(name));
    json.set("type", JsonValue::string(type));
    if (initial != nullptr) {
        json.set("initial", value_to_json(initial));
    }
    return json;
}

JsonValue stores_to_json(const std::vector<Store>& stores) {
    JsonValue list = JsonValue::array();
    for (const Store& store : stores) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(store.id));
        entry.set("name", JsonValue::string(store.name));
        entry.set("stateType", JsonValue::string(store.state_type));
        entry.set("initial", expr_to_json(store.initial.get()));
        JsonValue actions = JsonValue::array();
        for (const StoreAction& action : store.actions) {
            JsonValue item = JsonValue::object();
            item.set("name", JsonValue::string(action.name));
            add_if_not_empty(item, "params", params_to_json(action.params));
            JsonValue sets = JsonValue::array();
            for (const StoreSet& set : action.sets) {
                JsonValue fields = JsonValue::array();
                for (const RecordField& field : set.fields) {
                    JsonValue member = JsonValue::object();
                    member.set("name", JsonValue::string(field.name));
                    member.set("value", expr_to_json(field.value.get()));
                    fields.push(std::move(member));
                }
                JsonValue written = JsonValue::object();
                written.set("fields", std::move(fields));
                sets.push(std::move(written));
            }
            item.set("sets", std::move(sets));
            actions.push(std::move(item));
        }
        add_if_not_empty(entry, "actions", std::move(actions));
        entry.set("source", to_json(store.source));
        list.push(std::move(entry));
    }
    return list;
}

} // namespace

JsonValue to_json(const Component& component) {
    JsonValue json = JsonValue::object();
    json.set("id", JsonValue::string(component.id));
    json.set("componentId", JsonValue::string(component.component_id));
    json.set("name", JsonValue::string(component.name));
    json.set("source", to_json(component.source));
    json.set("root", to_json(component.root));

    JsonValue props = JsonValue::array();
    for (const auto& prop : component.props) {
        JsonValue entry = JsonValue::object();
        entry.set("name", JsonValue::string(prop.name));
        entry.set("type", JsonValue::string(prop.type));
        if (prop.optional) {
            entry.set("optional", JsonValue::boolean(true));
        }
        if (prop.default_value) {
            entry.set("default", value_to_json(prop.default_value.get()));
        }
        props.push(std::move(entry));
    }
    add_if_not_empty(json, "props", std::move(props));

    JsonValue state = JsonValue::array();
    for (const auto& item : component.state) {
        JsonValue entry = typed_entry(item.id, item.name, item.type, item.initial.get());
        // ADR-066 item 4: the dispatch table of a `useReducer` state, in `case` order. A `useState`
        // has none, so its entry is byte-identical to before.
        if (!item.dispatch.empty()) {
            JsonValue table = JsonValue::array();
            for (const DispatchCase& entry_case : item.dispatch) {
                JsonValue row = JsonValue::object();
                // `default` has no action; the writer omits the key rather than writing an empty
                // string, so a reader can tell the two apart.
                if (!entry_case.action.empty()) {
                    row.set("action", JsonValue::string(entry_case.action));
                } else {
                    row.set("default", JsonValue::boolean(true));
                }
                row.set("handler", JsonValue::string(entry_case.handler));
                table.push(std::move(row));
            }
            entry.set("dispatch", std::move(table));
        }
        if (!item.persist_key.empty()) {
            JsonValue persist = JsonValue::object();
            persist.set("key", JsonValue::string(item.persist_key));
            persist.set("format", JsonValue::string(item.persist_json ? "json" : "raw"));
            entry.set("persist", std::move(persist));
        }
        state.push(std::move(entry));
    }
    add_if_not_empty(json, "state", std::move(state));

    JsonValue handlers = JsonValue::array();
    for (const auto& handler : component.handlers) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(handler.id));
        entry.set("source", to_json(handler.source));
        entry.set("actions", actions_to_json(handler.actions));
        add_if_not_empty(entry, "params", params_to_json(handler.params));
        JsonValue captures = JsonValue::array();
        for (const std::string& name : handler.captures) {
            captures.push(JsonValue::string(name));
        }
        add_if_not_empty(entry, "captures", std::move(captures));
        if (handler.async) {
            entry.set("async", JsonValue::boolean(true));
        }
        handlers.push(std::move(entry));
    }
    add_if_not_empty(json, "handlers", std::move(handlers));

    JsonValue effects = JsonValue::array();
    for (const auto& effect : component.effects) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(effect.id));
        entry.set("deps", string_array(effect.deps));
        entry.set("handler", JsonValue::string(effect.handler));
        if (!effect.cleanup.empty()) {
            entry.set("cleanup", JsonValue::string(effect.cleanup));
        }
        if (effect.async) {
            entry.set("async", JsonValue::boolean(true));
        }
        entry.set("source", to_json(effect.source));
        effects.push(std::move(entry));
    }
    add_if_not_empty(json, "effects", std::move(effects));

    JsonValue refs = JsonValue::array();
    for (const auto& ref : component.refs) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(ref.id));
        entry.set("name", JsonValue::string(ref.name));
        entry.set("target", JsonValue::string(ref.target));
        refs.push(std::move(entry));
    }
    add_if_not_empty(json, "refs", std::move(refs));

    JsonValue animated = JsonValue::array();
    for (const auto& value : component.animated_values) {
        animated.push(typed_entry(value.id, value.name, value.type, value.initial.get()));
    }
    add_if_not_empty(json, "animatedValues", std::move(animated));

    JsonValue environment = JsonValue::array();
    for (const auto& env : component.environment) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(env.id));
        entry.set("name", JsonValue::string(env.name));
        entry.set("provider", JsonValue::string(env.provider));
        entry.set("type", JsonValue::string(env.type));
        if (env.writable) {
            entry.set("writable", JsonValue::boolean(true));
        }
        entry.set("source", to_json(env.source));
        environment.push(std::move(entry));
    }
    add_if_not_empty(json, "environment", std::move(environment));

    // ADR-064 item 7: omitted when the component declares no behavior, so a component without one
    // writes byte-identical JSON to the IR before this field existed.
    JsonValue behaviors = JsonValue::array();
    for (const auto& behavior : component.behaviors) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(behavior.id));
        entry.set("hook", JsonValue::string(behavior.hook));
        entry.set("behavior", JsonValue::string(behavior.behavior));
        if (behavior.exclusive) {
            entry.set("exclusive", JsonValue::boolean(true));
        }
        JsonValue targets = JsonValue::array();
        for (const auto& target : behavior.targets) {
            targets.push(JsonValue::string(target));
        }
        entry.set("targets", std::move(targets));
        JsonValue args = JsonValue::array();
        for (const auto& arg : behavior.args) {
            JsonValue arg_entry = JsonValue::object();
            arg_entry.set("name", JsonValue::string(arg.name));
            if (!arg.handler.empty()) {
                arg_entry.set("handler", JsonValue::string(arg.handler));
            } else {
                arg_entry.set("expr", expr_to_json(&arg.expr));
            }
            args.push(std::move(arg_entry));
        }
        entry.set("args", std::move(args));
        JsonValue outputs = JsonValue::array();
        for (const auto& output : behavior.outputs) {
            JsonValue output_entry = JsonValue::object();
            output_entry.set("name", JsonValue::string(output.name));
            output_entry.set("type", JsonValue::string(output.type));
            outputs.push(std::move(output_entry));
        }
        entry.set("outputs", std::move(outputs));
        entry.set("source", to_json(behavior.source));
        behaviors.push(std::move(entry));
    }
    add_if_not_empty(json, "behaviors", std::move(behaviors));

    // ADR-050 section 3.1 (AF5): omitted when the component declares no service, so a module
    // without `useService` writes byte-identical JSON to the IR before this field existed.
    JsonValue services = JsonValue::array();
    for (const auto& service : component.services) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(service.id));
        entry.set("name", JsonValue::string(service.name));
        entry.set("type", JsonValue::string(service.type));
        entry.set("header", JsonValue::string(service.header));
        if (!service.registry_id.empty()) {
            entry.set("registryId", JsonValue::string(service.registry_id));
        }
        entry.set("source", to_json(service.source));
        services.push(std::move(entry));
    }
    add_if_not_empty(json, "services", std::move(services));

    // ADR-067 item 1 (pending-ui-v1.md section 3.4): omitted when the component reads no resource.
    JsonValue resources = JsonValue::array();
    for (const auto& resource : component.resources) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(resource.id));
        entry.set("service", JsonValue::string(resource.service));
        entry.set("method", JsonValue::string(resource.method));
        if (resource.suspend) {
            entry.set("suspend", JsonValue::boolean(true));
        }
        if (!resource.type.empty()) {
            entry.set("type", JsonValue::string(resource.type));
        }
        entry.set("key", expr_to_json(&resource.key));
        entry.set("source", to_json(resource.source));
        resources.push(std::move(entry));
    }
    add_if_not_empty(json, "resources", std::move(resources));

    // ADR-050 open question 6: omitted when the component reads no observable.
    JsonValue observables = JsonValue::array();
    for (const auto& observable : component.observables) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(observable.id));
        entry.set("service", JsonValue::string(observable.service));
        entry.set("member", JsonValue::string(observable.member));
        entry.set("type", JsonValue::string(observable.type));
        if (observable.keyed) {
            entry.set("key", JsonValue::string(observable.key));
        }
        entry.set("source", to_json(observable.source));
        observables.push(std::move(entry));
    }
    add_if_not_empty(json, "observables", std::move(observables));

    // ADR-115: omitted when the component calls no `useMutation`.
    JsonValue mutations = JsonValue::array();
    for (const auto& mutation : component.mutations) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(mutation.id));
        entry.set("service", JsonValue::string(mutation.service));
        entry.set("method", JsonValue::string(mutation.method));
        JsonValue params = JsonValue::array();
        for (const std::string& param : mutation.params) {
            params.push(JsonValue::string(param));
        }
        entry.set("params", std::move(params));
        entry.set("pendingState", JsonValue::string(mutation.pending_state));
        entry.set("failedState", JsonValue::string(mutation.failed_state));
        entry.set("errorState", JsonValue::string(mutation.error_state));
        if (!mutation.on_success.empty()) {
            entry.set("onSuccess", JsonValue::string(mutation.on_success));
        }
        if (!mutation.on_error.empty()) {
            entry.set("onError", JsonValue::string(mutation.on_error));
        }
        JsonValue invalidates = JsonValue::array();
        for (const std::string& id : mutation.invalidates) {
            invalidates.push(JsonValue::string(id));
        }
        entry.set("invalidates", std::move(invalidates));
        entry.set("source", to_json(mutation.source));
        mutations.push(std::move(entry));
    }
    add_if_not_empty(json, "mutations", std::move(mutations));
    return json;
}

JsonValue to_json(const Binding& binding) {
    JsonValue json = JsonValue::object();
    json.set("id", JsonValue::string(binding.id));
    json.set("component", JsonValue::string(binding.component));
    json.set("kind", JsonValue::string(std::string(binding_kind_name(binding.kind))));
    json.set("source", to_json(binding.source));
    json.set("region", JsonValue::string(binding.region));
    add_if_not_empty(json, "params", params_to_json(binding.params));
    if (!binding.return_type.empty()) {
        json.set("returnType", JsonValue::string(binding.return_type));
    }
    if (binding.preview) {
        JsonValue preview = JsonValue::object();
        preview.set("actions", actions_to_json(binding.preview->actions));
        if (binding.preview->return_value) {
            preview.set("return", expr_to_json(binding.preview->return_value.get()));
        }
        json.set("preview", std::move(preview));
    }
    return json;
}

JsonValue to_json(const IrModule& module) {
    JsonValue json = JsonValue::object();
    json.set("irVersion", JsonValue::integer(module.ir_version));

    JsonValue info = JsonValue::object();
    info.set("name", JsonValue::string(module.name));
    add_if_not_empty(info, "imports", string_array(module.imports));
    json.set("module", std::move(info));

    JsonValue components = JsonValue::array();
    for (const auto& component : module.components) {
        components.push(to_json(component));
    }
    json.set("components", std::move(components));

    JsonValue bindings = JsonValue::array();
    for (const auto& binding : module.bindings) {
        bindings.push(to_json(binding));
    }
    json.set("bindings", std::move(bindings));

    JsonValue sheets = JsonValue::array();
    for (const auto& sheet : module.stylesheets) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(sheet.id));
        entry.set("path", JsonValue::string(sheet.path));
        entry.set("hash", JsonValue::string(sheet.hash));
        JsonValue classes = JsonValue::array();
        for (const StylesheetClass& declared : sheet.classes) {
            JsonValue item = JsonValue::object();
            item.set("local", JsonValue::string(declared.local));
            item.set("scoped", JsonValue::string(declared.scoped));
            classes.push(std::move(item));
        }
        // Section 1.1: omitted when empty, so a plain `.css` sheet writes exactly the bytes it
        // wrote before `classes` existed (issue #463).
        add_if_not_empty(entry, "classes", std::move(classes));
        sheets.push(std::move(entry));
    }
    json.set("stylesheets", std::move(sheets));

    // Section 2.2: optional, omitted when the module declares no record, so a module without
    // records writes exactly the bytes it wrote before `types` existed (ADR-051).
    JsonValue types = JsonValue::array();
    for (const auto& type : module.types) {
        JsonValue entry = JsonValue::object();
        entry.set("id", JsonValue::string(type.id));
        entry.set("name", JsonValue::string(type.name));
        JsonValue members = JsonValue::array();
        for (const auto& member : type.members) {
            JsonValue item = JsonValue::object();
            item.set("name", JsonValue::string(member.name));
            item.set("type", JsonValue::string(member.type));
            if (member.optional) {
                item.set("optional", JsonValue::boolean(true));
            }
            members.push(std::move(item));
        }
        entry.set("members", std::move(members));
        entry.set("source", to_json(type.source));
        types.push(std::move(entry));
    }
    add_if_not_empty(json, "types", std::move(types));
    // Section 2.3: omitted when the module declares no store.
    add_if_not_empty(json, "stores", stores_to_json(module.stores));
    // ADR-140 section 1 (#1796): the dynamic features of the unit, sorted and unique; omitted when
    // empty so a compiled-only module stays byte-identical to the IR before it.
    add_if_not_empty(json, "dynamicFeatures", string_array(module.dynamic_features));
    return json;
}

std::string write_ir_json(const IrModule& module) {
    return to_text(to_json(module));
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

} // namespace tessera::compiler::ir
