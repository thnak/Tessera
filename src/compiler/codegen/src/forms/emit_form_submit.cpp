// SPDX-License-Identifier: MIT

// Enter-to-submit wiring of the generated form-state binding (issue #1140 item 2,
// docs/specs/forms-and-validation-v1.md section 5.3). The binding owns a generated editor per
// form-bound text widget: typing reaches the controller through the `TextChange` adapter, and a
// plain Enter in a single-line widget submits the owning Form through the runtime's submit
// action (never a scene binding: the editor takes six of the node's eight slots). Split out of
// `emit_forms.cpp`/`emit_composition.cpp`, which are at their line budgets.

#include "emit_forms.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

const FormFieldBinding* first_text_field_of(const FormBinding& form) {
    for (const FormFieldBinding& field : form.fields) {
        if (field.text_widget) {
            return &field;
        }
    }
    return nullptr;
}

void emit_form_text_editor_include(CppWriter& writer, const FormPlan& plan) {
    for (const FormBinding& form : plan.forms) {
        if (first_text_field_of(form) != nullptr) {
            writer.line("#include \"tessera/ui/text/text_input_runtime.hpp\"");
            break;
        }
    }
}

void emit_form_field_editor_members(CppWriter& writer, const FormFieldBinding& field) {
    // The generated editor of a form-bound widget: the controller owns the value, the editor
    // owns the typing and the Enter submit.
    writer.line("tessera::ui::text::EditController " +
                form_text_editor_member(field.widget_ordinal) + ";");
    writer.line("tessera::ui::text::TextInputRuntime " +
                form_text_runtime_member(field.widget_ordinal) + "{this->" +
                form_text_editor_member(field.widget_ordinal) + "};");
}

void emit_form_field_buffer_sync(CppWriter& writer, const FormFieldBinding& field) {
    // The editor buffer follows the controller: a reset or an external `set_value()` must not
    // leave typed text the controller no longer holds. During typing the value is equal (the
    // edit adapter just set it), so this is a no-op then.
    writer.line("if (this->" + form_text_editor_member(field.widget_ordinal) +
                ".buffer().text() != state->value.text) {");
    ++writer.indent;
    writer.line("this->" + form_text_editor_member(field.widget_ordinal) +
                ".set_text(state->value.text);");
    --writer.indent;
    writer.line("}");
}

void emit_form_field_submit_trampoline(CppWriter& writer, const ir::Component& component,
                                       unsigned form_ordinal, const FormFieldBinding& field) {
    // Enter in the widget submits the form: the runtime's submit action. It runs after the
    // widget's own `onSubmit` handler, exactly like the submit button's click.
    writer.open("void " + form_field_submit_action(form_ordinal, field.symbol) + "(void* context)");
    writer.line("auto* component = static_cast<" + std::string(component.name) + "*>(context);");
    writer.line("(void)component->submit_form_" + std::to_string(form_ordinal) + "();");
    writer.close("");
}

void emit_form_slot_widget_editor(CppWriter& writer, const std::string& variable,
                                  const ir::Node& widget, const FormFieldBinding& form) {
    // Typing reaches the controller through the `TextChange` adapter the caller binds beside
    // this; Enter submits through the runtime action. A TextArea's Enter stays the line break
    // (the runtime never submits a multiline field), so only a TextInput installs the action.
    const std::string editor = form_text_editor_member(form.widget_ordinal);
    const std::string runtime = form_text_runtime_member(form.widget_ordinal);
    if (widget.kind == ir::NodeKind::TextArea) {
        writer.line("this->" + editor + ".set_multiline(true);");
    }
    // `secure` (no Copy or Cut, password purpose). The form binding does not re-read it, so
    // anything but a literal `false` keeps the field secure.
    if (const auto secure = widget.props.find("secure");
        secure != widget.props.end() && secure->second != nullptr) {
        const bool* flag = std::get_if<bool>(&secure->second->literal);
        if (secure->second->kind != ir::ExprKind::Literal || flag == nullptr || *flag) {
            writer.line("this->" + editor + ".set_secure(true);");
        }
    }
    writer.line("this->" + runtime + ".attach(" + variable + ".get());");
    writer.line("tessera::ui::text::bind_text_input_events(*" + variable + ", this->" + runtime +
                ");");
    if (widget.kind == ir::NodeKind::TextInput) {
        writer.line("this->" + runtime + ".set_submit_action(&" +
                    form_field_submit_action(form.form_ordinal, form.symbol) + ", this);");
    }
}

} // namespace tessera::compiler::codegen::internal
