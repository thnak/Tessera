// SPDX-License-Identifier: MIT

// The generated editor of a form-bound TextInput/TextArea (docs/specs/forms-and-validation-v1.md
// section 5.2). The controller owns the value and the editor owns the typing, but the widget is a
// text field like any other: it has a text payload for the runtime to paint into, and takes the
// same `placeholder`, `readOnly`, `secure`, `rows`, `wrap` and `onSubmit` as an unbound one.

#include "core/emit_common.hpp"
#include "emit_forms.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {
namespace {

// A widget that is, or may at runtime be, `secure`.
bool may_be_secure(const FormFieldBinding& field) {
    const ControlledInput& input = field.input;
    return field.text_widget && !input.secure_cpp.empty() &&
           !(input.secure_static && input.secure_cpp == "false");
}

std::string widget_member(const FormFieldBinding& field) {
    return "this->" + form_field_member(field.form_ordinal, field.symbol, "widget");
}

std::string seen_value_member(const FormFieldBinding& field) {
    return form_field_member(field.form_ordinal, field.symbol, "value_seen");
}

} // namespace

bool describe_form_text_input(const ir::Component& component, FormFieldBinding& field,
                              std::string& error) {
    ControlledInput& input = field.input;
    input.ordinal = field.widget_ordinal;
    input.multiline = field.widget->kind == ir::NodeKind::TextArea;
    input.editor_member = form_text_editor_member(field.widget_ordinal);
    input.runtime_member = form_text_runtime_member(field.widget_ordinal);
    return describe_text_field(*field.widget, component, input, error);
}

void emit_form_field_editor_members(CppWriter& writer, const FormFieldBinding& field) {
    writer.line("tessera::ui::text::EditController " + field.input.editor_member + ";");
    writer.line("tessera::ui::text::TextInputRuntime " + field.input.runtime_member + "{this->" +
                field.input.editor_member + "};");
    if (!field.input.rows_style_member.empty()) {
        writer.line("std::string " + field.input.rows_style_member + ";");
    }
    if (may_be_secure(field)) {
        writer.line("std::string " + seen_value_member(field) + ";");
    }
}

void emit_form_field_value_cell(CppWriter& writer, const FormBinding& form,
                                const FormFieldBinding& field) {
    // The Field prints its `value` prop above the widget. A secret must not be printed there, so
    // the cell of a secure widget stays empty; the change is then detected on a copy of its own.
    const std::string instance = "this->" + instance_member(field.ordinal) + ".";
    const bool secure = may_be_secure(field);
    std::string shown = "state->value.text";
    if (secure) {
        const std::string seen = "this->" + seen_value_member(field);
        writer.open("if (" + seen + " != state->value.text)");
        writer.line(seen + " = state->value.text;");
        emit_form_field_notify(writer, form, field);
        writer.close("");
        shown = "shown";
        if (field.input.secure_static) {
            writer.line("const std::string shown = (" + field.input.secure_cpp +
                        ") ? std::string() : state->value.text;");
        } else {
            // A reveal toggle shows the value in the widget only: the Field line would put it in
            // tree dumps (ADR-164).
            writer.line("const std::string shown;");
        }
    }
    writer.line("if (" + instance + "prop_value_ != " + shown + ") {");
    ++writer.indent;
    writer.line(instance + "prop_value_ = " + shown + ";");
    writer.line(instance + "mark_all_dirty();");
    writer.line(instance + "schedule_update();");
    if (!secure) {
        emit_form_field_notify(writer, form, field);
    }
    --writer.indent;
    writer.line("}");
}

void emit_form_field_buffer_sync(CppWriter& writer, const FormFieldBinding& field) {
    emit_controlled_settings_apply(writer, field.input, widget_member(field));
    // The editor buffer follows the controller: a reset or an external `set_value()` must not
    // leave typed text the controller no longer holds. During typing the value is equal (the
    // edit adapter just set it), so this is a no-op then.
    writer.line("if (this->" + field.input.editor_member +
                ".buffer().text() != state->value.text) {");
    ++writer.indent;
    writer.line("this->" + field.input.editor_member + ".set_text(state->value.text);");
    --writer.indent;
    writer.line("}");
    // Nothing else paints this field's text: the runtime writes the buffer (masked when secure),
    // the caret and the placeholder into the node.
    writer.line("this->" + field.input.runtime_member + ".publish_decoration();");
}

void emit_form_slot_widget_editor(CppWriter& writer, const std::string& variable,
                                  const FormFieldBinding& form) {
    // Typing reaches the controller through the `TextChange` adapter the caller binds beside
    // this; Enter submits through the runtime action. A TextArea's Enter stays the line break
    // (the runtime never submits a multiline field), so only a TextInput installs the action.
    const ControlledInput& input = form.input;
    // The runtime publishes only into a Text payload, and the widget has no `value` to make one.
    const std::string paint = "paint_" + variable;
    writer.line("tessera::ui::PaintData " + paint + ";");
    if (input.wrap_present) {
        writer.line(paint + ".wrap = tessera::ui::PaintWrap::" +
                    std::string(input.wrap_none ? "NoWrap" : "Wrap") + ";");
    }
    writer.line(variable + "->set_paint_data(std::move(" + paint + "));");
    if (!input.secure_cpp.empty() && !input.secure_static) {
        // Secret until the first apply has read the flag.
        writer.line("this->" + input.editor_member + ".set_secure(true);");
    }
    emit_controlled_wiring(writer, variable, input);
    if (form.widget->kind == ir::NodeKind::TextInput) {
        writer.line("this->" + input.runtime_member + ".set_submit_action(&" +
                    form_field_submit_action(form.form_ordinal, form.symbol) + ", this);");
    }
}

} // namespace tessera::compiler::codegen::internal
