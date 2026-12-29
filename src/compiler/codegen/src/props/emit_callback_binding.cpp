// SPDX-License-Identifier: MIT

#include "core/emit_common.hpp"
#include "emit_callback_binding.hpp"
#include "emit_props.hpp"
#include "events/emit_events.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

const ir::Handler* find_handler(const ir::Component& owner, std::string_view id) {
    for (const ir::Handler& handler : owner.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

const ir::Binding* find_binding(const ir::IrModule& module, std::string_view id,
                                std::string_view component) {
    for (const ir::Binding& binding : module.bindings) {
        if (binding.id == id && binding.component == component) {
            return &binding;
        }
    }
    return nullptr;
}

// ADR-162 item 4: with several values the handler takes a prefix of the prop's parameters, as
// TypeScript lets a callback take fewer arguments than it is given.
bool check_prefix(const ir::Prop& prop, const std::vector<std::string_view>& values,
                  const std::vector<ir::Param>& params, std::string& error) {
    bool matches = params.size() <= values.size();
    for (std::size_t i = 0; matches && i < params.size(); ++i) {
        matches = params[i].type == values[i];
    }
    if (matches) {
        return true;
    }
    std::string expected;
    for (const std::string_view value : values) {
        expected += (expected.empty() ? "" : ", ") + std::string(value);
    }
    return fail(error, "callback prop `" + prop.name + "` needs a handler taking `(" + expected +
                           ")` or a prefix of them");
}

// Resolves the handler a callback prop names to the generated callable (`handler_1` or `on_pick`)
// and checks its parameters against the prop. A scalar callback's handler may take fewer values
// than it is given; `passed` is how many it takes.
bool resolve_callback(const ir::IrModule& module, const ir::Component& owner, const ir::Prop& prop,
                      std::string_view target_id, std::string& callable, std::size_t& passed,
                      std::string& error) {
    std::vector<ir::Param> params;
    if (target_id.starts_with("handler::")) {
        const ir::Handler* handler = find_handler(owner, target_id);
        if (handler == nullptr) {
            return fail(error, "callback prop `" + prop.name + "` names unknown handler `" +
                                   std::string(target_id) + "`");
        }
        callable = method_name(handler->id);
        params = handler->params;
    } else if (target_id.starts_with("bind::")) {
        const ir::Binding* binding = find_binding(module, target_id, owner.id);
        if (binding == nullptr) {
            return fail(error, "callback prop `" + prop.name + "` names unknown binding `" +
                                   std::string(target_id) + "` of this component");
        }
        callable = binding->region;
        params = binding->params;
    } else {
        return fail(error, "callback prop `" + prop.name + "` must name a handler");
    }
    passed = params.size();
    if (prop.type == "callback") {
        if (!params.empty()) {
            return fail(error, "callback prop `" + prop.name +
                                   "` needs a handler taking no "
                                   "parameter");
        }
        return true;
    }
    if (const std::vector<std::string_view> values = ir::callback_param_types(prop.type);
        values.size() > 1) {
        return check_prefix(prop, values, params, error);
    }
    const std::string_view scalar = ir::scalar_callback_payload(prop.type);
    if (!scalar.empty() && params.empty()) {
        return true;
    }
    const std::string expected = scalar.empty() ? prop.type : std::string(scalar);
    if (params.size() != 1 || params.front().type != expected) {
        return fail(error, "callback prop `" + prop.name + "` needs a handler taking one `" +
                               expected + "` parameter");
    }
    return true;
}

} // namespace

bool collect_callback(const ir::IrModule& module, const ir::Component& owner,
                      const ir::Component& target, std::string_view name,
                      std::string_view target_id, ComponentInstance& instance, std::string& error) {
    const ir::Prop* prop = nullptr;
    for (const ir::Prop& candidate : target.props) {
        if (candidate.name == name) {
            prop = &candidate;
            break;
        }
    }
    if (prop == nullptr) {
        return fail(error,
                    "component `" + target.name + "` has no prop `" + std::string(name) + "`");
    }
    if (is_value_prop_type(prop->type) || prop->type == "children" ||
        prop->type == "list<element>") {
        return fail(error, "prop `" + std::string(name) + "` of component `" + target.name +
                               "` is not a callback prop");
    }
    if (callback_prop_type(prop->type).empty()) {
        return fail(error, "callback prop `" + std::string(name) + "` of component `" +
                               target.name + "` has type `" + prop->type +
                               "` with no scene record mapping");
    }
    std::string callable;
    std::size_t passed = 0;
    if (!resolve_callback(module, owner, *prop, target_id, callable, passed, error)) {
        return false;
    }
    PropBinding binding{prop->name, prop->type, nullptr, std::move(callable)};
    binding.passed_values = passed;
    if (const ir::Handler* handler = find_handler(owner, target_id)) {
        binding.captures = handler->captures;
    }
    instance.props.push_back(std::move(binding));
    return true;
}

} // namespace tessera::compiler::codegen::internal
