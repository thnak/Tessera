// SPDX-License-Identifier: MIT

// Collection and validation of the generated form-state binding (form_binding.hpp,
// docs/specs/forms-and-validation-v1.md section 5.2). The walk mirrors the composition collector's
// pre-order numbering, so a binding ordinal is the same `node_N`/`child_N_` ordinal the emitter
// uses. Everything that cannot be bound statically is rejected here instead of producing generated
// code that silently reads nothing.

#include "form_binding.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// The package sources of `Field` and `Form` (issue #234). The bundled registry names them
// `packages/tessera-ui/<Name>.tsx`; a project that configures its own `tessera-ui` package root
// compiles the same files under its own project-relative path, so the check is the trailing
// `tessera-ui/<Name>.tsx`.
constexpr std::string_view kFieldFile = "tessera-ui/Field.tsx";
constexpr std::string_view kFormFile = "tessera-ui/Form.tsx";
constexpr std::string_view kArrayFile = "tessera-ui/FieldArray.tsx";
constexpr std::string_view kArrayRowFile = "tessera-ui/FieldArrayRow.tsx";

bool is_package_file(std::string_view file, std::string_view tail) {
    if (file == tail) {
        return true;
    }
    return file.size() > tail.size() && file.ends_with(tail) &&
           file[file.size() - tail.size() - 1] == '/';
}

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

const ir::Expr* find_prop(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::optional<std::string_view> string_literal(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return std::string_view(*text);
    }
    return std::nullopt;
}

bool is_text_widget(const ir::Node& node) {
    return node.kind == ir::NodeKind::TextInput || node.kind == ir::NodeKind::TextArea;
}

bool parse_field(const ir::Node& node, unsigned ordinal, FormFieldBinding& field,
                 std::string& error) {
    field.ordinal = ordinal;
    const std::optional<std::string_view> name = string_literal(find_prop(node, "name"));
    if (!name || name->empty()) {
        return fail(error, "a Field inside a Form needs a string-literal `name`; the controller "
                           "resolves the field by that path");
    }
    // The name reaches a generated C++ string literal (and a `//` comment); a quote, a backslash or
    // a control byte would end the literal and inject code (#1508). The emitter escapes too, but
    // rejecting here reports the offending prop instead of shipping the escaped name.
    for (const char c : *name) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\' || byte < 0x20 || byte == 0x7f) {
            return fail(error, "a Field inside a Form has a `name` with a character that cannot be "
                               "emitted as a C++ string literal (a quote, a backslash or a control "
                               "character)");
        }
    }
    field.name = std::string(*name);
    field.symbol = form_symbol(field.name);
    field.on_validate = node.events.find("onValidate") != node.events.end();
    field.widget_ordinal = node.children.empty() ? 0 : ordinal + 1;
    field.text_widget = !node.children.empty() && is_text_widget(node.children.front());
    field.form_value = find_prop(node, "formValue") != nullptr;
    field.trigger_key = find_prop(node, "triggerKey") != nullptr;
    if (!node.children.empty()) {
        const ir::Node& widget = node.children.front();
        field.widget = &widget;
        // A non-text widget (a select) of a `formValue` Field is controlled by the component
        // state that `formValue` carries into the controller.
        const bool controlled = field.form_value && !field.text_widget;
        for (const std::string_view owned : {"value", "defaultValue"}) {
            if (!controlled && find_prop(widget, owned) != nullptr) {
                return fail(error, "the form-bound Field `" + field.name + "` widget `" +
                                       widget.id + "` sets `" + std::string(owned) +
                                       "`; the Form controller owns the field value");
            }
        }
        if (field.text_widget && widget.events.find("onChange") != widget.events.end()) {
            return fail(error, "the form-bound Field `" + field.name + "` widget `" + widget.id +
                                   "` binds `onChange`; the generated form binding owns the edit "
                                   "event");
        }
    }
    for (const std::string_view owned : {"value", "defaultValue", "error", "errors"}) {
        if (find_prop(node, owned) != nullptr) {
            return fail(error, "the form-bound Field `" + field.name + "` passes `" +
                                   std::string(owned) +
                                   "`; the Form controller resolves that prop by `name`, so the "
                                   "explicit prop is rejected");
        }
    }
    return parse_field_rules(node, field, error);
}

bool parse_form(const ir::Node& node, std::string& error) {
    const ir::Expr* initial = find_prop(node, "initial");
    if (initial == nullptr) {
        return true; // the default `[]`: every field starts empty
    }
    if (initial->kind != ir::ExprKind::Array) {
        return fail(error, "`initial` of the Form instance `" + node.id +
                               "` must be a literal `name=value` string array");
    }
    std::vector<std::string> seen;
    for (const ir::ExprPtr& item : initial->operands) {
        const std::optional<std::string_view> seed = string_literal(item.get());
        if (!seed) {
            return fail(error, "`initial` of the Form instance `" + node.id +
                                   "` must contain string literals only");
        }
        const std::size_t split = seed->find('=');
        if (split == std::string_view::npos || split == 0) {
            return fail(error, "the Form seed `" + std::string(*seed) +
                                   "` is not `name=value`; an empty or missing name has no field");
        }
        const std::string name(seed->substr(0, split));
        for (const std::string& existing : seen) {
            if (existing == name) {
                return fail(error, "the Form instance `" + node.id + "` seeds `" + name +
                                       "` more than once");
            }
        }
        seen.push_back(name);
    }
    return true;
}

const ir::Component* find_module_component(const ir::IrModule& module, std::string_view id) {
    for (const ir::Component& component : module.components) {
        if (component.id == id) {
            return &component;
        }
    }
    return nullptr;
}

// Pre-order walk with the same ordinal numbering as collect_component_instances(). `current` is the
// nearest enclosing library Form, or nullptr outside one.
struct FormWalk {
    const ir::IrModule& module;
    FormPlan& plan;
    std::string& error;
    unsigned ordinal = 0;
    FormBinding* current = nullptr;
    std::optional<std::size_t> array = std::nullopt; // the enclosing FieldArray, in `plan.arrays`

    bool walk(const ir::Node& node);
};

bool FormWalk::walk(const ir::Node& node) {
    const unsigned self = ++ordinal;
    FormBinding* enclosing = current;
    const std::optional<std::size_t> outer_array = array;
    if (array && node.loop && node.kind == ir::NodeKind::Component) {
        plan.arrays[*array].row_ordinal = self;
    }
    if (node.kind == ir::NodeKind::Component) {
        const ir::Component* target = find_module_component(module, node.component);
        if (target == nullptr) {
            return true; // the composition path reports the unknown component
        }
        if (is_library_component(*target, "Form")) {
            if (current != nullptr) {
                return fail(error, "a Form (`" + node.id +
                                       "`) inside another Form is deferred; use one Form per "
                                       "field set");
            }
            FormBinding form;
            form.ordinal = self;
            form.symbol = form_member(self);
            if (!parse_form(node, error)) {
                return false;
            }
            for (const char* event :
                 {"onDirty", "onSubmitting", "onSubmitted", "onValid", "onSubmitCount"}) {
                if (node.events.find(event) != node.events.end()) {
                    form.state_events.emplace_back(event);
                }
            }
            form.reset_key = node.props.find("resetKey") != node.props.end();
            form.state_notify = !form.state_events.empty() || form.reset_key;
            form.reset_values = node.props.find("resetValues") != node.props.end();
            form.validate_key = node.props.find("validateKey") != node.props.end();
            plan.forms.push_back(std::move(form));
            enclosing = &plan.forms.back();
        } else if (is_library_component(*target, "FieldArray")) {
            if (current == nullptr || current->borrowed || array) {
                return fail(error, "a FieldArray (`" + node.id +
                                       "`) belongs inside a Form and not inside another array");
            }
            FieldArrayBinding binding;
            binding.ordinal = self;
            binding.form_ordinal = current->ordinal;
            if (!parse_field_array(node, binding, error)) {
                return false;
            }
            for (const FieldArrayBinding& existing : plan.arrays) {
                if (existing.symbol == binding.symbol) {
                    return fail(error, "two FieldArrays name `" + binding.name + "`");
                }
            }
            array = plan.arrays.size();
            plan.arrays.push_back(std::move(binding));
        } else if (is_library_component(*target, "FieldArrayRow")) {
            const std::optional<std::string_view> name = string_literal(find_prop(node, "name"));
            if (current != nullptr || self != 1 || !name) {
                return fail(error, "`FieldArrayRow` is written by the compiler around the rows of "
                                   "a FieldArray; use `FieldArray`");
            }
            FormBinding form;
            form.ordinal = self;
            form.symbol = form_member(self);
            form.borrowed = true;
            form.array_symbol = form_symbol(*name);
            plan.forms.push_back(std::move(form));
            enclosing = &plan.forms.back();
        } else if (is_library_component(*target, "Field") && current != nullptr) {
            FormFieldBinding field;
            if (!parse_field(node, self, field, error)) {
                return false;
            }
            field.form_ordinal = current->ordinal;
            for (const FormFieldBinding& existing : current->fields) {
                if (existing.name == field.name) {
                    return fail(error, "two Fields inside the Form instance name `" + field.name +
                                           "`; field names are stable paths and must be unique");
                }
            }
            current->fields.push_back(std::move(field));
        }
    }
    if (node.kind == ir::NodeKind::Button) {
        const auto click = node.events.find("onClick");
        if (click != node.events.end() && click->second.rfind("form::", 0) == 0) {
            if (current == nullptr) {
                return fail(error, "the `" + click->second.substr(6) + "` button `" + node.id +
                                       "` is outside a `<form>`; it has no controller to run");
            }
            current->buttons.push_back({self, click->second == "form::reset"});
        }
    }
    FormBinding* const saved = current;
    current = enclosing;
    for (const ir::Node& child : node.children) {
        if (!walk(child)) {
            return false;
        }
    }
    if (node.fallback && !walk(*node.fallback)) {
        return false;
    }
    if (node.item_template && !walk(*node.item_template)) {
        return false;
    }
    current = saved;
    array = outer_array;
    return true;
}

} // namespace

bool is_library_component(const ir::Component& component, std::string_view name) {
    if (component.name != name) {
        return false;
    }
    if (name == "Field") {
        return is_package_file(component.source.file, kFieldFile);
    }
    if (name == "Form") {
        return is_package_file(component.source.file, kFormFile);
    }
    if (name == "FieldArray") {
        return is_package_file(component.source.file, kArrayFile);
    }
    if (name == "FieldArrayRow") {
        return is_package_file(component.source.file, kArrayRowFile);
    }
    return false;
}

std::string form_member(unsigned ordinal) {
    return "form_controller_" + std::to_string(ordinal) + "_";
}

std::string form_field_member(unsigned ordinal, std::string_view symbol, std::string_view suffix) {
    return form_member(ordinal) + std::string(suffix) + "_" + std::string(symbol) + "_";
}

std::string form_field_handler(unsigned form_ordinal, std::string_view symbol) {
    return "form_" + std::to_string(form_ordinal) + "_field_" + std::string(symbol) + "_changed";
}

std::string form_field_adapter(unsigned form_ordinal, std::string_view symbol) {
    return form_field_handler(form_ordinal, symbol) + "_adapter";
}

std::string form_field_submit_action(unsigned form_ordinal, std::string_view symbol) {
    return form_field_handler(form_ordinal, symbol) + "_submit_action";
}

std::string form_text_editor_member(unsigned widget_ordinal) {
    return "input_" + std::to_string(widget_ordinal) + "_editor_";
}

std::string form_text_runtime_member(unsigned widget_ordinal) {
    return "input_" + std::to_string(widget_ordinal) + "_runtime_";
}

std::string form_symbol(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        const bool word =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        out += word ? c : '_';
    }
    return out;
}

const FormBinding* FormPlan::form(unsigned ordinal) const {
    for (const FormBinding& binding : forms) {
        if (binding.ordinal == ordinal) {
            return &binding;
        }
    }
    return nullptr;
}

const FormFieldBinding* FormPlan::field(unsigned ordinal) const {
    for (const FormBinding& binding : forms) {
        for (const FormFieldBinding& field : binding.fields) {
            if (field.ordinal == ordinal) {
                return &field;
            }
        }
    }
    return nullptr;
}

bool collect_form_plan(const ir::IrModule& module, const ir::Component& component, FormPlan& plan,
                       std::string& error) {
    FormWalk walk{module, plan, error};
    if (!walk.walk(component.root)) {
        return false;
    }
    for (FormBinding& form : plan.forms) {
        for (FormFieldBinding& field : form.fields) {
            if (field.text_widget && !describe_form_text_input(component, field, error)) {
                return false;
            }
        }
    }
    for (const FormBinding& form : plan.forms) {
        for (const FormFieldBinding& field : form.fields) {
            for (const FormRule& rule : field.rules) {
                if (rule.kind != FormRule::Kind::EqualTo) {
                    continue;
                }
                const bool known =
                    std::ranges::any_of(form.fields, [&](const FormFieldBinding& other) {
                        return other.name == rule.pattern;
                    });
                if (!known) {
                    return fail(error, "the form-bound Field `" + field.name +
                                           "` is `equalTo:" + rule.pattern +
                                           "`, but no Field of that name is in the Form");
                }
            }
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
