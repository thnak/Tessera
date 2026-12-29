// SPDX-License-Identifier: MIT

#include "emit_call_prop.hpp"
#include "emit_payload_locals.hpp"
#include "events/emit_events.hpp"
#include "expr/emit_expr.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

// A call of the component's own callback prop (issue #286). The prop is a `std::function` member;
// an unset one is skipped, so a component used without the callback never calls through an empty
// function. A payload callback receives the handler's whole payload parameter, which the lowering
// checked has the callback's record type.
bool emit_callback_lambda(CppWriter& writer, const std::string& member, const PropBinding& binding,
                          std::string& error, const std::vector<std::string>& capture_values) {
    // Issue #1196: a handler that reads the loop names takes them first. Each is an init-capture
    // (`tessera_cap_<n>`), a by-value copy of the item's current value.
    std::string introducer = "this";
    std::string leading;
    for (std::size_t i = 0; i < capture_values.size(); ++i) {
        const std::string name = "tessera_cap_" + std::to_string(i);
        introducer += ", " + name + " = " + capture_values[i];
        leading += name + ", ";
    }
    if (binding.type == "callback") {
        writer.line(member + " = [" + introducer + "]() {");
        ++writer.indent;
        // The declared prop has no payload; the generated handler still takes the generic scene
        // Event (the region body ignores it).
        writer.line("this->" + binding.callback + "(" + leading + "tessera::ui::Event{});");
    } else if (const std::vector<std::string_view> values = ir::callback_param_types(binding.type);
               !values.empty()) {
        // The handler takes a prefix of the values (ADR-162); the others stay unnamed. A string is
        // viewed only for the call (#1091); the handler gets its own copy.
        std::string declared;
        std::string arguments;
        for (std::size_t i = 0; i < values.size(); ++i) {
            const bool text = values[i] == "string";
            const std::string name = values.size() == 1 ? "value" : "value" + std::to_string(i);
            declared += (i == 0 ? "" : ", ") + std::string(text ? "std::string_view" : values[i]);
            if (i < binding.passed_values) {
                declared += " " + name;
                arguments += (i == 0 ? "" : ", ") + (text ? "std::string(" + name + ")" : name);
            }
        }
        // A handler with no parameter still takes the generic scene Event.
        if (binding.passed_values == 0) {
            arguments = "tessera::ui::Event{}";
        }
        writer.line(member + " = [" + introducer + "](" + declared + ") {");
        ++writer.indent;
        writer.line("this->" + binding.callback + "(" + leading + arguments + ");");
    } else {
        const PayloadRecord* payload = find_payload(binding.type);
        if (payload == nullptr) {
            error = "prop `" + binding.name + "` has an unsupported payload type";
            return false;
        }
        writer.line(member + " = [" + introducer +
                    "](const tessera::ui::" + std::string(payload->cpp_type) + "& event) {");
        ++writer.indent;
        writer.line("this->" + binding.callback + "(" + leading + "event);");
    }
    --writer.indent;
    writer.line("};");
    return true;
}

namespace {

// One argument of a scalar callback. Brace initialization refuses a narrowing conversion (a float
// into an int) at C++ compile time; an int widens into a floating parameter with an explicit cast,
// as the evaluator widens it.
bool emit_callback_argument(const ir::Expr& expr, std::string_view type,
                            const ir::Component& component, std::span<const ir::Param> params,
                            std::string& out, std::string& error) {
    const ExprEmission value = emit_expr(expr, component, payload_field_locals(params));
    if (!value.error.empty()) {
        error = value.error;
        return false;
    }
    if (type == "string") {
        out = "std::string_view(" + value.text + ")";
    } else if (ir::is_floating_type(type)) {
        out = "static_cast<" + std::string(type) + ">(" + value.text + ")";
    } else {
        out = std::string(type) + "{" + value.text + "}";
    }
    return true;
}

} // namespace

bool emit_call_prop(const ir::Action& action, const ir::Component& component,
                    std::span<const ir::Param> params, std::string& body, std::string& error) {
    constexpr std::string_view kPropPrefix = "prop::";
    const std::string name = action.target.rfind(kPropPrefix, 0) == 0
                                 ? action.target.substr(kPropPrefix.size())
                                 : std::string();
    const ir::Prop* prop = nullptr;
    for (const ir::Prop& candidate : component.props) {
        if (candidate.name == name) {
            prop = &candidate;
        }
    }
    if (prop == nullptr || callback_prop_type(prop->type).empty()) {
        error = "`" + action.target + "` is not a callback prop of `" + component.name + "`";
        return false;
    }
    const std::string member = member_name(action.target);
    std::string argument;
    if (const std::vector<std::string_view> values = ir::callback_param_types(prop->type);
        !values.empty()) {
        // A scalar callback (#1069) takes any pure expression of each parameter's type; one is in
        // `value`, two or more are in `args` (ADR-162).
        std::vector<const ir::Expr*> passed;
        if (action.value) {
            passed.push_back(action.value.get());
        }
        for (const ir::ExprPtr& arg : action.args) {
            passed.push_back(arg.get());
        }
        if (passed.size() != values.size()) {
            error = "callback prop `" + name + "` takes " + std::to_string(values.size()) +
                    " argument(s), not " + std::to_string(passed.size());
            return false;
        }
        for (std::size_t i = 0; i < values.size(); ++i) {
            std::string text;
            if (!emit_callback_argument(*passed[i], values[i], component, params, text, error)) {
                return false;
            }
            argument += (i == 0 ? "" : ", ") + text;
        }
    } else if (prop->type != "callback") {
        const ir::Expr* value = action.value.get();
        bool is_param = value != nullptr && value->kind == ir::ExprKind::Ref;
        if (is_param) {
            is_param = false;
            for (const ir::Param& param : params) {
                is_param = is_param || (param.name == value->id && param.type == prop->type);
            }
        }
        if (!is_param) {
            error = "callback prop `" + name + "` takes the `" + prop->type +
                    "` payload of the handler";
            return false;
        }
        argument = value->id;
    } else if (action.value) {
        error = "callback prop `" + name + "` takes no argument";
        return false;
    }
    body += "if (" + member + ") {\n" + member + "(" + argument + ");\n}\n";
    return true;
}

} // namespace tessera::compiler::codegen::internal
